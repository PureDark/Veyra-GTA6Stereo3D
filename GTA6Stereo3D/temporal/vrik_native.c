#include "native.h"
#include "vrik_native.h"
#ifdef G6_ENABLE_POSE_OBSERVER
#include "pose_observer.h"
#endif
#pragma clang section text=".g6_vrik_code" rodata=".g6_vrik_rodata" bss=".g6_vrik_state" data=".g6_vrik_data"
extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6n_state g6n_storage;
struct g6v_mailbox g6v_incoming;
struct g6v_status g6v_status={.write_enabled=1};
static struct g6v_gate gate;
static g6v_qts local[G6V_MAX_BONES],accum[G6V_MAX_BONES];
static int16_t parents[G6V_MAX_BONES];
static unsigned char changed[G6V_MAX_BONES];
static const g6v_qts* rest[G6V_MAX_BONES];
static g6v_vec reference_head;
static g6v_quat grip[3];
static uint64_t tracking_client;
static uint64_t observed_guard,body_seen,sensor_seen,observed_sensor;
static uint64_t observed_camera_guard;
static unsigned have_body,have_camera;
static struct g6v_tracking latest_body;
static struct g6a_control latest_camera;
static unsigned tracking_settings;
struct g6v_axis_sample {
    uint64_t guard,actor,schema,camera,seen,body_seen,sensor_seen,generation;
    uint32_t epoch,bone;
    float axis[3];uint32_t reserved;
};
static struct g6v_axis_sample weapon_axes[2];
static unsigned weapon_axis_slot;
static uint64_t weapon_axis_generation;
struct g6v_shadow_sample {
    uint64_t guard,actor,schema,camera,seen,body_seen,sensor_seen,generation;
    uint64_t client,session,segments[16],extra;
    uint32_t epoch,settings,count,segment_count,primary;
    struct g6v_rig rig;
    g6v_target target[3];
};
static struct g6v_shadow_sample shadow_samples[2];
static unsigned shadow_slot;
static uint64_t shadow_generation;
struct g6v_shadow_status g6v_shadow_status;
/* Separate scratch: animation jobs and render preparation may overlap. */
#pragma clang section bss=".g6_vrik_shadow_state"
static g6v_qts shadow_local[G6V_MAX_BONES],shadow_accum[G6V_MAX_BONES];
static int16_t shadow_parents[G6V_MAX_BONES];
static unsigned char shadow_changed[G6V_MAX_BONES];
static const g6v_qts* shadow_rest[G6V_MAX_BONES];
#pragma clang section bss=".g6_vrik_state"
static void cp(void* dst,const void* src,unsigned n){unsigned char*d=dst;const unsigned char*s=src;while(n--)*d++=*s++;}
static uint64_t q(uint64_t p){return *(const volatile uint64_t*)p;}
static uint32_t u(uint64_t p){return *(const volatile uint32_t*)p;}
static int ptr(uint64_t p){return p>=0x100000000ull&&p<0x100000000000ull&&!(p&7);}
static g6v_vec vec(float x,float y,float z){return (g6v_vec){x,y,z};}
static g6v_vec minus(g6v_vec a,g6v_vec b){return vec(a.x-b.x,a.y-b.y,a.z-b.z);}
static g6v_vec plus(g6v_vec a,g6v_vec b){return vec(a.x+b.x,a.y+b.y,a.z+b.z);}
static g6v_quat inverse(g6v_quat a){return (g6v_quat){-a.x,-a.y,-a.z,a.w};}
static g6v_quat multiply(g6v_quat a,g6v_quat b){return (g6v_quat){a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,
    a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};}
