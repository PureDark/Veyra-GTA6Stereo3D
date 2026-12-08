#include "motion_blur_scale.h"
__attribute__((section(".g6_history"),visibility("hidden"))) struct g6mb_state g6n_motion_blur_storage;
static uint32_t raw(float x){union{float f;uint32_t u;}v={x};return v.u;}
static int positive(float x){uint32_t u=raw(x);return !(u>>31)&&(u&0x7f800000u)&&((u&0x7f800000u)!=0x7f800000u);}
float G6MB_ABI g6mb_factor(struct g6mb_state* s,const struct g6mb_identity* id,float dt){
    if(!s||!id)return 1.f;
    if(__atomic_exchange_n(&s->lock,1,__ATOMIC_ACQUIRE))return 1.f;
    float result=1.f;
    if(!id->enabled||!id->generation||!positive(dt)){
        s->valid=0;goto done;
    }
    if(s->valid&&id->epoch==s->current.epoch&&id->reset_event==s->current.reset_event){
        if(id->generation==s->current.generation){
            if(raw(dt)==raw(s->timestep))result=s->factor;
            else s->valid=0;
            goto done;
        }
        if(id->generation<s->current.generation)goto done;
        if(id->generation-s->current.generation==1)
            result=(float)((double)dt/((double)dt+(double)s->timestep));
    }
    s->current=*id;s->timestep=dt;s->factor=result;s->valid=1;
done:
    __atomic_store_n(&s->lock,0,__ATOMIC_RELEASE);return result;
}
void G6MB_ABI g6n_motion_blur_apply(unsigned site,const void* postfx,float* strength){
    if(site>1||!postfx||!strength)return;
    // User-requested blur disable in both data and native-camera comparison.
    // Leave the native MV field and the other constant-buffer lanes intact.
    *strength=0.f;
}
