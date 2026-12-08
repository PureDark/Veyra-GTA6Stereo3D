#include "vrik.h"
#if defined(G6_VRIK_NATIVE)
#pragma clang section text=".g6_vrik_code" rodata=".g6_vrik_rodata"
#endif
static float ab(float x){return x<0?-x:x;}
static float sq(float x){return __builtin_sqrtf(x);}
static float clamp(float x,float a,float b){return x<a?a:x>b?b:x;}
static int finite(float x){return x==x && x>=-1e15f && x<=1e15f;}
static g6v_vec v(float x,float y,float z){return (g6v_vec){x,y,z};}
static g6v_vec add(g6v_vec a,g6v_vec b){return v(a.x+b.x,a.y+b.y,a.z+b.z);}
static g6v_vec sub(g6v_vec a,g6v_vec b){return v(a.x-b.x,a.y-b.y,a.z-b.z);}
static g6v_vec mul(g6v_vec a,float f){return v(a.x*f,a.y*f,a.z*f);}
static float dot(g6v_vec a,g6v_vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static g6v_vec cross(g6v_vec a,g6v_vec b){return v(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);}
static float len(g6v_vec a){return sq(dot(a,a));}
static g6v_vec unit(g6v_vec a){float l=len(a);return l>1e-7f?mul(a,1/l):v(0,0,0);}
static g6v_quat ident(void){return (g6v_quat){0,0,0,1};}
static g6v_quat conj(g6v_quat a){return (g6v_quat){-a.x,-a.y,-a.z,a.w};}
static g6v_quat norm(g6v_quat a){float f=1/sq(a.x*a.x+a.y*a.y+a.z*a.z+a.w*a.w);return (g6v_quat){a.x*f,a.y*f,a.z*f,a.w*f};}
static g6v_quat qm(g6v_quat a,g6v_quat b){
    return (g6v_quat){a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,
        a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
static g6v_vec rotate(g6v_quat q,g6v_vec a){g6v_vec u=v(q.x,q.y,q.z),t=mul(cross(u,a),2);return add(a,add(mul(t,q.w),cross(u,t)));}
static g6v_quat between(g6v_vec a,g6v_vec b){
    a=unit(a);b=unit(b);if(dot(a,a)<.5f||dot(b,b)<.5f)return ident();
    float d=dot(a,b);g6v_vec c=cross(a,b);
    if(d<-.9999f){c=unit(cross(a,ab(a.x)<.8f?v(1,0,0):v(0,1,0)));return (g6v_quat){c.x,c.y,c.z,0};}
    return norm((g6v_quat){c.x,c.y,c.z,1+d});
}
/* Limit sine of half angle, retaining the shortest arc. */
static g6v_quat limit(g6v_quat q,float sine){
    q=norm(q);if(q.w<0)q=(g6v_quat){-q.x,-q.y,-q.z,-q.w};
    float n=sq(q.x*q.x+q.y*q.y+q.z*q.z);
    if(n>sine){float f=sine/n;q=(g6v_quat){q.x*f,q.y*f,q.z*f,sq(1-sine*sine)};}return q;
}
static g6v_vec pos(const struct g6v_pose* p,int i){return v(p->accum[i].t[0],p->accum[i].t[1],p->accum[i].t[2]);}
static int descendant(const struct g6v_pose* p,int i,int root){
    for(unsigned k=0;k<p->count&&i>=0;++k){if(i==root)return 1;i=p->parent[i];}return 0;
}
static void turn(struct g6v_pose* p,int root,g6v_quat delta){
    g6v_vec origin=pos(p,root);
    /* Parents are validated in ascending order. Mark descendants once instead
     * of walking every ancestor for every bone on each CCD iteration. */
    unsigned char inside[G6V_MAX_BONES];
    for(unsigned i=0;i<p->count;++i){
        int parent=p->parent[i];inside[i]=(int)i==root||(parent>=0&&inside[parent]);
        if(!inside[i])continue;
        g6v_vec at=add(origin,rotate(delta,sub(pos(p,(int)i),origin)));
        p->accum[i].q=norm(qm(delta,p->accum[i].q));
        p->accum[i].t[0]=at.x;p->accum[i].t[1]=at.y;p->accum[i].t[2]=at.z;p->changed[i]|=1;
    }
    int par=p->parent[root];
    p->local[root].q=par>=0?norm(qm(conj(p->accum[par].q),p->accum[root].q)):p->accum[root].q;
    p->changed[root]|=2;
}
/* The tracked end effector has priority over the native animation and reach
 * limit. Move its whole subtree, then keep the local pose consistent for any
 * later native hierarchy/palette rebuild. Padding and scales remain native. */
static void place(struct g6v_pose* p,int root,g6v_vec target){
    g6v_vec delta=sub(target,pos(p,root));unsigned char inside[G6V_MAX_BONES];
    for(unsigned i=0;i<p->count;++i){
        int parent=p->parent[i];inside[i]=(int)i==root||(parent>=0&&inside[parent]);
        if(!inside[i])continue;
        p->accum[i].t[0]+=delta.x;p->accum[i].t[1]+=delta.y;p->accum[i].t[2]+=delta.z;p->changed[i]|=1;
    }
    int parent=p->parent[root];
    if(parent>=0){
        delta=rotate(conj(p->accum[parent].q),delta);
        delta.x/=p->accum[parent].s[0];delta.y/=p->accum[parent].s[1];delta.z/=p->accum[parent].s[2];
    }
    p->local[root].t[0]+=delta.x;p->local[root].t[1]+=delta.y;p->local[root].t[2]+=delta.z;p->changed[root]|=4;
}
static int validq(g6v_quat q){float n=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;return n>.98f&&n<1.02f;}
static int bone(const struct g6v_pose* p,int i){return i>=0&&(unsigned)i<p->count;}
/* 1: clavicle/arm and its twist helpers; 2: fingers/attachments below wrist.
 * Only the former belongs to VRIK. Keep native finger/grip animation. */
static void arm_mask(const struct g6v_pose* p,const struct g6v_rig* r,unsigned char* mask){
    for(unsigned i=0;i<p->count;++i){int par=p->parent[i];
        mask[i]=par>=0?mask[par]:0;
        for(unsigned e=0;e<2;++e){
            if((int)i==r->arm[e][0])mask[i]=1;
            if(par==r->arm[e][3])mask[i]=2;
        }
    }
}
static void reset_arms(struct g6v_pose* p,const struct g6v_rig* r){
    unsigned char mask[G6V_MAX_BONES];arm_mask(p,r,mask);
    for(unsigned i=0;i<p->count;++i){
        if(!mask[i])continue;
        if(mask[i]==1){
            p->local[i].q=p->rest[i]->q;
            for(unsigned k=0;k<3;++k)p->local[i].t[k]=p->rest[i]->t[k];
            p->changed[i]|=6;
        }
        int par=p->parent[i];g6v_qts* parent=&p->accum[par];
        g6v_vec at=v(p->local[i].t[0]*parent->s[0],p->local[i].t[1]*parent->s[1],p->local[i].t[2]*parent->s[2]);
        at=add(pos(p,par),rotate(parent->q,at));
        p->accum[i].q=norm(qm(parent->q,p->local[i].q));
        p->accum[i].t[0]=at.x;p->accum[i].t[1]=at.y;p->accum[i].t[2]=at.z;p->changed[i]|=1;
    }
}
static int valid(const struct g6v_pose* p,const struct g6v_rig* r,const g6v_target* t){
    if(!p||!r||!t||!p->local||!p->accum||!p->parent||!p->changed||!p->rest||!p->count||p->count>G6V_MAX_BONES)return 0;
    for(unsigned i=0;i<p->count;++i){
        if(p->parent[i]>=0&&(unsigned)p->parent[i]>=i)return 0;
        if(!validq(p->accum[i].q)||!validq(p->local[i].q))return 0;
        for(unsigned k=0;k<3;++k)if(!finite(p->accum[i].t[k])||!finite(p->local[i].t[k])||
            !(p->accum[i].s[k]>=0&&p->accum[i].s[k]<16))return 0;
    }
    if(!bone(p,r->head))return 0;
    for(unsigned k=0;k<G6V_CHAIN;++k)if(!bone(p,r->spine[k])||!descendant(p,r->head,r->spine[k]))return 0;
    for(unsigned e=0;e<2;++e)for(unsigned k=0;k<4;++k){
        if(!bone(p,r->arm[e][k]))return 0;
        if(k&&p->parent[r->arm[e][k]]!=r->arm[e][k-1])return 0;
    }
    unsigned char mask[G6V_MAX_BONES];arm_mask(p,r,mask);
    for(unsigned i=0;i<p->count;++i)if(mask[i]){
        int par=p->parent[i];if(par<0)return 0;
        if(mask[i]==1){
            if(!p->rest[i]||!validq(p->rest[i]->q))return 0;
            for(unsigned k=0;k<3;++k)if(!finite(p->rest[i]->t[k]))return 0;
        }
        for(unsigned k=0;k<3;++k)if(!(p->accum[par].s[k]>.001f))return 0;
    }
    int ends[3]={r->head,r->arm[0][3],r->arm[1][3]};
    for(unsigned j=0;j<3;++j){int parent=p->parent[ends[j]];
        if(parent>=0)for(unsigned k=0;k<3;++k)if(!(p->accum[parent].s[k]>.001f))return 0;}
    for(unsigned j=0;j<3;++j)if(!validq(t[j].q)||!finite(t[j].p.x)||!finite(t[j].p.y)||!finite(t[j].p.z))return 0;
    return len(sub(t[0].p,pos(p,r->head)))<4.f;
}
int g6v_solve(struct g6v_pose* p,const struct g6v_rig* r,const g6v_target t[3]){
    if(!valid(p,r,t))return 0;
    for(unsigned i=0;i<p->count;++i)p->changed[i]=0;
    g6v_quat initial[G6V_CHAIN];for(unsigned j=0;j<G6V_CHAIN;++j)initial[j]=p->local[r->spine[j]].q;
    /* Distributed CCD bends spine and neck while pelvis/root/legs stay native. */
    for(unsigned pass=0;pass<4;++pass)for(int j=G6V_CHAIN-1;j>=0;--j){
        int b=r->spine[j],par=p->parent[b];g6v_vec pivot=pos(p,b);
        g6v_quat delta=limit(between(sub(pos(p,r->head),pivot),sub(t[0].p,pivot)),.035f);
        g6v_quat parent=par>=0?p->accum[par].q:ident();
        g6v_quat proposed=qm(conj(parent),qm(delta,p->accum[b].q));
        g6v_quat constrained=qm(limit(qm(proposed,conj(initial[j])),j<8?.13f:.21f),initial[j]);
        turn(p,b,qm(qm(parent,constrained),conj(p->accum[b].q)));
    }
    turn(p,r->head,qm(t[0].q,conj(p->accum[r->head].q)));
    place(p,r->head,t[0].p);
    /* Rebuild both arm subtrees from immutable bind locals, after torso IK.
     * No animated elbow pole, shoulder shrug or axial twist survives ADS. */
    reset_arms(p,r);
    g6v_vec right=unit(sub(pos(p,r->arm[1][1]),pos(p,r->arm[0][1])));
    g6v_vec up=v(0,0,1),forward=unit(cross(up,right));
    for(unsigned e=0;e<2;++e){
        int upper=r->arm[e][1],fore=r->arm[e][2],hand=r->arm[e][3];
        g6v_vec target=t[e+1].p;
        g6v_vec a=pos(p,upper),b=pos(p,fore),c=pos(p,hand),d=sub(target,a);
        float l1=len(sub(b,a)),l2=len(sub(c,b)),distance=len(d);
        if(!(l1>.05f&&l1<.7f&&l2>.05f&&l2<.7f))return 0;
        g6v_vec direction=distance>1e-5f?mul(d,1/distance):unit(sub(c,a));
        /* Distribute extra reach over both segments instead of pulling only
         * the wrist off the forearm. Keep a small bend at full extension. */
        if(distance>l1+l2-.002f){float stretch=(distance+.002f)/(l1+l2);l1*=stretch;l2*=stretch;}
        distance=clamp(distance,ab(l1-l2)+.002f,l1+l2-.002f);
        float along=(l1*l1+distance*distance-l2*l2)/(2*distance);
        float height=sq(clamp(l1*l1-along*along,0,l1*l1));
        g6v_vec hint=sub(mul(right,e?.45f:-.45f),up);
        g6v_vec pole=sub(hint,mul(direction,dot(hint,direction)));
        if(len(pole)<.005f)pole=sub(forward,mul(direction,dot(forward,direction)));
        if(len(pole)<.005f)pole=cross(direction,v(0,1,0));
        g6v_vec elbow=add(a,add(mul(direction,along),mul(unit(pole),height)));
        turn(p,upper,between(sub(b,a),sub(elbow,a)));
        place(p,fore,elbow);
        b=pos(p,fore);c=pos(p,hand);
        turn(p,fore,between(sub(c,b),sub(target,b)));
        turn(p,hand,qm(t[e+1].q,conj(p->accum[hand].q)));
        place(p,hand,target);
    }
    return 1;
}
unsigned g6v_view_reason(const struct g6v_view* v){
    if(!v||!v->player||!v->schema||!v->gameplay_director||!v->gameplay_camera)return G6V_NO_PLAYER;
    if(v->mode!=2||v->camera_vtable!=0xa6def70ull||v->selected_camera!=v->gameplay_camera||
       v->selected_director!=v->gameplay_director)return G6V_OTHER_CAMERA;
    if(v->previous_director!=v->gameplay_director||v->previous_camera!=v->gameplay_camera||!v->exclusive_gameplay)return G6V_BLENDING;
    return G6V_FIRST_PERSON;
}
unsigned g6v_gate_step(struct g6v_gate* s,const struct g6v_view* v,uint64_t seq,int fresh){
    unsigned reason=g6v_view_reason(v);
    if(reason!=G6V_FIRST_PERSON||!fresh||!seq){
        if(s->active)++s->epoch;s->active=0;s->player=s->schema=s->camera=s->sequence=0;
        return reason==G6V_FIRST_PERSON?G6V_STALE_INPUT:reason;
    }
    if(!s->active||s->player!=v->player||s->schema!=v->schema||s->camera!=v->gameplay_camera||seq<s->sequence){
        ++s->epoch;s->active=1;s->player=v->player;s->schema=v->schema;s->camera=v->gameplay_camera;s->sequence=seq;
        return G6V_RECALIBRATING;
    }
    s->sequence=seq;return G6V_FIRST_PERSON;
}