static g6v_vec rotation(g6v_quat q,g6v_vec p){
    g6v_quat r=multiply(multiply(q,(g6v_quat){p.x,p.y,p.z,0}),inverse(q));return vec(r.x,r.y,r.z);
}
static int basis(uint64_t camera,uint64_t actor,g6v_quat* out,g6v_vec* origin,float* scale){
    float c[16],a[16],m[9];cp(c,(void*)(camera+0x20),64);cp(a,(void*)(actor+0x40),64);
    /* Same untracked native camera frame used by g6n_frame_at. Actor and
     * camera translations carry signed 32-metre cells in position.w. */
    int16_t ac[2],cc[2];cp(ac,a+15,4);cp(cc,c+15,4);
    float d[3]={c[12]-a[12]+32.f*(cc[0]-ac[0]),c[13]-a[13]+32.f*(cc[1]-ac[1]),c[14]-a[14]};
    *scale=1+a[7];if(!(*scale>.01f&&*scale<16.f))return 0;
    float xyz[3];for(unsigned j=0;j<3;++j){xyz[j]=0;
        for(unsigned k=0;k<3;++k)xyz[j]+=d[k]*a[j*4+k];
        xyz[j]/=*scale;if(!__builtin_isfinite(xyz[j])||xyz[j]<-64||xyz[j]>64)return 0;}
    *origin=vec(xyz[0],xyz[1],xyz[2]);
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j){
        unsigned row=i==0?0:i==1?2:1;float v=0;
        for(unsigned k=0;k<3;++k)v+=c[row*4+k]*a[j*4+k];m[j*3+i]=i==2?-v:v;
    }
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j){float d=0;for(unsigned k=0;k<3;++k)d+=m[k*3+i]*m[k*3+j];
        if(!(d>=(i==j?.98f:-.02f)&&d<=(i==j?1.02f:.02f)))return 0;}
    float det=m[0]*(m[4]*m[8]-m[5]*m[7])-m[1]*(m[3]*m[8]-m[5]*m[6])+m[2]*(m[3]*m[7]-m[4]*m[6]);
    if(!(det>.98f&&det<1.02f))return 0;
    float x,y,z,w,tr=m[0]+m[4]+m[8];
    if(tr>0){float s=2*__builtin_sqrtf(tr+1);w=s*.25f;x=(m[7]-m[5])/s;y=(m[2]-m[6])/s;z=(m[3]-m[1])/s;}
    else if(m[0]>m[4]&&m[0]>m[8]){float s=2*__builtin_sqrtf(1+m[0]-m[4]-m[8]);w=(m[7]-m[5])/s;x=s*.25f;y=(m[1]+m[3])/s;z=(m[2]+m[6])/s;}
    else if(m[4]>m[8]){float s=2*__builtin_sqrtf(1+m[4]-m[0]-m[8]);w=(m[2]-m[6])/s;x=(m[1]+m[3])/s;y=s*.25f;z=(m[5]+m[7])/s;}
    else{float s=2*__builtin_sqrtf(1+m[8]-m[0]-m[4]);w=(m[3]-m[1])/s;x=(m[2]+m[6])/s;y=(m[5]+m[7])/s;z=s*.25f;}
    float n=__builtin_sqrtf(x*x+y*y+z*z+w*w);*out=(g6v_quat){x/n,y/n,z/n,w/n};return 1;
}
static unsigned view_mode(void){
    unsigned n=u(0xdc27360);uint64_t table=q(0xdc27368);if(!n||n>4096||(n&(n-1))||!ptr(table))return ~0u;
    unsigned group=0x572bd4&(n-1);
    for(unsigned probe=0;probe<n&&probe<32;++probe){
        uint64_t at=table+(uint64_t)group*0x110;int end=0;
        for(unsigned s=0;s<16;++s){unsigned char control=*(const volatile unsigned char*)(at+s);end|=control==0x80;
            if(control<0x80&&u(at+0x10+s*16)==0x2b95ea5e){uint64_t value=q(at+0x18+s*16);return ptr(value)?u(value+0x98):~0u;}}
        if(end)break;group=(group+1)&(n-1);
    }return ~0u;
}
static int exclusive(uint64_t at,unsigned capacity,uint64_t expected){
    unsigned n=u(at+4);if(u(at)!=capacity||!n||n>capacity)return 0;
    float total=0;
    for(unsigned i=0;i<n;++i){uint64_t p=q(at+8+i*16);float weight=*(const volatile float*)(at+16+i*16);
        if(!(weight>=0&&weight<=1.001f)|| (weight>0&&p!=expected))return 0;total+=weight;}
    return total>.999f&&total<1.001f;
}
static struct g6v_view view(uint64_t actor,uint64_t schema){
    struct g6v_view v={0};v.player=q(0xe0dbcb0);v.schema=schema;
    if(v.player!=actor||!ptr(actor)){v.player=0;return v;}
    v.gameplay_director=q(0xb1b8a30);if(!ptr(v.gameplay_director))return v;
    v.gameplay_camera=q(v.gameplay_director+0x230);if(!ptr(v.gameplay_camera)){v.gameplay_camera=0;return v;}
    v.camera_vtable=q(v.gameplay_camera);v.mode=view_mode();
    v.selected_director=q(0xb1b8dc0);v.previous_director=q(0xb1b8db8);
    v.selected_camera=q(0xb1b8dd0);v.previous_camera=q(0xb1b8dd8);
    v.exclusive_gameplay=q(0xb1b8dc8)==v.gameplay_director&&q(v.gameplay_camera+0x258)==actor&&
        exclusive(0xb1b8c28,8,v.gameplay_director)&&exclusive(0xb1b8cb0,16,v.gameplay_camera);
    return v;
}
static uint64_t player_schema(uint64_t actor){
    if(!ptr(actor)||(*(const unsigned char*)(actor+0x30)&0xfe)!=2)return 0;
    unsigned id=u(actor+0x9c);uint64_t reg=0xeb6f6f0ull+((id>>17)&31)*0x238;
    unsigned stride=u(reg+0x14),kind=*(const unsigned char*)(reg+0x61);uint64_t indices=q(reg+0x20),pool=q(reg+0x30);
    if(!stride||stride>128||kind>=stride||!ptr(indices)||!ptr(pool))return 0;
    unsigned index=*(const uint16_t*)(indices+2ull*((id&0x1ffff)*stride+kind));if(index==65535)return 0;
    uint64_t base=q(pool+kind*16),size=q(pool+kind*16+8);if(!ptr(base)||size<0x20||size>0x10000)return 0;
    uint64_t component=base+index*size;if((q(component+8)&~15ull)!=actor)return 0;
    uint64_t drawable=q(component+0x18);if(!ptr(drawable))return 0;
    uint64_t resource=q(drawable+0x160);if(!ptr(resource))return 0;
    uint64_t link=q(resource+0x100);return ptr(link)?q(link+0x190):0;
}
static int rig_pose(uint64_t schema,unsigned n,struct g6v_rig* rig,uint64_t* data,int* weapon_hand,
                    int16_t* parent_out,g6v_qts* local_out,g6v_qts* accum_out,const g6v_qts** rest_out){
    static const uint32_t hashes[20]={0x9e0fb7af,0x41e5d6a1,0xe07293b0,0xf242374f,0x2b3fa955,0xfa0cc6e4,
        0xa54d1d66,0xa78f21ea,0x216b0232,0x5f057d66,0x4f97de8b,0x34c53e77,
        0xfb61fbb5,0x3363e579,0x052ea8fa,0xa49bbd43,0xb13045dc,0x0295d8f8,0xb409b89d,0xb35aba83};
    unsigned segments=u(schema+0x14),primary=u(schema+0x1d0),total=u(schema+0x1d4);
    if(!n||n>G6V_MAX_BONES||n!=total||!primary||primary>total||!segments||segments>16)return 0;
    uint64_t p=q(schema),first=q(schema+0x18),extra=q(schema+0x198);if(!ptr(p)||!ptr(first))return 0;
    uint64_t par=q(first+0x40);if(!ptr(par)||(total>primary&&!ptr(extra)))return 0;
    const int16_t* map=(const void*)(p+0x30+96*n);
    /* Full-detail player only. Sparse LOD bind-pose fallbacks need a separate
     * adapter; rejecting them is preferable to updating the wrong bone. */
    for(unsigned i=0;i<n;++i){if(map[i]!=(int)i)return 0;parent_out[i]=*(const int16_t*)((i<primary?par:extra)+2ull*(i<primary?i:i-primary));}
    int found[20];for(unsigned i=0;i<20;++i)found[i]=-1;weapon_hand[0]=weapon_hand[1]=-1;
    unsigned offset=0;
    for(unsigned s=0;s<segments;++s){uint64_t seg=q(schema+0x18+s*8);if(!ptr(seg))return 0;
        unsigned count=*(const uint16_t*)(seg+0x6c);uint64_t records=q(seg+0x28);if(!ptr(records)||offset+count>n)return 0;
        for(unsigned b=0;b<count;++b){unsigned hash=u(records+b*0x50+0x1c);
            /* Native sparse-pose fallback (0x2aa7100) copies the first 48
             * bytes of this same record as local bind QTS. t.w is metadata. */
            rest_out[offset+b]=(const g6v_qts*)(records+b*0x50);
            if(hash==0x83c1537cu||hash==0x7d177861u){unsigned e=hash==0x7d177861u;if(weapon_hand[e]!=-1)return 0;weapon_hand[e]=(int)(offset+b);}
            for(unsigned h=0;h<20;++h)if(hash==hashes[h]){if(found[h]!=-1)return 0;found[h]=(int)(offset+b);}}
        offset+=count;
    }
    if(offset!=n)return 0;for(unsigned h=0;h<20;++h)if(found[h]<0)return 0;
    cp(rig,found,sizeof(found));cp(local_out,(void*)p,n*48);cp(accum_out,(void*)(p+0x30+48*n),n*48);*data=p;return 1;
}
/* Shared targets are the head and attachment points, not wrist positions from
 * the other animation skeleton. Resolve each pose's actual wrist->WH frame. */
