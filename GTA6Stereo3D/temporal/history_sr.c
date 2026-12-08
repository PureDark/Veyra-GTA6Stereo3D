#include "native.h"
#include "history_native.h"
#include "motion_native.h"
#include "history_cb_binding.h"
#include "history_sr_motion.h"
#include "gi_history_camera.h"
#include "history_lux_native.h"

extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6n_state g6n_storage;
extern __attribute__((visibility("hidden"))) struct g6hn_state g6n_history_storage;
#define C (&g6n_configuration)
#define S (&g6n_storage)
#define H (&g6n_history_storage)

/* Kept outside g6n_state: registering capture buffers must not clear an
   in-flight private shader, or the CPU source of the current native upload. */
struct g6nsr_state {
    struct g6sm_state motion;
    uint64_t cb_generation;
    unsigned char cb[832];
    uint64_t dispatches,private_dispatches,cold_dispatches,rejected;
};
__attribute__((section(".g6_history"),visibility("hidden"))) struct g6nsr_state g6n_sr_storage;
#define R (&g6n_sr_storage)
uint64_t g6n_hist_sr_lux_source(uint64_t original,unsigned* bytes){
    if(!bytes||!S->gpu[0]||!g6sm_prepare(&R->motion,S->gpu[0]+G6N_HISTORY_GPU_OFFSET+0x40000))return 0;
    uint64_t source=g6sm_program(&R->motion,original);*bytes=g6sm_code_bytes(&R->motion,source);return source;
}

