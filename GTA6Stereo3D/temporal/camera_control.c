#include "openxr_camera.h"
#ifdef G6_ENABLE_VRIK
#include "vrik_native.h"
#endif
static void copy(void* d,const void* s,unsigned n){unsigned char* a=d;const unsigned char* b=s;while(n--)*a++=*b++;}
static float absf(float x){return x<0?-x:x;}
static float clamp(float x,float a,float b){return x<a?a:x>b?b:x;}
static int finite(float x){union{float f;uint32_t u;}v={x};return (v.u&0x7f800000u)!=0x7f800000u;}
static float root(float x){float y;__asm__("sqrtss %1,%0":"=x"(y):"x"(x));return y;}
static float atan1(float x){
    int reciprocal=x>1;if(reciprocal)x=1/x;
    int shift=x>.41421356f;if(shift)x=(x-1)/(x+1);
    float x2=x*x,t=x,result=x;
    for(unsigned n=1;n<9;++n){t*=-x2;result+=t/(float)(2*n+1);}
    if(shift)result+=.7853981634f;return reciprocal?1.570796327f-result:result;
}
static float tangent(float x){
    float x2=x*x,s=x*(1+x2*(-1.f/6+x2*(1.f/120+x2*(-1.f/5040+x2/362880))));
    float c=1+x2*(-.5f+x2*(1.f/24+x2*(-1.f/720+x2/40320)));
    return s/c;
}
static float atan_signed(float x){return x<0?-atan1(-x):atan1(x);}
static int reject(struct g6a_camera_state* s,unsigned status){
    s->status=status;
    if(s->active){++s->history;s->active=0;}
    s->previous_eye[0]=s->previous_eye[1]=s->previous_render=0;
    return 0;
}
int g6a_accept(struct g6a_camera_state* s,const struct g6a_control_mailbox* source,uint64_t session,uint64_t now){
    const uint64_t before=__atomic_load_n(&source->guard,__ATOMIC_ACQUIRE);if(!before||(before&1))return 0;
    struct g6a_control c;copy(&c,&source->control,sizeof(c));
    __atomic_thread_fence(__ATOMIC_ACQUIRE);if(before!=__atomic_load_n(&source->guard,__ATOMIC_RELAXED))return 0;
    if(c.session!=session||!c.client_nonce||!c.sequence||(c.client_nonce==s->client&&c.sequence<=s->sequence))return 0;
    if(c.client_nonce!=s->client){s->sequence=0;s->sensor_received=0;s->active=0;++s->history;}
    s->client=c.client_nonce;s->sequence=c.sequence;s->received=now;
    if(c.head_valid&&(c.sensor_frame!=s->sensor_frame||c.sensor_time!=s->sensor_time)){
        s->sensor_frame=c.sensor_frame;s->sensor_time=c.sensor_time;s->sensor_received=now;
    }
    copy(&s->command,&c,sizeof(c));return 1;
}
int g6a_solve(struct g6a_camera_state* s,const float view[16],const float p[16],const float inverse[16],uint64_t frame,uint64_t now){
    const struct g6a_control* c=&s->command;
    s->status=G6A_CAMERA_OFF;
    if(!c->enabled||!s->received||now<s->received||now-s->received>500000||c->not_before_frame>frame){
        return reject(s,c->enabled?G6A_CAMERA_STALE:G6A_CAMERA_OFF);
    }
    for(unsigned i=0;i<16;++i)if(!finite(p[i])||!finite(view[i])||!finite(inverse[i]))return reject(s,G6A_CAMERA_UNSUPPORTED);
    if(p[0]<=.05f||p[5]<=.05f||p[11]!=-1||p[15]!=0||p[14]<=0)return reject(s,G6A_CAMERA_UNSUPPORTED);
    if(!g6a_xr_mode(c->projection)&&absf((p[5]/p[0])/(c->screen_width/c->screen_height)-1)>.025f)return reject(s,G6A_CAMERA_UNSUPPORTED);
    for(unsigned row=0;row<4;++row)for(unsigned col=0;col<4;++col){
        float n=0;for(unsigned k=0;k<4;++k)n+=view[row*4+k]*inverse[k*4+col];
        if(absf(n-(row==col?1.f:0.f))>.01f)return reject(s,G6A_CAMERA_UNSUPPORTED);
    }
    // Direct matrix control: native collision integration is intentionally deferred.
    float separation=c->eye_separation,convergence=c->convergence,offset[2][3]={{0}},focal[2][2]={{1,1},{1,1}},shift[2][2]={{0}};
    if(g6a_xr_mode(c->projection)){
        if(!c->head_valid||!s->sensor_received||now<s->sensor_received||now-s->sensor_received>250000)return reject(s,G6A_CAMERA_STALE);
        struct g6a_vr_pose vr;copy(&vr,(const unsigned char*)c+offsetof(struct g6a_control,eyes),sizeof(vr));
        float fx[2]={vr.focal_y[0]*9.f/16.f,vr.focal_y[1]*9.f/16.f};
        if(g6a_xr_fov(c->projection))copy(fx,(const unsigned char*)c+offsetof(struct g6a_control,eyes)+offsetof(struct g6a_vr_fov,focal_x),sizeof(fx));
        if(c->projection==G6A_OPENXR_MONO){
            for(unsigned j=0;j<3;++j)if(vr.position[0][j]!=vr.position[1][j])return reject(s,G6A_CAMERA_UNSUPPORTED);
            for(unsigned j=0;j<4;++j)if(vr.rotation[0][j]!=vr.rotation[1][j])return reject(s,G6A_CAMERA_UNSUPPORTED);
            for(unsigned j=0;j<2;++j)if(vr.principal[0][j]!=vr.principal[1][j])return reject(s,G6A_CAMERA_UNSUPPORTED);
            if(fx[0]!=fx[1]||vr.focal_y[0]!=vr.focal_y[1])return reject(s,G6A_CAMERA_UNSUPPORTED);
        }
        for(unsigned eye=0;eye<2;++eye){
            struct g6a_eye_camera* out=&s->eyes[eye];float local[16];g6xr_local(local,&vr,eye);
            g6xr_mul(out->inverse,local,inverse);g6xr_rigid_inverse(out->view,out->inverse);
            copy(out->projection,p,64);out->projection[5]=vr.focal_y[eye];out->projection[0]=fx[eye];
            out->projection[8]=vr.principal[eye][0];out->projection[9]=vr.principal[eye][1];
        }
        s->sensor_age=(uint32_t)(now-s->sensor_received);
    }else{
    if(c->projection==G6A_KEEP_FOV){
        float f=c->screen_height*p[5]*.5f,z=c->reference_depth,d=c->viewing_distance;
        float perceived=c->keep_fov_constraint?d*c->reference_scale*z/f:d;
        if(perceived<=0||f+perceived-d<=1e-8f)return reject(s,G6A_CAMERA_UNSUPPORTED);
        separation=c->physical_ipd*z/perceived;convergence=f*z/(f+perceived-d);
        if(f*separation/convergence>c->physical_ipd*1.00001f)convergence=f*separation/(c->physical_ipd*.98f);
        if(convergence<.1f||convergence>100)return reject(s,G6A_CAMERA_UNSUPPORTED);
    }else if(c->projection!=G6A_MANUAL&&c->projection!=G6A_WINDOW&&c->projection!=G6A_SANDBOX)return reject(s,G6A_CAMERA_UNSUPPORTED);
    const int tracked=c->head_valid&&s->sensor_received&&now>=s->sensor_received&&now-s->sensor_received<=250000;
    float center[3]={0,0,c->viewing_distance};
    if(tracked)for(unsigned j=0;j<3;++j)center[j]=(c->eyes[j]+c->eyes[j+3])*.5f;
    if(s->recenter!=c->recenter||!s->active){
        copy(s->center,center,sizeof(center));s->recenter=c->recenter;s->head_frame=0;
        s->head[0]=s->head[1]=s->head[2]=0;
    }
    float head[3]={0};
    if(tracked)for(unsigned j=0;j<3;++j)head[j]=(center[j]-s->center[j])*c->head_gain;
    float length=root(head[0]*head[0]+head[1]*head[1]+head[2]*head[2]);
    if(length>c->head_limit&&length>0)for(unsigned j=0;j<3;++j)head[j]*=c->head_limit/length;
    // The native projection can be rebuilt multiple times in one render.
    // Following must advance once, independently of that call count.
    if(s->head_frame!=frame){
        for(unsigned j=0;j<3;++j)s->head[j]+=(head[j]-s->head[j])*(1.f-clamp(c->head_smoothing,0,.98f));
        s->head_frame=frame;
    }
    s->sensor_age=tracked?(uint32_t)(now-s->sensor_received):0xffffffffu;
    float physical_ipd=c->physical_ipd;
    if(tracked){
        float distance=0;for(unsigned j=0;j<3;++j){float d=c->eyes[j+3]-c->eyes[j];distance+=d*d;}
        physical_ipd=root(distance);
        if(physical_ipd<.035f||physical_ipd>.09f||c->eyes[3]<=c->eyes[0])return reject(s,G6A_CAMERA_UNSUPPORTED);
    }
    for(unsigned eye=0;eye<2;++eye){
        const float side=eye?.5f:-.5f;
        float physical[3]={side*physical_ipd+s->head[0],s->head[1],s->head[2]};
        if(tracked)for(unsigned j=0;j<3;++j)physical[j]=c->eyes[eye*3+j]-center[j]+s->head[j];
        if(c->projection==G6A_WINDOW||c->projection==G6A_SANDBOX){
            if(tracked)for(unsigned j=0;j<3;++j)physical[j]=(physical[j]-s->head[j])*(c->physical_ipd/physical_ipd)+s->head[j];
            float scale=c->projection==G6A_SANDBOX?c->camera_scale:1.f/c->world_scale;
            float ex=physical[0],ey=physical[1],ez=c->viewing_distance+physical[2];
            if(ez<=.05f)return reject(s,G6A_CAMERA_UNSUPPORTED);
            focal[eye][0]=2*ez/(c->screen_width*p[0]);focal[eye][1]=2*ez/(c->screen_height*p[5]);
            offset[eye][0]=ex*scale;offset[eye][1]=ey*scale;offset[eye][2]=physical[2]*scale+c->camera_distance;
            if(c->projection==G6A_SANDBOX)offset[eye][2]+=(scale-1)*c->viewing_distance;
            shift[eye][0]=-2*ex/c->screen_width;shift[eye][1]=-2*ey/c->screen_height;
        }else{
            offset[eye][0]=side*separation+s->head[0];offset[eye][1]=s->head[1];offset[eye][2]=s->head[2];
            shift[eye][0]=-side*separation*p[0]/convergence;
            if(tracked){
                // PBZ's projective eye mapping preserves screen rays for yaw
                // and roll too. Merely rotating an IPD vector does not.
                const float f=c->screen_height*p[5]*.5f,a=f*separation/physical_ipd,b=1-a/convergence;
                const float denominator=c->viewing_distance+b*physical[2];
                if(denominator<=1e-8f)return reject(s,G6A_CAMERA_UNSUPPORTED);
                for(unsigned j=0;j<2;++j){
                    float principal=(j?c->screen_height:c->screen_width)*p[8+j]*.5f;
                    offset[eye][j]=(separation/physical_ipd)*(c->viewing_distance*physical[j]-principal*physical[2])/denominator;
                }
                offset[eye][2]=a*physical[2]/denominator;
                if(convergence+offset[eye][2]<=1e-8f)return reject(s,G6A_CAMERA_UNSUPPORTED);
                focal[eye][0]=focal[eye][1]=1+offset[eye][2]/convergence;
                shift[eye][0]=-offset[eye][0]*p[0]/convergence;shift[eye][1]=-offset[eye][1]*p[5]/convergence;
            }
        }
        if(c->horizontal_fov_offset){
            const float f=p[0]*focal[eye][0],total=p[8]+shift[eye][0];
            const float current=atan_signed((1+total)/f)-atan_signed((-1+total)/f);
            const float target=clamp(current+c->horizontal_fov_offset*.01745329252f,.01745329252f,3.124139361f);
            const float t=tangent(target*.5f),cot=(1-t*t)/(2*t),center=total/f;
            const float a=1+center*center,r=root(a+cot*cot);
            const float scale=1/((cot>0?a/(r+cot):r-cot)*f);
            for(unsigned j=0;j<2;++j){focal[eye][j]*=scale;shift[eye][j]=(p[8+j]+shift[eye][j])*scale-p[8+j];}
        }
        struct g6a_eye_camera* out=&s->eyes[eye];copy(out->view,view,64);copy(out->inverse,inverse,64);copy(out->projection,p,64);
        // Row-vector matrices: local eye translation post-multiplies view.
        for(unsigned j=0;j<3;++j){out->view[12+j]-=offset[eye][j];
            out->inverse[12+j]+=offset[eye][0]*inverse[j]+offset[eye][1]*inverse[4+j]+offset[eye][2]*inverse[8+j];}
        out->projection[0]*=focal[eye][0];out->projection[5]*=focal[eye][1];
        out->projection[8]+=shift[eye][0];out->projection[9]+=shift[eye][1];
    }
    }
    if(!s->active||s->settings!=c->settings){++s->history;s->previous_eye[0]=s->previous_eye[1]=0;s->previous_render=0;}
    s->active=1;s->settings=c->settings;s->applied=c->sequence;
    s->eye=c->projection==G6A_OPENXR_MONO?0:(s->frame==frame?s->eye:(s->frame?1-s->eye:G6A_LEFT));s->frame=frame;s->status=G6A_CAMERA_ACTIVE;
    copy(s->base.view,view,64);copy(s->base.projection,p,64);copy(s->base.inverse,inverse,64);return 1;
}
void g6a_camera_metadata(struct g6a_camera_state* s,uint32_t c[256],uint64_t viewport){
    c[G6A_STATUS]=s->status;c[G6A_HISTORY]=s->history;
    if(!s->active||s->frame!=g6a_u64(c+5)||s->viewport!=viewport||!(c[2]&1))return;
    const struct g6a_eye_camera* e=&s->eyes[s->eye];
    const unsigned char* expected=(const unsigned char*)e;const unsigned char* actual=(const unsigned char*)(c+16);
    for(unsigned i=0;i<192;++i)if(expected[i]!=actual[i]){reject(s,G6A_CAMERA_MISMATCH);c[G6A_STATUS]=s->status;c[G6A_HISTORY]=s->history;return;}
    c[G6A_EYE]=s->command.projection==G6A_OPENXR_MONO?G6A_MONO:s->eye;
    c[G6A_PROJECTION_MODE]=s->command.projection;g6a_put64(c+G6A_APPLIED,s->applied);c[G6A_SETTINGS]=s->settings;
    g6a_put64(c+G6A_PREVIOUS_EYE,s->previous_eye[s->eye]);g6a_put64(c+G6A_PREVIOUS_RENDER,s->previous_render);
    copy(c+G6A_BASE_VIEW,s->base.view,128);copy(c+G6A_LEFT_VIEW,s->eyes[0].view,128);copy(c+G6A_RIGHT_VIEW,s->eyes[1].view,128);
    g6a_put64(c+142,s->client);g6a_put64(c+G6A_APPLIED_TIME,s->received);g6a_put64(c+250,s->sequence);
    c[G6A_SENSOR_AGE_US]=s->sensor_age;
#ifdef G6_ENABLE_VRIK
    c[246]=g6v_status.reason|(g6v_status.write_enabled?0u:0x10000u);c[247]=(uint32_t)g6v_status.applied;
#endif
    s->previous_eye[s->eye]=s->frame;s->previous_render=s->frame;
}