static int solve_tracked(struct g6v_pose* pose,const struct g6v_rig* rig,const int wh[2],const g6v_target tracked[3]){
    g6v_target target[3];cp(target,tracked,sizeof(target));
    for(unsigned e=0;e<2;++e){
        int wrist=rig->arm[e][3],bone=wh[e];
        if(bone<0||pose->parent[bone]!=wrist)return 0;
        g6v_quat relative=multiply(inverse(pose->accum[wrist].q),pose->accum[bone].q);
        g6v_vec offset=rotation(inverse(pose->accum[wrist].q),
            minus(vec(pose->accum[bone].t[0],pose->accum[bone].t[1],pose->accum[bone].t[2]),
                  vec(pose->accum[wrist].t[0],pose->accum[wrist].t[1],pose->accum[wrist].t[2])));
        target[e+1].q=multiply(tracked[e+1].q,inverse(relative));
        target[e+1].p=minus(tracked[e+1].p,rotation(target[e+1].q,offset));
    }
    return g6v_solve(pose,rig,target);
}
static void refresh_tracking(uint64_t now){
    /* A busy seqlock is not tracking loss. Keep the last complete valid sample
     * and its original age; never wait for the network writer on this thread. */
    uint64_t guard=__atomic_load_n(&g6v_incoming.guard,__ATOMIC_ACQUIRE);
    if(guard&&!(guard&1)&&guard!=observed_guard){
        struct g6v_mailbox mail;cp(&mail,&g6v_incoming,sizeof(mail));
        if(guard==mail.guard&&guard==__atomic_load_n(&g6v_incoming.guard,__ATOMIC_ACQUIRE)){
            observed_guard=guard;
            if(mail.input.session==g6n_configuration.session&&mail.input.client_nonce&&mail.input.sequence&&g6v_tracking_valid(&mail.input)){
                if(!have_body||mail.input.client_nonce!=latest_body.client_nonce||mail.input.sensor_frame!=observed_sensor){
                    observed_sensor=mail.input.sensor_frame;sensor_seen=now;}
                cp(&latest_body,&mail.input,sizeof(latest_body));body_seen=now;have_body=1;
            }
        }
    }
    const struct g6a_control_mailbox* source=&g6n_storage.exchange.incoming;
    guard=__atomic_load_n(&source->guard,__ATOMIC_ACQUIRE);
    if(guard&&!(guard&1)&&guard!=observed_camera_guard){
        struct g6a_control_mailbox camera;cp(&camera,source,sizeof(camera));
        if(guard==camera.guard&&guard==__atomic_load_n(&source->guard,__ATOMIC_ACQUIRE)){
            observed_camera_guard=guard;
            if(camera.control.session==g6n_configuration.session&&camera.control.client_nonce&&camera.control.sequence){
                cp(&latest_camera,&camera.control,sizeof(latest_camera));have_camera=1;}
        }
    }
}
static int tracking_fresh(uint64_t now){
    return have_body&&have_camera&&latest_body.enabled&&
        now>=body_seen&&now-body_seen<=G6V_TRACKING_TIMEOUT_US&&
        now>=sensor_seen&&now-sensor_seen<=G6V_TRACKING_TIMEOUT_US&&g6n_configuration.armed&&g6n_storage.ready&&
        latest_camera.enabled&&latest_camera.head_valid&&g6a_xr_fov(latest_camera.projection)&&
        latest_camera.client_nonce==latest_body.client_nonce&&latest_camera.settings==latest_body.settings;
}
static void publish_shadow(uint64_t actor,uint64_t schema,uint64_t camera,unsigned n,
                           const struct g6v_rig* rig,const g6v_target target[3],
                           const struct g6v_tracking* input,uint64_t now,uint64_t body,uint64_t sensor){
    unsigned segments=u(schema+0x14);if(!segments||segments>16)return;
    unsigned slot=__atomic_load_n(&shadow_slot,__ATOMIC_RELAXED)^1u;
    struct g6v_shadow_sample* dst=&shadow_samples[slot];uint64_t generation=++shadow_generation;
    __atomic_store_n(&dst->guard,generation*2+1,__ATOMIC_RELEASE);
    dst->actor=actor;dst->schema=schema;dst->camera=camera;dst->seen=now;
    dst->body_seen=body;dst->sensor_seen=sensor;dst->generation=generation;
    dst->client=input->client_nonce;dst->session=input->session;dst->settings=input->settings;
    dst->epoch=g6v_status.epoch;dst->count=n;dst->primary=u(schema+0x1d0);
    dst->extra=q(schema+0x198);dst->segment_count=segments;
    for(unsigned i=0;i<dst->segment_count;++i)dst->segments[i]=q(schema+0x18+i*8);
    cp(&dst->rig,rig,sizeof(*rig));cp(dst->target,target,sizeof(dst->target));
    __atomic_store_n(&dst->guard,generation*2+2,__ATOMIC_RELEASE);
    __atomic_store_n(&shadow_slot,slot,__ATOMIC_RELEASE);
}
static unsigned shadow_eligible(const struct g6v_shadow_sample* s,uint64_t actor,uint64_t now){
    if(!g6v_status.write_enabled||g6v_status.reason!=G6V_FIRST_PERSON||
       !g6n_configuration.armed||!g6n_storage.ready||s->session!=g6n_configuration.session||
       now<s->seen||now-s->seen>G6V_TRACKING_TIMEOUT_US||
       now<s->body_seen||now-s->body_seen>G6V_TRACKING_TIMEOUT_US||
       now<s->sensor_seen||now-s->sensor_seen>G6V_TRACKING_TIMEOUT_US)return G6V_STALE_INPUT;
    if(s->actor!=actor||s->schema!=g6v_status.schema||s->camera!=g6v_status.camera||s->epoch!=g6v_status.epoch||
       player_schema(actor)!=s->schema)return G6V_OTHER_CAMERA;
    struct g6v_view current=view(actor,s->schema);unsigned reason=g6v_view_reason(&current);
    if(reason!=G6V_FIRST_PERSON)return reason;
    if(current.gameplay_camera!=s->camera)return G6V_OTHER_CAMERA;
    /* A complete release or client change wins immediately. Busy publications
     * retain the previously completed target, with its original expiry. */
    uint64_t guard=__atomic_load_n(&g6v_incoming.guard,__ATOMIC_ACQUIRE);
    if(guard&&!(guard&1)){
        struct g6v_mailbox m;cp(&m,&g6v_incoming,sizeof(m));
        if(m.guard==guard&&guard==__atomic_load_n(&g6v_incoming.guard,__ATOMIC_ACQUIRE)&&g6v_tracking_valid(&m.input)&&
           (!m.input.enabled||m.input.client_nonce!=s->client||m.input.session!=s->session||m.input.settings!=s->settings))return G6V_STALE_INPUT;
    }
    const struct g6a_control_mailbox* source=&g6n_storage.exchange.incoming;
    guard=__atomic_load_n(&source->guard,__ATOMIC_ACQUIRE);
    if(guard&&!(guard&1)){
        struct g6a_control_mailbox m;cp(&m,source,sizeof(m));
        if(m.guard==guard&&guard==__atomic_load_n(&source->guard,__ATOMIC_ACQUIRE)&&
           (!m.control.enabled||!m.control.head_valid||!g6a_xr_fov(m.control.projection)||
            m.control.client_nonce!=s->client||m.control.session!=s->session||m.control.settings!=s->settings))return G6V_STALE_INPUT;
    }
    return G6V_FIRST_PERSON;
}
static int shadow_schema_matches(const struct g6v_shadow_sample* s,uint64_t schema){
    if(!ptr(schema)||schema==s->schema||q(schema+8)!=s->actor+0x40||
       u(schema+0x1d8)!=s->count||u(schema+0x1d4)!=s->count||u(schema+0x1d0)!=s->primary||
       u(schema+0x14)!=s->segment_count||q(schema+0x198)!=s->extra)return 0;
    for(unsigned i=0;i<s->segment_count;++i)if(q(schema+0x18+i*8)!=s->segments[i])return 0;
    return q(schema)!=q(s->schema);
}
void g6v_before_alternate_palette(uint64_t actor,void* argument){
    struct g6v_shadow_status* st=&g6v_shadow_status;
    __atomic_fetch_add(&st->calls,1,__ATOMIC_RELAXED);
    if(!ptr(actor)||actor!=q(0xe0dbcb0)||!g6n_configuration.time)return;
    if(__atomic_exchange_n(&st->lock,1,__ATOMIC_ACQUIRE)){__atomic_fetch_add(&st->busy,1,__ATOMIC_RELAXED);return;}
    uint64_t schema=(uint64_t)argument;st->actor=actor;st->schema=schema;
    struct g6v_shadow_sample sample;int valid=0;
    unsigned selected=__atomic_load_n(&shadow_slot,__ATOMIC_ACQUIRE);
    for(unsigned attempt=0;attempt<2;++attempt){
        const struct g6v_shadow_sample* src=&shadow_samples[selected^attempt];
        uint64_t guard=__atomic_load_n(&src->guard,__ATOMIC_ACQUIRE);if(!guard||(guard&1))continue;
        const volatile unsigned char* from=(const volatile unsigned char*)src;unsigned char* to=(unsigned char*)&sample;
        for(unsigned i=0;i<sizeof(sample);++i)to[i]=from[i];
        if(guard==sample.guard&&guard==__atomic_load_n(&src->guard,__ATOMIC_ACQUIRE)){valid=1;break;}
    }
    st->reason=G6V_STALE_INPUT;if(!valid)goto done;
    uint64_t now=((uint64_t(*)(void))g6n_configuration.time)();
    st->reason=shadow_eligible(&sample,actor,now);if(st->reason!=G6V_FIRST_PERSON)goto done;
    struct g6v_rig rig;uint64_t data;int weapon_hand[2];
    if(!shadow_schema_matches(&sample,schema)||!rig_pose(schema,sample.count,&rig,&data,weapon_hand,
       shadow_parents,shadow_local,shadow_accum,shadow_rest)){st->reason=G6V_INVALID_RIG;goto done;}
    const int* a=(const int*)&rig;const int* b=(const int*)&sample.rig;
    for(unsigned i=0;i<20;++i)if(a[i]!=b[i]){st->reason=G6V_INVALID_RIG;goto done;}
    struct g6v_pose pose={sample.count,shadow_parents,shadow_local,shadow_accum,shadow_changed,shadow_rest};
    if(!solve_tracked(&pose,&rig,weapon_hand,sample.target)){st->reason=G6V_INVALID_RIG;goto done;}
    now=((uint64_t(*)(void))g6n_configuration.time)();
    st->reason=shadow_eligible(&sample,actor,now);if(st->reason!=G6V_FIRST_PERSON)goto done;
    if(!shadow_schema_matches(&sample,schema)||q(schema)!=data){st->reason=G6V_INVALID_RIG;goto done;}
    for(unsigned i=0;i<sample.count;++i){
        if(shadow_changed[i]&2)cp((void*)(data+i*48),&shadow_local[i].q,16);
        if(shadow_changed[i]&4)cp((void*)(data+i*48+16),shadow_local[i].t,12);
        if(shadow_changed[i]&1)cp((void*)(data+0x30+48*sample.count+i*48),shadow_accum+i,48);
    }
    st->generation=sample.generation;++st->applied;
done:
    if(st->reason!=G6V_FIRST_PERSON)++st->rejected;
    __atomic_store_n(&st->lock,0,__ATOMIC_RELEASE);
}
static void publish_weapon_axis(uint64_t actor,uint64_t schema,uint64_t camera,int bone,uint64_t now,uint64_t used_body,uint64_t used_sensor){
    if(bone<0||bone>=G6V_MAX_BONES)return;
    g6v_vec x=rotation(accum[bone].q,vec(1,0,0));float world[16],axis[3];
    cp(world,(void*)(actor+0x40),sizeof(world));
    float length2=0;
    for(unsigned k=0;k<3;++k){axis[k]=x.x*world[k]+x.y*world[4+k]+x.z*world[8+k];length2+=axis[k]*axis[k];}
    if(!__builtin_isfinite(length2)||length2<1e-8f)return;
    float length=__builtin_sqrtf(length2);
    for(unsigned k=0;k<3;++k)axis[k]/=length;
    unsigned slot=__atomic_load_n(&weapon_axis_slot,__ATOMIC_RELAXED)^1u;
    struct g6v_axis_sample* dst=&weapon_axes[slot];uint64_t generation=++weapon_axis_generation;
    __atomic_store_n(&dst->guard,generation*2+1,__ATOMIC_RELEASE);
    dst->actor=actor;dst->schema=schema;dst->camera=camera;dst->seen=now;
    dst->body_seen=used_body;dst->sensor_seen=used_sensor;dst->generation=generation;
    dst->epoch=g6v_status.epoch;dst->bone=(unsigned)bone;
    for(unsigned k=0;k<3;++k)dst->axis[k]=axis[k];
    __atomic_store_n(&dst->guard,generation*2+2,__ATOMIC_RELEASE);
    __atomic_store_n(&weapon_axis_slot,slot,__ATOMIC_RELEASE);
}
/* These are the verified 0x798130 / 0x796cc0 ECS getters. The attachment
 * registry handle below is deliberately not compared with the gun's ECS id. */