static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const unsigned char* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,unsigned n){const unsigned char* x=a;const unsigned char* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
#ifndef G6NSR_TLS
static uint64_t tls(void){uint64_t p;__asm__ volatile("mov %%fs:0,%0":"=r"(p));return p;}
#define G6NSR_TLS() tls()
#endif
#ifndef G6NSR_NATIVE
#define G6NSR_NATIVE(address) ((void*)(uintptr_t)(address))
#endif

/* 672D26E: RCX is the completed 832-byte CPU source, before 66A900 queues
   its upload. Only primary constants may replace this generation's shadow.
   Native advance overwrites B7F3EA0 with the adjacent-frame displacement;
   672D133 and 672CCCE publish it at +1E0/+304 despite our same-eye history. */
void g6n_hist_sr_capture(void* payload){
    if(!C->history_split||H->quarantined||!H->context.active||!H->context.prepared||!payload||
       *(const uint64_t*)(G6NSR_TLS()-0x20)!=H->context.identity.primary+0x770)return;
    struct g6hs_context* h=&H->context;float displacement[4]={0};
    int result=g6gc_displacement(displacement,&h->camera,&h->previous[h->identity.eye]);
    if(!result)h->failed=1;
    copy((unsigned char*)payload+0x1e0,displacement,12);
    copy((unsigned char*)payload+0x304,displacement+3,4);
    if(result!=1||h->failed){uint32_t invalid=0;copy((unsigned char*)payload+0x274,&invalid,4);}
    copy(R->cb,payload,sizeof(R->cb));R->cb_generation=h->identity.generation;
}

static uint64_t without_history(unsigned char* ctx,void* indirect,uint32_t offset){
    uint64_t(*original)(void*,void*,uint32_t)=G6NSR_NATIVE(0xd23cb0ull);
    /* The global valid byte is already in a queued CB. Invalidate this one
       dispatch's private upload, retaining the native allocation ownership. */
    uint16_t handle=*(const uint16_t*)0xb7f46a8ull;
    if(!handle||(handle>>2)>=G6CB_SLOT_COUNT||R->cb_generation!=H->context.identity.generation)return 0;
    unsigned char payload[832];copy(payload,R->cb,sizeof(payload));
    *(uint32_t*)(payload+0x274)=0;
    struct g6cb_scope scope={0};struct g6cb_native binding={G6NSR_NATIVE(0x894f350ull),G6NSR_NATIVE(0xd308d0ull)};
    if(!g6cb_begin_bytes(&scope,ctx,handle,payload,sizeof(payload),&binding))return 0;
    uint64_t result=original(ctx,indirect,offset);g6cb_end(&scope);++R->cold_dispatches;
    return result;
}

/* D22B5B: the original indirect dispatch has these three SysV arguments.
   Reread TLS[-11F4]; the installer's absolute entry jump clobbers native EAX.
   This is the temporal call, not the later 6733E9A spatial-filter call. */
uint64_t g6n_hist_sr_execute(void* pointer_ctx,void* indirect,uint32_t offset){
    uint64_t(*original)(void*,void*,uint32_t)=G6NSR_NATIVE(0xd23cb0ull);
    unsigned char* ctx=pointer_ctx;struct g6hs_context* h=&H->context;
    if(!C->history_split||H->quarantined||!H->initialized||!S->ready||!S->gpu[0]||offset||
       *(const uint32_t*)(G6NSR_TLS()-0x11f4)||
       !h->active||!h->prepared||!H->sr.in_frame||*(const uint64_t*)(G6NSR_TLS()-0x20)!=h->identity.primary+0x770)
        return original(ctx,indirect,offset);
    ++R->dispatches;
    if(h->failed)goto rejected;
    if(!R->motion.ready&&!R->motion.rejected)g6sm_prepare(&R->motion,S->gpu[0]+G6N_HISTORY_GPU_OFFSET+0x40000);
    uint64_t program=*(uint64_t*)(ctx+0x10),owned=g6sm_program(&R->motion,program);
    if(owned)owned=g6n_lux_program(program,owned);
    uint32_t index=*(const uint32_t*)(ctx+0x12110);
    unsigned char payload[608];struct g6cb_scope binding_scope={0};
    struct g6cb_native binding={G6NSR_NATIVE(0x894f350ull),G6NSR_NATIVE(0xd308d0ull)};
    const unsigned char* common=(const void*)(0xe7d0920ull+(uint64_t)index*480);
    if(!owned||h->identity.motion_mode>1||index>=8||!equal(common,h->camera.view,64)||!equal(common+64,h->camera.projection,64)||
       !g6hs_camera_cb(h,payload,common))goto rejected;
    uint16_t handle=*(const uint16_t*)0xe7d1d12ull;
    if(g6n_motion_enabled()){
        uint64_t tag,generation;int valid=g6n_motion_consumer_gate(&tag,&generation);
        struct g6hm_parameters parameters;
        g6hm_direct_parameters(&parameters,tag,generation,valid);
        copy(payload+480,&parameters,sizeof(parameters));
        if(!g6cb_begin_bytes(&binding_scope,ctx,handle,payload,sizeof(payload),&binding))goto rejected;
        *(uint64_t*)(ctx+0x10)=owned;*(uint64_t*)(ctx+0x20)|=0x20000;
        uint64_t result=original(ctx,indirect,offset);
        *(uint64_t*)(ctx+0x10)=program;*(uint64_t*)(ctx+0x20)|=0x20000;g6cb_end(&binding_scope);
        g6hs_submitted(h,1,0,0);++H->sr_submits;++R->private_dispatches;return result;
    }
    struct g6hm_parameters parameters={0};struct g6hn_read_scope reader={0};
    if(g6n_hist_motion_begin(ctx,G6HN_SR_READER,&parameters,&reader)<0)goto rejected;
    copy(payload+480,&parameters,sizeof(parameters));
    if(!g6cb_begin_bytes(&binding_scope,ctx,handle,payload,sizeof(payload),&binding)){
        g6n_hist_motion_end(ctx,&reader);goto rejected;
    }
    *(uint64_t*)(ctx+0x10)=owned;*(uint64_t*)(ctx+0x20)|=0x20000;
    uint64_t result=original(ctx,indirect,offset);
    *(uint64_t*)(ctx+0x10)=program;*(uint64_t*)(ctx+0x20)|=0x20000;
    g6cb_end(&binding_scope);g6n_hist_motion_end(ctx,&reader);
    g6hs_submitted(h,1,0,0);++H->sr_submits;++R->private_dispatches;
    return result;
rejected:
    ++R->rejected;h->failed=1;g6sr_reset(&H->sr,h->epoch);
    return without_history(ctx,indirect,offset);
}
