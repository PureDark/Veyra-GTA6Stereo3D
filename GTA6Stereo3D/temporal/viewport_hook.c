#include "native.h"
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
static float atan1(float x){int reciprocal=x>1;if(reciprocal)x=1/x;int shift=x>.41421356f;if(shift)x=(x-1)/(x+1);float xx=x*x,t=x,r=x;for(unsigned i=1;i<9;++i){t*=-xx;r+=t/(float)(2*i+1);}if(shift)r+=.7853981634f;return reciprocal?1.570796327f-r:r;}
// The native owner at 0x1d6f620 copies its source into four 0x730-byte
// viewports, then rebuilds each projection. TAA rotates among these copies.
// Establish their identity from those exact call sites, never matrix similarity.
static int member(uint64_t family,uint64_t pointer){
    if(!family||pointer<family+0x770)return -1;
    uint64_t d=pointer-family-0x770;
    return d%0x730==0&&d/0x730<4?(int)(d/0x730):-1;
}
static uint64_t owner(uint64_t pointer,uint64_t caller){
    unsigned offset=caller==0x1d6f688?0x770:caller==0x1d6f6df?0xea0:
                    caller==0x1d6f736?0x15d0:caller==0x1d6f78d?0x1d00:0;
    return offset&&pointer>offset?pointer-offset:0;
}
int g6n_viewport_member(uint64_t pointer,uint64_t caller){
    const uint64_t main=__atomic_load_n(&S->main_viewport,__ATOMIC_ACQUIRE);
    uint64_t family=owner(pointer,caller);
    if(family&&member(family,main)>=0){
        if(S->camera_family!=family){
            S->camera_family=family;
            for(unsigned i=0;i<4;++i)S->camera_views[i].owned=S->camera_views[i].frame=0;
            if(!C->scene_global){
                if(S->camera_control.active)++S->camera_control.history;
                S->camera_control.active=0;
            }
            S->camera_control.previous_eye[0]=S->camera_control.previous_eye[1]=S->camera_control.previous_render=0;
        }
        return member(family,pointer);
    }
    if(member(S->camera_family,main)>=0)return member(S->camera_family,pointer);
    return pointer==main?0:-1;
}
void g6n_viewport_at(void* pointer,uint64_t caller){
    if(g6n_scene_viewport(pointer,caller))return;
    void(*original)(void*)=(void*)C->viewport_update;
    if(!original)return;
    unsigned char* v=pointer;
    if(!S->ready||!C->armed||__atomic_exchange_n(&S->camera_lock,1,__ATOMIC_ACQUIRE)){
        original(pointer);return;
    }
    const int slot=g6n_viewport_member((uint64_t)pointer,caller);
    if(slot<0){__atomic_store_n(&S->camera_lock,0,__ATOMIC_RELEASE);original(pointer);return;}
    const uint64_t now=((uint64_t(*)(void))C->time)();
    struct g6a_camera_state* s=&S->camera_control;++S->camera_calls;
    struct g6a_camera_state* owned=&S->camera_views[slot];
    if(!S->camera_family&&s->viewport&&s->viewport!=(uint64_t)pointer){
        // Ownership belongs to a specific native camera, never a lookalike
        // matrix in a newly selected gameplay/cutscene viewport.
        s->owned=0;if(s->active)++s->history;s->active=0;
        s->previous_eye[0]=s->previous_eye[1]=s->previous_render=0;
    }
    // Undo only the input fields still equal to our last output. Fresh native
    // camera updates win; repeated projection rebuilds never accumulate offsets.
    if(owned->owned&&owned->viewport==(uint64_t)pointer){
        if(equal(v+0x40,owned->applied_view,64))copy(v+0x40,owned->base.view,64);
        if(equal(v+0xc0,owned->applied_inverse,64))copy(v+0xc0,owned->base.inverse,64);
        if(equal(v+0x6f8,owned->applied_lens,8))copy(v+0x6f8,owned->original_lens,8);
        if(equal(v+0x6d8,&owned->applied_fov,4))copy(v+0x6d8,&owned->original_fov,4);
    }
    s->owned=0;
    // Native reconstruction updates the base projection and all dependent
    // frustum/constant data. Applying the eye precedes the second native rebuild.
    original(pointer);
    g6a_accept(s,&S->exchange.incoming,C->session,now);
    // Camera calibration operates on the unjittered lens. Otherwise changing
    // FOV scales the jitter too, while the transport still reports native jitter.
    float projection[16];copy(projection,v+0x80,64);
    const float* jitter=(const float*)(v+0x708);
    projection[8]-=jitter[0];projection[9]-=jitter[1];
    if((!S->runtime.input.mode&&!S->runtime.camera_only)||now<S->main_viewport_time||now-S->main_viewport_time>250000){
        if(s->active)++s->history;s->active=0;s->status=G6A_CAMERA_OFF;
    }
    else if(g6a_solve(s,(const float*)(v+0x40),projection,(const float*)(v+0xc0),
                     __atomic_load_n(&S->taa_count,__ATOMIC_RELAXED)+1,now)){
        for(unsigned j=0;j<2;++j){
            s->base.projection[8+j]+=jitter[j];
            s->eyes[0].projection[8+j]+=jitter[j];s->eyes[1].projection[8+j]+=jitter[j];
        }
        struct g6a_eye_camera* eye=&s->eyes[s->eye];
        s->viewport=(uint64_t)pointer;copy(s->original_lens,v+0x6f8,8);copy(&s->original_fov,v+0x6d8,4);
        for(unsigned j=0;j<2;++j)s->applied_lens[j]=s->original_lens[j]+eye->projection[8+j]-s->base.projection[8+j];
        s->applied_fov=2*atan1(1/eye->projection[5])*57.295779513f;
        copy(v+0x40,eye->view,64);copy(v+0xc0,eye->inverse,64);copy(v+0x6f8,s->applied_lens,8);copy(v+0x6d8,&s->applied_fov,4);
        original(pointer);
        // Keep the native trig result, including its exact jitter, for matching
        // the frame later at TAA. Derive the target opposite-eye lens with the
        // same native focal values; the depth convention remains native.
        const unsigned opposite=1-s->eye;
        // Per-eye Z offsets can require different focals. Carry only the tiny
        // native trig correction across, not the selected eye's focal itself.
        s->eyes[opposite].projection[0]*=((float*)(v+0x80))[0]/eye->projection[0];
        s->eyes[opposite].projection[5]*=((float*)(v+0x80))[5]/eye->projection[5];
        copy(eye->projection,v+0x80,64);copy(s->applied_view,v+0x40,64);copy(s->applied_inverse,v+0xc0,64);
        s->owned=1;++S->camera_applied;
    }else ++S->camera_rejected;
    S->exchange.history=s->history?s->history:1;
    copy(owned,s,sizeof(*s));
    __atomic_store_n(&S->camera_lock,0,__ATOMIC_RELEASE);
}
void g6n_viewport(void* pointer){g6n_viewport_at(pointer,(uint64_t)__builtin_return_address(0));}
uint64_t g6n_camera_metadata(uint32_t camera[256],uint64_t viewport){
    struct g6a_camera_state* s=&S->camera_control;
    const int slot=member(S->camera_family,viewport);
    struct g6a_camera_state* fact=slot>=0?&S->camera_views[slot]:s;
    // Per-copy transforms/ownership, but one history and eye sequence per render.
    fact->history=s->history;
    fact->previous_eye[0]=s->previous_eye[0];fact->previous_eye[1]=s->previous_eye[1];fact->previous_render=s->previous_render;
    g6a_camera_metadata(fact,camera,viewport);
    s->history=fact->history;s->previous_eye[0]=fact->previous_eye[0];s->previous_eye[1]=fact->previous_eye[1];s->previous_render=fact->previous_render;
    return slot>=0&&camera[G6A_STATUS]==G6A_CAMERA_ACTIVE&&camera[G6A_EYE]<G6A_MONO?
        S->viewport_jitter_frames[slot]:0;
}