static uint64_t weapon_player_component(unsigned id,unsigned selector,uint64_t minimum){
    if((id&0x3e0000)!=0x60000)return 0;
    unsigned stride=u(235851340);uint64_t indices=q(235851352),pools=q(235851368);
    if(!stride||stride>256||selector>=stride||!ptr(indices)||!ptr(pools))return 0;
    unsigned index=*(const volatile uint16_t*)(indices+2ull*((id&0x1ffff)*stride+selector));
    if(index==65535)return 0;
    uint64_t at=pools+selector*16,base=q(at),size=q(at+8);
    return ptr(base)&&size>=minimum&&size<=0x10000?base+index*size:0;
}
static uint64_t active_weapon_entity(uint64_t actor){
    unsigned id=u(actor+0x9c);
    uint64_t wc=weapon_player_component(id,0x4b,0x1499),ac=weapon_player_component(id,0x19,0x190);
    if(!wc||!ac)return 0;
    unsigned slot=*(const volatile unsigned char*)(wc+0x1498);uint64_t entries=q(wc+0x1488);
    if(slot==255||!ptr(entries))return 0;
    uint64_t entry=q(entries+slot*8);if(!ptr(entry)||q(entry)!=actor)return 0;
    uint64_t a=q(entry+0x80),b=q(entry+0x88);unsigned tag=u(entry+0x90),sentinel=u(230253152);
    if((!a||!b)&&tag==sentinel)return 0;
    unsigned count=u(ac+0x184);uint64_t table=q(ac+0x188);if(!count||count>1024||!ptr(table))return 0;
    uint64_t record=0,record_a=0,record_b=0;unsigned record_tag=0,handle=0x1ffff;
    for(unsigned i=0;i<count;++i){uint64_t item=q(table+i*8);if(!ptr(item))return 0;
        uint64_t ia=q(item),ib=q(item+8);unsigned it=u(item+16);
        if((a&&b&&ia&&ib&&a==ia&&b==ib)||(it!=sentinel&&it==tag)){
            record=item;record_a=ia;record_b=ib;record_tag=it;handle=u(item+24);break;}}
    if(!record||(handle&0x1ffff)==0x1ffff)return 0;
    uint64_t registry=q(235846832);if(!ptr(registry))return 0;
    uint64_t base=q(registry),generations=q(registry+0x20);unsigned size=u(registry+8),mask=u(registry+0x28);
    if(!ptr(base)||!ptr(generations)||size<0x100||size>0x10000)return 0;
    unsigned value=u(generations+4ull*(handle&0x1ffff));uint64_t offset=(uint64_t)(handle&0x1ffff)*size;
    if((~value&mask)||(handle&0xfffe0000)!=(value&0x7fe0000)||offset>0xffffffffull)return 0;
    uint64_t gun=base+offset;
    if((u(gun+0x9c)&0x3e0000)!=0x80000)return 0;
    /* Fence identity against unequip/replacement; never retarget an old gun. */
    if(*(const volatile unsigned char*)(wc+0x1498)!=slot||q(wc+0x1488)!=entries||q(entries+slot*8)!=entry||
       q(entry+0x80)!=a||q(entry+0x88)!=b||u(entry+0x90)!=tag||u(record+24)!=handle||
       q(record)!=record_a||q(record+8)!=record_b||u(record+16)!=record_tag||u(ac+0x184)!=count||q(ac+0x188)!=table||
       u(generations+4ull*(handle&0x1ffff))!=value)return 0;
    return gun;
}
int g6v_weapon_axis(uint64_t root,uint64_t actor,float axis[3],uint64_t* generation){
    if(!axis||!generation||!ptr(root)||!ptr(actor)||actor!=q(0xe0dbcb0))return 0;
    struct g6v_status* st=&g6v_status;
    if(st->reason!=G6V_FIRST_PERSON||!st->write_enabled||st->player!=actor||
       !g6n_configuration.armed||!g6n_storage.ready||!g6n_configuration.time)return 0;
    uint64_t now=((uint64_t(*)(void))g6n_configuration.time)();
    unsigned selected=__atomic_load_n(&weapon_axis_slot,__ATOMIC_ACQUIRE);
    struct g6v_axis_sample sample;int valid=0;
    for(unsigned attempt=0;attempt<2;++attempt){
        const struct g6v_axis_sample* src=&weapon_axes[selected^attempt];
        uint64_t guard=__atomic_load_n(&src->guard,__ATOMIC_ACQUIRE);
        if(!guard||(guard&1))continue;
        const volatile unsigned char* from=(const volatile unsigned char*)src;unsigned char* to=(unsigned char*)&sample;
        for(unsigned i=0;i<sizeof(sample);++i)to[i]=from[i];
        if(guard!=sample.guard||guard!=__atomic_load_n(&src->guard,__ATOMIC_ACQUIRE))continue;
        if(sample.actor!=actor||sample.schema!=st->schema||sample.camera!=st->camera||sample.epoch!=st->epoch||
           now<sample.seen||now-sample.seen>G6V_TRACKING_TIMEOUT_US||
           now<sample.body_seen||now-sample.body_seen>G6V_TRACKING_TIMEOUT_US||
           now<sample.sensor_seen||now-sample.sensor_seen>G6V_TRACKING_TIMEOUT_US)continue;
        valid=1;break;
    }
    if(!valid)return 0;
    struct g6v_view current=view(actor,sample.schema);
    if(g6v_view_reason(&current)!=G6V_FIRST_PERSON||current.gameplay_camera!=sample.camera||
       player_schema(actor)!=sample.schema)return 0;
    uint64_t gun=active_weapon_entity(actor);
    if(!gun||q(root+832)!=gun)return 0;
    for(unsigned k=0;k<3;++k)axis[k]=sample.axis[k];
    *generation=sample.generation;return 1;
}
void g6v_after_pose(void* argument,const void* channels,const void* mapping){
#ifdef G6_ENABLE_POSE_OBSERVER
    uint64_t observer_token=0;unsigned observer_outcome=0;
#else
    (void)channels;(void)mapping;
#endif
    struct g6v_status* st=&g6v_status;__atomic_fetch_add(&st->calls,1,__ATOMIC_RELAXED);
    uint64_t schema=(uint64_t)argument,actor=q(0xe0dbcb0);
    if(!ptr(actor)||q(schema+8)!=actor+0x40||player_schema(actor)!=schema)return;
    if(__atomic_exchange_n(&st->lock,1,__ATOMIC_ACQUIRE))return;
    ++st->player_calls;__atomic_fetch_or(&g6n_storage.exchange.capabilities,G6V_CAPABILITY,__ATOMIC_RELAXED);
    struct g6v_view v=view(actor,schema);st->player=actor;st->schema=schema;st->camera=v.gameplay_camera;
    uint64_t now=((uint64_t(*)(void))g6n_configuration.time)();
    refresh_tracking(now);
    struct g6v_tracking input;cp(&input,&latest_body,sizeof(input));
    uint64_t used_body_seen=body_seen,used_sensor_seen=sensor_seen;
    if(tracking_client!=input.client_nonce||tracking_settings!=input.settings){gate.active=0;tracking_client=input.client_nonce;tracking_settings=input.settings;}
    st->reason=g6v_gate_step(&gate,&v,input.sequence,tracking_fresh(now));st->epoch=gate.epoch;st->sequence=input.sequence;
    if(st->reason!=G6V_FIRST_PERSON&&st->reason!=G6V_RECALIBRATING)goto done;
    unsigned n=u(schema+0x1d8);struct g6v_rig rig;uint64_t data;g6v_quat axes;g6v_vec origin;float scale;int weapon_hand[2];
    if(!rig_pose(schema,n,&rig,&data,weapon_hand,parents,local,accum,rest)||!basis(v.gameplay_camera,actor,&axes,&origin,&scale)){st->reason=G6V_INVALID_RIG;gate.active=0;goto done;}
    for(unsigned e=0;e<2;++e)if(weapon_hand[e]<0||parents[weapon_hand[e]]!=rig.arm[e][3]){st->reason=G6V_INVALID_RIG;gate.active=0;goto done;}
    int indices[3]={rig.head,rig.arm[0][3],rig.arm[1][3]};
    if(st->reason==G6V_RECALIBRATING){
        /* Capture only the model's head-joint to native eye offset. Tracking
         * is already recentered with the camera on PC; do not absorb the HMD
         * position/rotation again at enable, or animated head motion each frame. */
        grip[0]=multiply(inverse(axes),accum[indices[0]].q);
        reference_head=rotation(inverse(axes),minus(vec(accum[rig.head].t[0],accum[rig.head].t[1],accum[rig.head].t[2]),origin));
        reference_head=vec(reference_head.x*scale,reference_head.y*scale,reference_head.z*scale);
        ++st->calibrations;goto done;
    }
#ifdef G6_ENABLE_POSE_OBSERVER
    if(g6po_wanted()){
        struct g6po_input observe={0};
        observe.identity=(struct g6po_identity){actor,schema,data,(uint64_t)channels,(uint64_t)mapping,n,u(schema+0x14)};
        observe.stamp=(struct g6po_stamp){now,weapon_axis_generation,input.sequence,v.gameplay_camera,
            st->calls,st->player_calls,st->applied,st->reason,st->epoch};
        unsigned k=0;
        for(unsigned j=0;j<G6V_CHAIN;++j)observe.controlled[k++]=rig.spine[j];
        observe.controlled[k++]=rig.head;
        for(unsigned e=0;e<2;++e)for(unsigned j=0;j<4;++j)observe.controlled[k++]=rig.arm[e][j];
        observe.count=k;
        observer_token=g6po_begin(&observe,local,accum);
    }
#endif
    g6v_target target[3];
    for(unsigned j=0;j<3;++j){g6v_vec position;g6v_quat orient;cp(&position,input.pose[j].position,12);cp(&orient,input.pose[j].rotation,16);
        position=vec(position.x/scale,position.y/scale,position.z/scale);
        target[j].p=plus(origin,rotation(axes,position));
        if(!j){g6v_quat head_frame=multiply(axes,orient);target[j].q=multiply(head_frame,grip[0]);
            target[j].p=plus(target[j].p,rotation(head_frame,vec(reference_head.x/scale,reference_head.y/scale,reference_head.z/scale)));}
        else{
            /* Bone +X follows fingers, +Y points toward thumb. OpenXR grip
             * -Z follows the finger tube. Veyra adds user local calibration. */
            const g6v_quat bone_to_grip={-.5f,.5f,-.5f,.5f};
            target[j].q=multiply(multiply(axes,orient),bone_to_grip);
        }}
    struct g6v_pose pose={n,parents,local,accum,changed,rest};
    if(!solve_tracked(&pose,&rig,weapon_hand,target)){st->reason=G6V_INVALID_RIG;gate.active=0;goto done;}
#ifdef G6_ENABLE_POSE_OBSERVER
    observer_outcome|=G6PO_SOLVED;
#endif
    /* No original pose persists across frames: the native writer runs first
     * every time, including while suspended. Recheck before the first write. */
    struct g6v_view after=view(actor,schema);
    if(g6v_view_reason(&after)!=G6V_FIRST_PERSON||q(schema)!=data||u(schema+0x1d8)!=n||player_schema(actor)!=schema){
        gate.active=0;st->reason=G6V_OTHER_CAMERA;goto done;}
    /* Consume a completed release/replacement before publishing. A newer valid
     * pose or an in-progress write does not invalidate this frame's solution. */
    now=((uint64_t(*)(void))g6n_configuration.time)();
    refresh_tracking(now);
    if(!tracking_fresh(now)||latest_body.client_nonce!=input.client_nonce||latest_body.settings!=input.settings||
       now<used_body_seen||now-used_body_seen>G6V_TRACKING_TIMEOUT_US||now<used_sensor_seen||now-used_sensor_seen>G6V_TRACKING_TIMEOUT_US){
        gate.active=0;st->reason=G6V_STALE_INPUT;goto done;}
    if(st->write_enabled){
        for(unsigned i=0;i<n;++i){if(changed[i]&2)cp((void*)(data+i*48),&local[i].q,16);
            if(changed[i]&4)cp((void*)(data+i*48+16),local[i].t,12);
            if(changed[i]&1)cp((void*)(data+0x30+48*n+i*48),accum+i,48);}
        ++st->applied;
        publish_shadow(actor,schema,v.gameplay_camera,n,&rig,target,&input,now,used_body_seen,used_sensor_seen);
        publish_weapon_axis(actor,schema,v.gameplay_camera,weapon_hand[1],now,used_body_seen,used_sensor_seen);
#ifdef G6_ENABLE_POSE_OBSERVER
        observer_outcome|=G6PO_COMMITTED;
#endif
    }
done:
#ifdef G6_ENABLE_POSE_OBSERVER
    if(observer_token){
        struct g6po_stamp stamp={now,weapon_axis_generation,input.sequence,v.gameplay_camera,
            st->calls,st->player_calls,st->applied,st->reason,st->epoch};
        int solved=(observer_outcome&G6PO_SOLVED)!=0;
        g6po_finish(observer_token,&stamp,solved?local:0,solved?accum:0,solved?changed:0,observer_outcome);
    }
#endif
    if(st->reason!=G6V_FIRST_PERSON&&st->reason!=G6V_RECALIBRATING)++st->rejected;
    __atomic_store_n(&st->lock,0,__ATOMIC_RELEASE);
}
