#include "native.h"
#include "openxr_camera.h"
#ifdef G6_NATIVE_TEST
extern struct g6n_config test_config;
extern struct g6n_state test_state;
#define C (&test_config)
#define S (&test_state)
#else
extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6n_state g6n_storage;
#define C (&g6n_configuration)
#define S (&g6n_storage)
#endif
static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const unsigned char* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,unsigned n){const unsigned char* x=a;const unsigned char* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static float absf(float f){return f<0?-f:f;}
static float tangent(float x){float q=x*x;return x*(1+q*(-1.f/6+q*(1.f/120+q*(-1.f/5040+q/362880))))/(1+q*(-.5f+q*(1.f/24+q*(-1.f/720+q/40320))));}
static float atan1(float x){int reciprocal=x>1;if(reciprocal)x=1/x;int shift=x>.41421356f;if(shift)x=(x-1)/(x+1);float xx=x*x,t=x,r=x;for(unsigned i=1;i<9;++i){t*=-xx;r+=t/(float)(2*i+1);}if(shift)r+=.7853981634f;return reciprocal?1.570796327f-r:r;}
static int matches(const struct g6n_scene_fact* f,unsigned index,const unsigned char* v,uint64_t now){
    const struct g6a_eye_camera* actual=&f->eyes[f->eye<2?f->eye:0];const float* p=(const float*)(v+0x80);
    // Native render copies change the Z convention, but retain the camera's
    // lens centre, jitter and extent. Equal poses alone do not identify a frame.
    return f->stamp&&now>=f->stamp&&now-f->stamp<=250000&&
        equal(actual->view,v+0x40,64)&&equal(actual->inverse,v+0xc0,64)&&
        absf(p[0]-actual->projection[0])<=1e-5f&&absf(p[5]-actual->projection[5])<=1e-5f&&
        equal(p+8,actual->projection+8,8)&&equal(v+0x708,S->scene_jitter_fields[index],8)&&
        equal(v+0x720,S->scene_jitter_fields[index]+2,8);
}
// Protected by camera_lock, private PIC data; published native state ABI is unchanged.
static uint64_t aspect_owner;
static unsigned fact_projection[4];
static float original_aspect[2],written_aspect[2];
static float original_inverse_focal[2],written_inverse_focal[2];
static void restore_lens(struct g6n_scene* scene,uint64_t owner){
    if(scene->lens_owner!=owner)return;
    unsigned char* v=(unsigned char*)(owner+0x10);
    for(unsigned i=0;i<2;++i){
        if(equal(v+0x6f8+i*8,scene->written_lens+i*2,8))copy(v+0x6f8+i*8,scene->original_lens+i*2,8);
        if(equal(v+0x6d8+i*0x10,scene->written_fov+i,4))copy(v+0x6d8+i*0x10,scene->original_fov+i,4);
    }
    if(equal(v+0x6f0,written_inverse_focal,8))copy(v+0x6f0,original_inverse_focal,8);
    if(aspect_owner==owner){
        for(unsigned i=0;i<2;++i)if(equal(v+0x6dc+i*0x10,written_aspect+i,4))
            copy(v+0x6dc+i*0x10,original_aspect+i,4);
        aspect_owner=0;
    }
    scene->lens_owner=0;
}
void g6n_frame_at(float* frame,uint64_t owner){
    if(!C->scene_global||!S->ready||!C->armed||__atomic_exchange_n(&S->camera_lock,1,__ATOMIC_ACQUIRE))return;
    S->exchange.capabilities|=G6A_CAP_OPENXR|G6A_CAP_OPENXR_FOV|G6A_CAP_OPENXR_MONO;
    struct g6n_scene* scene=&S->scene;struct g6a_camera_state* s=&S->camera_control;
    float* global=(float*)C->scene_global;++scene->calls;scene->prepared=0;S->scene_jitter_source=0;
    // Native camera updates can retain the preceding frame's lens fields.
    // Remove only values we still own, before the next eye is constructed.
    restore_lens(scene,owner);
    // The global camera and this stack frame identify the gameplay camera.
    // Preserve the packed world-cell word at position.w, just like Freecam.
    if(scene->owner==owner&&equal(frame,scene->written,64)){
        copy(frame,scene->original,64);
        if(equal(global,scene->written,64))copy(global,scene->original,64);
    }
    uint64_t now=((uint64_t(*)(void))C->time)();
    g6a_accept(s,&S->exchange.incoming,C->session,now);
    if((!S->runtime.input.mode&&!S->runtime.camera_only)||now<S->main_viewport_time||now-S->main_viewport_time>250000||!equal(frame,global,64))goto off;
    // Native projection uses FOV/clip at +0x50/+0x54/+0x58. The four
    // preceding values are copied unchanged by e77140; they are not lens
    // centres and legitimately differ from 0.5 in the gameplay camera.
    if(!(frame[20]>1&&frame[20]<175&&frame[21]>0&&frame[22]>frame[21]))goto off;
    float identity[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1},p[16]={0};
    p[5]=1/tangent(frame[20]*.00872664626f);p[0]=p[5]/(16.f/9);p[10]=frame[21]/(frame[22]-frame[21]);p[11]=-1;p[14]=frame[21]*frame[22]/(frame[22]-frame[21]);
    uint64_t render=__atomic_load_n(&S->taa_count,__ATOMIC_ACQUIRE)+1,frame_id=render;
    const struct g6n_jitter_source* source=&S->jitter_source;
    uint64_t generation=__atomic_load_n(&source->frame,__ATOMIC_ACQUIRE);
    int generated=S->runtime.input.mode&&C->jitter_context&&C->jitter_slots&&generation&&now>=source->stamp&&now-source->stamp<=250000&&
        source->slot==*(const uint32_t*)C->jitter_slots&&source->settings==s->command.settings&&
        source->history==s->history+(!s->active||s->settings!=s->command.settings);
    if(generated)frame_id=generation;
    // not_before_frame belongs to the wire/render timeline, not generation IDs.
    if(s->command.not_before_frame>render||!g6a_solve(s,identity,p,identity,frame_id,now)){g6e_disable(&S->jitter);++scene->rejected;goto done;}
    if(generated&&source->eye==s->eye&&g6e_confirm(&S->jitter,generation,s->eye,s->history,s->settings))S->scene_jitter_source=generation;
    scene->owner=owner;scene->frame=s->frame;copy(scene->original,frame,64);
    for(unsigned e=0;e<2;++e)for(unsigned j=0;j<3;++j)scene->offset[e][j]=-s->eyes[e].view[12+j];
    if(g6a_xr_mode(s->command.projection)){
        const float* local=s->eyes[s->eye].inverse;const float* base=scene->original;
        for(unsigned j=0;j<3;++j){
            float axes[3]={base[j],base[8+j],-base[4+j]};
            for(unsigned row=0;row<4;++row){
                float value=local[4*row]*axes[0]+local[4*row+1]*axes[1]+local[4*row+2]*axes[2];
                unsigned dest=row==1?8:row==2?4:row*4;
                frame[dest+j]=row==2?-value:row==3?base[12+j]+value:value;
                global[dest+j]=frame[dest+j];
            }
        }
    }else for(unsigned j=0;j<3;++j){
        const float* d=scene->offset[s->eye];
        frame[12+j]+=d[0]*frame[j]+d[1]*frame[8+j]-d[2]*frame[4+j];
        global[12+j]=frame[12+j];
    }
    copy(scene->written,frame,64);scene->prepared=1;++scene->applied;goto done;
off:
    g6e_disable(&S->jitter);
    if(s->active)++s->history;s->active=0;s->status=G6A_CAMERA_OFF;++scene->rejected;
done:
    __atomic_store_n(&S->camera_lock,0,__ATOMIC_RELEASE);
    g6n_history_event(G6H_CAMERA);
}
int g6n_scene_viewport(void* pointer,uint64_t caller){
    if(!C->scene_global)return 0;
    void(*original)(void*)=(void*)C->viewport_update;unsigned char* v=pointer;
    if(!original)return 1;
    if(!S->ready||!C->armed||__atomic_exchange_n(&S->camera_lock,1,__ATOMIC_ACQUIRE)){original(pointer);return 1;}
    struct g6n_scene* scene=&S->scene;struct g6a_camera_state* s=&S->camera_control;
    original(pointer);
    if(caller==0xe7a433&&(uint64_t)pointer==scene->owner+0x10&&scene->prepared){
        scene->prepared=0;
        unsigned index=scene->next++%4;
        struct g6n_scene_fact* f=&scene->facts[index];
        S->scene_jitter_frames[index]=S->scene_jitter_source;fact_projection[index]=s->command.projection;
        S->scene_motion_modes[index]=0; // Native geometry always retains N-1 history.
        copy(S->scene_jitter_fields[index],v+0x708,8);copy(S->scene_jitter_fields[index]+2,v+0x720,8);
        f->stamp=0;f->eye=s->eye;f->settings=s->settings;f->history=s->history;f->sensor_age=s->sensor_age;
        f->applied=s->applied;f->client=s->client;f->received=s->received;f->sequence=s->sequence;
        copy(&f->base,v+0x40,192);
        copy(scene->original_lens,v+0x6f8,16);
        copy(original_inverse_focal,v+0x6f0,8);
        for(unsigned i=0;i<2;++i)copy(scene->original_fov+i,v+0x6d8+i*0x10,4);
        const int xr=g6a_xr_mode(s->command.projection);
        if(xr){
            float actualInverse[16];copy(actualInverse,f->base.inverse,64);
            g6xr_mul(f->base.inverse,s->eyes[f->eye].view,actualInverse);
            g6xr_rigid_inverse(f->base.view,f->base.inverse);
        }else for(unsigned j=0;j<3;++j){
            f->base.view[12+j]+=scene->offset[f->eye][j];
            for(unsigned k=0;k<3;++k)f->base.inverse[12+j]-=scene->offset[f->eye][k]*f->base.inverse[k*4+j];
        }
        float* p=(float*)(v+0x80);const float* jitter=(const float*)(v+0x708);
        for(unsigned e=0;e<2;++e){
            copy(&f->eyes[e],&f->base,sizeof(f->base));
            if(xr){
                g6xr_mul(f->eyes[e].inverse,s->eyes[e].inverse,f->base.inverse);
                g6xr_rigid_inverse(f->eyes[e].view,f->eyes[e].inverse);
            }else for(unsigned j=0;j<3;++j){
                f->eyes[e].view[12+j]-=scene->offset[e][j];
                for(unsigned k=0;k<3;++k)f->eyes[e].inverse[12+j]+=scene->offset[e][k]*f->base.inverse[k*4+j];
            }
            for(unsigned j=0;j<2;++j){
                f->eyes[e].projection[j*5]=p[j*5]*s->eyes[e].projection[j*5]/s->base.projection[j*5];
                f->eyes[e].projection[8+j]=(xr?jitter[j]:p[8+j])+s->eyes[e].projection[8+j];
            }
        }
        // Position has already passed through all native derived matrices. Only
        // the lens is changed here, before the native render viewport is copied.
        *(float*)(v+0x6d8)=2*atan1(1/f->eyes[f->eye].projection[5])*57.295779513f;
        float altFocal=1/tangent(*(float*)(v+0x6e8)*.00872664626f);
        altFocal*=s->eyes[f->eye].projection[5]/s->base.projection[5];
        *(float*)(v+0x6e8)=2*atan1(1/altFocal)*57.295779513f;
        for(unsigned j=0;j<2;++j){
            ((float*)(v+0x6f8))[j]=f->eyes[f->eye].projection[8+j]-jitter[j];
            if(xr)((float*)(v+0x700))[j]=s->eyes[f->eye].projection[8+j];
            else ((float*)(v+0x700))[j]+=s->eyes[f->eye].projection[8+j];
        }
        if(g6a_xr_fov(s->command.projection)){
            const struct g6a_eye_camera* eye=&f->eyes[f->eye];
            for(unsigned i=0;i<2;++i){
                float* aspect=(float*)(v+0x6dc+i*0x10);
                original_aspect[i]=*aspect;written_aspect[i]=eye->projection[5]/eye->projection[0];
                *aspect=written_aspect[i];
            }
            aspect_owner=scene->owner;
        }
        original(pointer);
        // Native e7a40c..e7a425 normally computes tanH/tanV before this
        // builder. Rebuilding matrices alone leaves these old focal lengths
        // behind. 15e6bb0 uses them for sky/world-ray reconstruction, so use
        // the FINAL native projection before any render viewport is copied.
        written_inverse_focal[0]=1/((float*)(v+0x80))[0];
        written_inverse_focal[1]=1/((float*)(v+0x80))[5];
        copy(v+0x6f0,written_inverse_focal,8);
        copy(scene->written_lens,v+0x6f8,16);
        for(unsigned i=0;i<2;++i)copy(scene->written_fov+i,v+0x6d8+i*0x10,4);
        scene->lens_owner=scene->owner;
        copy(&f->eyes[f->eye],v+0x40,192);
        f->stamp=((uint64_t(*)(void))C->time)();
    }else{
        int slot=g6n_viewport_member((uint64_t)pointer,caller);
        if(slot>=0){
            ++S->camera_calls;struct g6a_camera_state* dst=&S->camera_views[slot];dst->active=0;dst->status=G6A_CAMERA_MISMATCH;
            S->viewport_jitter_frames[slot]=0;
            uint64_t now=((uint64_t(*)(void))C->time)();
            for(unsigned n=0;n<4;++n){
                unsigned index=(scene->next-1-n)%4;
                struct g6n_scene_fact* f=&scene->facts[index];
                struct g6a_eye_camera* actual=&f->eyes[f->eye<2?f->eye:0];
                if(!matches(f,index,v,now))continue;
                const float* p=(const float*)(v+0x80);
                uint64_t generation=S->scene_jitter_frames[index];
                for(unsigned older=n+1;older<4&&generation;++older){
                    unsigned other=(scene->next-1-older)%4;
                    if(matches(&scene->facts[other],other,v,now)&&S->scene_jitter_frames[other]!=generation)generation=0;
                }
                copy(dst,s,sizeof(*dst));copy(&dst->base,&f->base,sizeof(f->base));copy(dst->eyes,f->eyes,sizeof(f->eyes));
                dst->command.projection=fact_projection[index];
                dst->frame=S->taa_count+1;dst->viewport=(uint64_t)pointer;dst->eye=f->eye;dst->active=1;dst->status=G6A_CAMERA_ACTIVE;
                dst->settings=f->settings;dst->history=f->history;dst->sensor_age=f->sensor_age;dst->applied=f->applied;
                dst->client=f->client;dst->received=f->received;dst->sequence=f->sequence;
                // Render copies convert the early forward-Z projection to
                // reversed-Z. Both eyes must use that final depth convention;
                // retain only the intended focal/centre differences per eye.
                for(unsigned e=0;e<3;++e){
                    float* out=e<2?dst->eyes[e].projection:dst->base.projection;
                    const float* source=e<2?f->eyes[e].projection:f->base.projection;
                    copy(out,p,64);
                    for(unsigned j=0;j<2;++j){
                        out[j*5]=p[j*5]*source[j*5]/actual->projection[j*5];
                        out[8+j]=p[8+j]+source[8+j]-actual->projection[8+j];
                    }
                }
                copy(&dst->eyes[f->eye],v+0x40,192);S->viewport_jitter_frames[slot]=generation;++S->camera_applied;break;
            }
            if(!dst->active)++S->camera_rejected;
        }
    }
    S->exchange.history=s->history?s->history:1;
    __atomic_store_n(&S->camera_lock,0,__ATOMIC_RELEASE);return 1;
}
