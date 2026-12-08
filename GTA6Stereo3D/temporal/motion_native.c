#include "native.h"
#ifdef G6_ENABLE_BVH_OBSERVER
#include "observer.h"
#endif
#include "history_native.h"
#include "motion_native.h"
#include "motion_record.h"
#include "motion_transition.h"
#include "motion_field_shader_data.h"
#include "gi_probe_scope.h"
#include "motion_blur_scale.h"
#include "history_lux_native.h"
extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6n_state g6n_storage;
extern __attribute__((visibility("hidden"))) struct g6hn_state g6n_history_storage;
struct g6mn_frame {
    struct g6hc_camera camera;
    uint64_t epoch,reset_event;
    float scale[2],lens[2];
    unsigned valid;
};
struct g6mn_state {
    struct g6mn_frame last[2],previous[2];
    struct g6hc_camera current,same_eye;
    uint64_t generation,epoch,reset_event,shader;
    float native_previous_lens[2];
    unsigned char anchor[144];
    unsigned prepared,claims;
    uint64_t export_generation;
    unsigned export_warm;
    uint64_t early_generation;
    unsigned early_warm;
    uint32_t initialized;
    uint64_t ticket;
    uint64_t captured[2],restored,rejected,record_failed;
    uint64_t restore_generation;
    float camera_xyw[12];
    unsigned camera_valid;
    float adjacent_xyw[12];
    unsigned adjacent_valid;
};
__attribute__((section(".g6_history"),visibility("hidden"))) struct g6mn_state g6n_motion_field_storage;
__attribute__((section(".g6_history"),visibility("hidden"))) struct g6pq_state g6n_motion_probe_storage;
#define C (&g6n_configuration)
#define S (&g6n_storage)
#define H (&g6n_history_storage)
#define F (&g6n_motion_field_storage)
static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const unsigned char* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,unsigned n){const unsigned char* x=a;const unsigned char* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static int pointer(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
static uint64_t tls(void){uint64_t t;__asm__ volatile("mov %%fs:0,%0":"=r"(t));return t;}
static uint64_t snapshot(unsigned stage,uint64_t generation){return S->gpu[generation&1]+G6N_MOTION_GPU_OFFSET+stage*G6N_SNAPSHOT_BYTES;}
static uint64_t restore_tag(uint64_t generation){return S->gpu[0]+G6N_HISTORY_GPU_OFFSET+0x21400+(generation&1)*64;}
static uint64_t complete_tag(unsigned bank,uint64_t generation){return S->gpu[0]+G6N_HISTORY_GPU_OFFSET+0x21500+bank*128+(generation&1)*64;}
uint64_t g6n_motion_export_tag(uint64_t generation){return g6n_motion_selected()&&generation==F->generation?complete_tag(1,generation):0;}
int g6n_motion_export_valid(uint64_t generation){return g6n_motion_history_valid()&&
    __atomic_load_n(&F->export_generation,__ATOMIC_ACQUIRE)==generation&&F->export_warm;}
/* Export the existing late raw snapshot, not the composed texture. This
   changes only the wire copy; every game consumer still receives N -> N-2. */
uint64_t g6n_motion_raw_export(uint32_t camera[256],uint64_t generation,float lens_pixels[2]){
    if(!g6n_motion_enabled()||!generation||generation!=F->generation||camera[G6A_EYE]!=F->current.eye)return 0;
    camera[G6A_MOTION_HISTORY]=G6A_MOTION_ADJACENT;camera[2]|=G6A_RASTER_MOTION;
    int valid=F->previous[0].valid&&F->previous[0].camera.generation+1==generation&&!H->context.failed;
    if(!valid)camera[2]&=~2u;
    for(unsigned j=0;j<2;j++)lens_pixels[j]=valid?(F->native_previous_lens[j]-F->previous[0].camera.projection[8+j])*((float)(j?-(int)F->current.height:(int)F->current.width)*.5f):0;
    return snapshot(1,generation);
}
void g6n_motion_publish(uint32_t camera[256],uint64_t generation){
    if(camera[2]&G6A_RASTER_MOTION){
        if(!g6n_motion_enabled()||!generation||generation!=F->generation||camera[G6A_EYE]!=F->current.eye||
           !F->previous[0].valid||F->previous[0].camera.generation+1!=generation||H->context.failed||
           __atomic_load_n(&F->early_generation,__ATOMIC_ACQUIRE)!=generation||
           __atomic_load_n(&F->restore_generation,__ATOMIC_ACQUIRE)!=generation||
           __atomic_load_n(&F->export_generation,__ATOMIC_ACQUIRE)!=generation)camera[2]&=~2u;
        return;
    }

    if(camera[G6A_MOTION_HISTORY]!=G6A_MOTION_SAME_EYE_COMPOSED)return;
    /* Normal SetFlip has joined primary/alpha/postfx CPU recorders. TAA may
       record before alpha, so only check the restore result at this boundary.
       GPU tags still guard execution; CPU completion cannot promote validity. */
    if(!generation||generation!=F->generation||camera[G6A_EYE]!=F->current.eye||
       __atomic_load_n(&F->early_generation,__ATOMIC_ACQUIRE)!=generation||
       __atomic_load_n(&F->restore_generation,__ATOMIC_ACQUIRE)!=generation||
       !g6n_motion_export_valid(generation))camera[2]&=~2u;
}
int g6n_motion_consumer_gate(uint64_t* tag,uint64_t* generation){
    *tag=complete_tag(0,F->generation);*generation=F->generation;
    return g6n_motion_history_valid()&&__atomic_load_n(&F->early_generation,__ATOMIC_ACQUIRE)==F->generation&&F->early_warm;
}
void g6n_motion_initialize(void){
    if(!C->history_split||!S->gpu[0]||!S->gpu[1]||F->initialized)return;
    uint64_t gpu=S->gpu[0]+G6N_HISTORY_GPU_OFFSET;
    copy((void*)(gpu+0x100000),g6mf_shader_bytes,sizeof(g6mf_shader_bytes));
    for(unsigned i=0;i<0x1000;++i)*(unsigned char*)(gpu+0x21000+i)=0;
    for(unsigned stage=0;stage<2;++stage)for(unsigned slot=0;slot<2;++slot)
        *(uint64_t*)(snapshot(stage,slot)+G6MF_TAG_OFFSET)=0;
    __asm__ volatile("sfence":::"memory");F->shader=gpu+0x100000;F->initialized=1;
}
void g6n_motion_graph(void){
    /* The final raw capture requires this graph's early capture and restore.
       Do not publish a missing producer as next graph's usable raw history. */
    if(!F->generation||F->early_generation!=F->generation||
       F->restore_generation!=F->generation||F->export_generation!=F->generation)
        F->last[1].valid=0;
    F->prepared=0;F->claims=0;F->generation=0;F->export_generation=0;F->export_warm=0;
    F->early_generation=0;F->early_warm=0;F->restore_generation=0;
    const struct g6hs_context* h=&H->context;
    if(!F->initialized||!h->active||h->identity.motion_mode){
        F->last[0].valid=F->last[1].valid=0;return;
    }
    F->generation=h->identity.generation;F->epoch=h->epoch;F->reset_event=h->reset_event;
    /* Only the preceding joined graph contributes CPU publication. Current
       primary and alpha workers may record in either order. */
    for(unsigned i=0;i<2;++i){
        F->previous[i]=F->last[i];F->last[i].valid=0;
        if(F->previous[i].epoch!=F->epoch||F->previous[i].reset_event!=F->reset_event||F->previous[i].camera.generation+1!=F->generation)
            F->previous[i].valid=0;
    }
}
void g6n_motion_prepared(const struct g6x_record* r){
    const struct g6hs_context* h=&H->context;
    if(!r||!F->generation||!h->active||!h->prepared||h->failed||
       h->identity.generation!=F->generation||r->render.address!=h->identity.primary+0x770)return;
    unsigned empty=0;
    if(!__atomic_compare_exchange_n(&F->prepared,&empty,2,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
        __atomic_store_n(&F->prepared,3,__ATOMIC_RELEASE);H->context.failed=1;return;
    }
    F->current=h->camera;F->same_eye=h->previous[h->identity.eye];
    if(F->current.width!=1920||F->current.height!=1080){__atomic_store_n(&F->prepared,3,__ATOMIC_RELEASE);H->context.failed=1;return;}
    /* One fixed matrix per prepared graph, shared by early/late GPU compose.
       The dispatch-time history/reset gates still decide whether it is usable. */
    F->camera_valid=g6hc_same_eye_xyw(F->camera_xyw,&F->current,&F->same_eye);
    F->adjacent_valid=F->previous[0].valid&&g6hc_adjacent_xyw(F->adjacent_xyw,&F->current,&F->previous[0].camera);
    /* Freeze before primary postprocessing changes its previous projection.
       The original geometry producer used this native previous lens. */
    copy(F->native_previous_lens,(const void*)(r->render.address+0x3c0+32),8);
    copy(F->anchor,r->render.matrices,64);copy(F->anchor+64,r->render.matrices+32,64);
    copy(F->anchor+128,r->render.lens_jitter,8);copy(F->anchor+136,r->render.lens_jitter+4,8);
    unsigned writing=2;
    if(!__atomic_compare_exchange_n(&F->prepared,&writing,1,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED))
        H->context.failed=1;
}
int g6n_motion_selected(void){return F->initialized&&F->generation&&F->generation==H->context.identity.generation&&
    H->context.active&&!H->context.identity.motion_mode&&!H->quarantined;}
int g6n_motion_enabled(void){return g6n_motion_selected()&&__atomic_load_n(&F->prepared,__ATOMIC_ACQUIRE)==1&&F->reset_event==H->context.reset_event;}
int g6n_motion_history_valid(void){return g6n_motion_enabled()&&F->previous[0].valid&&
    F->same_eye.generation&&F->same_eye.generation+2==F->generation&&
    H->context.previous[F->current.eye].generation==F->same_eye.generation&&!H->context.failed;}
static int descriptor(uint64_t view,uint32_t out[8],unsigned format,int uav){
    if(!pointer(view))return 0;uint64_t resource=*(const uint64_t*)(view+8);if(!pointer(resource))return 0;
    uint64_t desc=*(const uint64_t*)(uav?view+0x18:resource+0x78);if(!pointer(desc))return 0;
    copy(out,(const void*)desc,32);
    unsigned width=(((out[2]&4095)<<2)|((out[1]>>30)&3))+1,height=((out[2]>>14)&16383)+1;
    return out[0]&&width==1920&&height==1080&&((out[1]>>20)&511)==format&&(out[3]>>28)==9;
}
static int scale(float out[2]){
    if(*(const uint64_t*)0xa7e9cd0ull||*(const uint64_t*)0xa7e9cd8ull)return 0;
    uint64_t t=tls();unsigned index=*(const uint8_t*)(t-0x144)+*(const uint8_t*)(t-0x3f8);
    const uint32_t* p=(const void*)(0xc436140ull+index*0x120ull+0x4c);
    for(unsigned i=0;i<2;++i)if(!(p[i]&0x7fffffffu)||(p[i]&0x7f800000u)==0x7f800000u)return 0;
    copy(out,p,8);return 1;
}
static int matching_view(void){
    uint64_t at=*(const uint64_t*)(tls()-0x20);if(!pointer(at))return 0;
    const unsigned char* p=(const void*)at;
    return equal(F->anchor,p+0x40,64)&&equal(F->anchor+64,p+0xc0,64)&&
        equal(F->anchor+128,p+0x6f8,8)&&equal(F->anchor+136,p+0x708,8);
}
int G6MB_ABI g6n_motion_blur_context(unsigned site,const void* postfx,struct g6mb_identity* out){
    if(site>1||!out||!g6n_motion_selected()||!g6n_motion_enabled()||
       *(const uint64_t*)(tls()-0x20)!=H->context.identity.primary+0x770||!matching_view())return 0;
    int32_t slot=*(const int32_t*)0xeab6fecull;
    if(slot<0||(uint64_t)(uintptr_t)postfx!=0xd14e270ull+(uint64_t)slot*0x11e50ull)return 0;
    out->generation=F->generation;out->epoch=F->epoch;out->reset_event=F->reset_event;
    out->enabled=g6n_motion_history_valid();out->reserved=0;
    return 1;
}
static uint32_t ticket(void){
    uint64_t next=__atomic_add_fetch(&F->ticket,1,__ATOMIC_RELAXED);
    return next&&next<=0xffffffffu?(uint32_t)next:0;
}
int g6n_motion_stage(unsigned stage,void* ctx){
    if(stage>2||!g6n_motion_selected())return 0;
    if(!g6n_motion_enabled()||ctx!=*(void**)(tls()-0x28)||!matching_view())goto rejected;
    if(stage==0&&*(const uint64_t*)(tls()-0x20)!=H->context.identity.primary+0x770)goto rejected;
    unsigned bit=1u<<stage;
    if(__atomic_fetch_or(&F->claims,bit,__ATOMIC_ACQ_REL)&bit)goto rejected;
    struct g6mf_root root={0};
    uint64_t depth=*(const uint64_t*)0xc31a428ull,motion=*(const uint64_t*)0xdafabe0ull,uav=*(const uint64_t*)0xc3031a0ull;
    if(!descriptor(depth,root.depth,0x16,0)||!descriptor(motion,root.motion,0x1d,0)||
       !descriptor(uav,root.output,0x1d,1)||*(const uint64_t*)(motion+8)!=*(const uint64_t*)(uav+8))goto rejected;
    uint64_t depth_srv=*(const uint64_t*)(*(const uint64_t*)(depth+8)+0x28),motion_srv=*(const uint64_t*)(*(const uint64_t*)(motion+8)+0x28);
    if(!pointer(depth_srv)||!pointer(motion_srv))goto rejected;
    root.generation=F->generation;unsigned bank=stage==2;
    root.current=snapshot(bank,F->generation);
    if(stage==1){root.current=snapshot(0,F->generation);root.signal_tag=restore_tag(F->generation);}
    else {
        root.signal_tag=complete_tag(bank,F->generation);
        const struct g6mn_frame* p=&F->previous[bank];
        if(!scale(root.current_scale))goto rejected;
        root.previous=snapshot(bank,F->generation-1);root.previous_generation=F->generation-1;
        copy(root.previous_scale,p->scale,8);copy(root.previous_lens,p->lens,8);
        for(unsigned j=0;j<2;++j){
            root.current_lens[j]=(F->native_previous_lens[j]-p->camera.projection[8+j])*(j?-.5f:.5f);
            root.raster_delta[j]=(F->same_eye.jitter[j]-F->current.jitter[j])*(j?.5f:-.5f);
        }
        root.depth_absolute=.00001f;root.depth_relative=.01f;
        root.valid=p->valid&&g6n_motion_history_valid()&&
            F->same_eye.eye==F->current.eye&&g6hc_previous_zw(root.previous_zw,&F->current,&p->camera);
        copy(root.camera_xyw,F->camera_xyw,sizeof(root.camera_xyw));
        root.camera_valid=root.valid&&F->camera_valid;
        copy(root.adjacent_xyw,F->adjacent_xyw,sizeof(root.adjacent_xyw));
        root.adjacent_valid=root.valid&&F->adjacent_valid;
        if(stage==2){root.require_tag=restore_tag(F->generation);root.require_value=F->generation;}
    }
    uint32_t completion=ticket();if(!completion||!C->history_reserve)goto rejected;
    struct g6mr_arguments args={0};args.context=ctx;args.root=&root;args.shader=F->shader;
    args.handle=*(const uint16_t*)0xe7d1d12ull;args.operation=stage==1?G6MR_RESTORE:G6MR_COMPOSE;
    args.scratch=(struct g6mr_fence){S->gpu[0]+G6N_HISTORY_GPU_OFFSET+0x21000+stage*64,completion};
    args.complete=(struct g6mr_fence){S->gpu[0]+G6N_HISTORY_GPU_OFFSET+0x21200+stage*64,completion};
    const struct g6mu_native upload={{(void*)0x894f350ull,(void*)0xd308d0ull},(void*)0x8927130ull};
    if(!g6mt_begin(ctx,(const void*)depth_srv,(const void*)uav))goto rejected;
    int recorded=g6mr_record(&args,&upload,(g6sync_reserve_fn)C->history_reserve);
    /* Preserve native resource tracking for all later samplers. The alpha
       draw subsequently records its own read->RT transition in native code. */
    int transitioned=g6mt_end(ctx,(const void*)motion_srv);
    if(!recorded||!transitioned){__atomic_add_fetch(&F->record_failed,1,__ATOMIC_RELAXED);goto rejected;}
    if(stage==1){++F->restored;__atomic_store_n(&F->restore_generation,F->generation,__ATOMIC_RELEASE);return 1;}
    F->last[bank].camera=F->current;F->last[bank].epoch=F->epoch;F->last[bank].reset_event=F->reset_event;
    copy(F->last[bank].scale,root.current_scale,8);copy(F->last[bank].lens,root.current_lens,8);
    F->last[bank].valid=1;++F->captured[bank];
    if(bank){F->export_warm=root.valid;__atomic_store_n(&F->export_generation,F->generation,__ATOMIC_RELEASE);}
    else {F->early_warm=root.valid;__atomic_store_n(&F->early_generation,F->generation,__ATOMIC_RELEASE);}
    return 1;
rejected:
    H->context.failed=1;__atomic_add_fetch(&F->rejected,1,__ATOMIC_RELAXED);
    return -1;
}
void g6n_motion_probe_begin(void* ctx,struct g6pq_scope* scope){
#ifdef G6_ENABLE_BVH_OBSERVER
    if(__atomic_load_n(&g6n_bvh_observer.phase,__ATOMIC_RELAXED)==G6BVH_ARMED)
        g6bvh_observe(ctx,H->context.identity.generation,*(const uint64_t*)(tls()-0x20));
#endif
    if(!g6n_motion_selected()||!ctx||!scope)return;
    uint64_t original=*(const uint64_t*)((const unsigned char*)ctx+0x10);
    struct g6pq_state* p=&g6n_motion_probe_storage;
    if(!g6pq_prepare(p,S->gpu[0]+G6N_HISTORY_GPU_OFFSET+0x110000,original)){
        H->context.failed=1;return;
    }
    int recorded=g6n_motion_stage(0,ctx);
    struct g6pq_arguments args={0};
    args.cold_program=g6pq_program(p,original,1);
    if(recorded>0&&!H->context.failed&&H->gi_cb_generation==F->generation){
        args.normal_program=g6n_lux_program(original,g6pq_program(p,original,0));args.source_cb=H->gi_cb;
        args.tag=complete_tag(0,F->generation);args.expected_generation=F->generation;
    }
    args.handle=*(const uint16_t*)0xb7f0480ull;
    args.native=(struct g6mu_native){{(void*)0x894f350ull,(void*)0xd308d0ull},(void*)0x8927130ull};
    if(!g6pq_begin(scope,ctx,&args))H->context.failed=1;
}
