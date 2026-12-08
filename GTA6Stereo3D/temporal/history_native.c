#include "native.h"
#include "history_native.h"
#include "history_cb_binding.h"
#include "history_gpu_sync.h"
#include "native_motion_camera.h"
#include "gi_history_camera.h"
#include "motion_native.h"
#include "history_lux_native.h"
#include "history_shadow_native.h"
extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6n_state g6n_storage;
__attribute__((section(".g6_history"),visibility("hidden"))) struct g6hn_state g6n_history_storage;
__attribute__((section(".g6_history"),visibility("hidden"))) struct g6mc_state g6n_motion_camera_storage;
#define C (&g6n_configuration)
#define S (&g6n_storage)
#define H (&g6n_history_storage)
#define M (&g6n_motion_camera_storage)
_Static_assert(sizeof(struct g6hn_state)<G6N_MODULE_BYTES-G6N_HISTORY_OFFSET,"history storage capacity");
static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const unsigned char* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,unsigned n){const unsigned char* x=a;const unsigned char* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static uint64_t tls(void){uint64_t p;__asm__ volatile("mov %%fs:0,%0":"=r"(p));return p;}
static int native_cut(void){return *(const uint8_t*)0xb7efe08ull||(*(const uint32_t*)0xdc26a14ull&12u);}
static void* allocate(void* user,size_t n){(void)user;return C->host_malloc?((void*(*)(size_t))C->host_malloc)(n):0;}
static void deallocate(void* user,void* p){(void)user;if(C->host_free)((void(*)(void*))C->host_free)(p);}
static int resize_joined(unsigned kind){
    uint64_t rsp=H->hooks.scope_rsp,rbp=H->hooks.scope_rbp;
    if((kind!=G6R_SR_ALLOC&&kind!=G6R_GI_ALLOC)||!rsp||rbp<rsp||rbp-rsp>0x10000)return 0;
    if(*(const uint64_t*)rsp!=(kind==G6R_SR_ALLOC?0x67296a5ull:0x6701dc5ull)||*(const uint64_t*)(rbp+8)!=0x892fd9eull)return 0;
    uint64_t dispatcher=*(const uint64_t*)rbp;
    if(dispatcher<=rbp||dispatcher-rbp>0x10000||*(const uint64_t*)(dispatcher+8)!=0x8fd296bull)return 0;
    uint64_t render=*(const uint64_t*)dispatcher;
    if(render<=dispatcher||render-dispatcher>0x10000||!*(const uint8_t*)(render-0x40))return 0;
    return !*(const uint32_t*)0xeab665cull&&(*(const uint32_t*)(tls()-0xf0)&2)&&*(const uint8_t*)0xe7bdd41ull;
}
static unsigned lifecycle(void* user,unsigned kind){
    (void)user;
    /* No GPU idle inferred here. Native resource releases are retired by the
       adapter; existing queued commands keep their original objects alive. */
    if(H->context.active){
        if(!resize_joined(kind)){
            /* Unknown native rebuild may reuse object addresses. Never touch
               these banks again; native owns the visible graph until exit. */
            H->quarantined=1;H->hooks.unsafe=1;H->hooks.enable_create=0;return 0;
        }
        H->context.failed=1;g6hs_finish(&H->context);
    }
    return G6G_ALLOCATOR_THREAD;
}
static int original_defined(void* user){(void)user;return 0;}
static void ready(void* user,unsigned kind,struct g6sr_context* sr,struct g6g_state* gi){
    (void)user;(void)kind;(void)sr;(void)gi;
    ++H->allocations_ready;++H->context.epoch;
    H->context.previous[0].generation=H->context.previous[1].generation=0;
}
static void initialize(void){
    if(H->initialized||!C->history_split||!C->host_malloc||!C->host_free)return;
    if(__atomic_exchange_n(&H->lock,1,__ATOMIC_ACQUIRE))return;
    if(!H->initialized){
        struct g6sr_ops ops;struct g6sr_bindings bindings;
        g6sr_native_ops(&ops);g6sr_native_bindings(&bindings);ops.allocate=allocate;ops.deallocate=deallocate;
        g6sr_initialize(&H->sr,&ops,&bindings);
        g6g_ps5_map(&H->gi_map);g6g_ps5_api(&H->gi_api);H->gi_api.stage_alloc=allocate;H->gi_api.stage_free=deallocate;H->gi_api.max_stage_bytes=64*1024*1024;
        H->hooks.sr=&H->sr;H->hooks.gi=&H->gi;H->hooks.gi_map=&H->gi_map;H->hooks.gi_api=&H->gi_api;
        H->hooks.lifecycle_guards=lifecycle;H->hooks.sr_original_defined=original_defined;H->hooks.on_ready=ready;
        H->hooks.node_alloc=allocate;H->hooks.node_free=deallocate;H->hooks.enable_create=1;
        H->context.sr=&H->sr;H->context.gi=&H->gi;H->context.seed_hook=1;H->context.paired=1;
        g6r_configure(&H->hooks);H->magic=0x31545349483647ull;__atomic_store_n(&H->initialized,1,__ATOMIC_RELEASE);
    }
    __atomic_store_n(&H->lock,0,__ATOMIC_RELEASE);
}
void g6n_resource_event(unsigned kind,const struct g6r_registers* regs){
    if(!C->history_split||H->quarantined)return;initialize();g6r_event(kind,regs);
}
static void freeze_snapshot(void){
    /* This boundary has joined all previous graph CPU recorders. Unconsumed
       pins can expire here; queued readers remain protected by reader fences. */
    H->previous_snapshot.valid=0;
    for(unsigned i=0;i<2;++i)__atomic_store_n(&H->pinned[i],0,__ATOMIC_RELEASE);
    if(g6n_motion_selected()){H->snapshot.valid=0;return;}
    const struct g6hn_snapshot* p=&H->snapshot;const struct g6hs_identity* id=&H->context.identity;
    if(!H->context.active||!p->valid||p->generation+1!=id->generation||p->slot>=2||
       !p->producer_ticket||H->producer[p->slot]!=p->producer_ticket||
       __atomic_load_n(&H->blocked[p->slot],__ATOMIC_ACQUIRE)||
       p->camera.owner!=id->owner||p->camera.history!=id->history||p->camera.settings!=id->settings)return;
    H->previous_snapshot=*p;
    __atomic_store_n(&H->pinned[p->slot],1,__ATOMIC_RELEASE);
}
void g6n_hist_context(const struct g6x_record* r){
    int lux_ready=1;
    if(r&&r->kind==G6X_GRAPH){g6n_shadow_graph_begin();lux_ready=g6n_lux_graph_begin();}
    if(!C->history_split||H->quarantined||!H->initialized||!r)return;
    if(r->kind==G6X_GRAPH){
        /* Original native warm-up has explicitly reached history-valid. */
        if(H->sr.attached&&!H->sr.original_defined&&!H->sr.in_frame&&*H->sr.game.valid&&(*H->sr.game.previous_guard&1))g6sr_mark_original_defined(&H->sr);
        H->context.gi_inputs=H->motion.ready&&lux_ready;
        g6hs_graph(&H->context,r,S->runtime.input.mode!=0);
        g6n_lux_graph_select();
        g6n_motion_graph();
        g6n_shadow_graph_select(r);
        /* Revoke publication before this graph's prepare. Native camera-cut
           reset is consumed later at render entry, before common-CB upload. */
        __atomic_store_n(&M->applied_generation,0,__ATOMIC_RELEASE);
        freeze_snapshot();
    }else if(r->kind==G6X_PREPARE_OUT){
        if(g6hs_prepared(&H->context,r,(void*)r->render.address))g6n_motion_prepared(r);
    }
}
void g6n_hist_motion_metadata(uint32_t camera[256],uint64_t generation){
    camera[G6A_MOTION_HISTORY]=G6A_MOTION_ADJACENT;
    if(g6n_motion_selected()){
        if(generation!=H->context.identity.generation){camera[G6A_MOTION]=0;camera[2]&=~2u;return;}
        camera[G6A_MOTION_HISTORY]=G6A_MOTION_SAME_EYE_COMPOSED;
        /* Missing late production is a cold reconstruction, not a reason to
           display the jittered input. The GPU export gate supplies zero MV. */
        if(!g6n_motion_export_valid(generation))camera[2]&=~2u;
        return;
    }
}
void g6n_hist_event(unsigned kind){
    if(!C->history_split||H->quarantined||!H->context.active)return;
    uint64_t viewport=*(const uint64_t*)(tls()-0x20);
    if(kind==G6H_RENDER){
        int reset=native_cut();
        if(g6hs_advance(&H->context,reset)){
            if(g6n_motion_enabled())g6mc_graph_postfx(M,&H->context);else g6mc_graph(M,&H->context);
            if(g6mc_prepared(M,&H->context,(void*)(H->context.identity.primary+0x770))<0)H->context.failed=1;
        }
    }else if(kind==G6H_REFLECTION&&viewport==H->context.identity.primary+0x770)g6hs_sr(&H->context,(void*)viewport);
}
void g6n_hist_seed(void* rows){
    if(C->history_split&&!H->quarantined&&*(const uint64_t*)(tls()-0x20)==H->context.identity.primary+0x770&&g6hs_gi_seed(&H->context,rows))++H->seed_calls;
}
void g6n_hist_sr_submitted(void* ctx,uint64_t offset,uint64_t role){
    /* Spatial pass; the dedicated temporal consumer records completion. */
    (void)ctx;(void)offset;(void)role;
}
static uint64_t fence_address(unsigned slot,int reader){return S->gpu[0]+G6N_HISTORY_GPU_OFFSET+0x20000+slot*256+(unsigned)reader*64;}
static uint32_t ticket(void){
    uint32_t value=__atomic_load_n(&H->sync_ticket,__ATOMIC_RELAXED);
    while(value!=0xffffffffu){
        uint32_t next=value+1;
        if(__atomic_compare_exchange_n(&H->sync_ticket,&value,next,0,__ATOMIC_RELAXED,__ATOMIC_RELAXED))return next;
    }
    return 0;
}
unsigned g6n_hist_available_mask(void){
    if(!H->initialized)return 3;
    unsigned mask=0;
    for(unsigned i=0;i<2;++i)if(!__atomic_load_n(&H->pinned[i],__ATOMIC_ACQUIRE)&&
       !__atomic_load_n(&H->blocked[i],__ATOMIC_ACQUIRE))mask|=1u<<i;
    return mask;
}
int g6n_hist_before_taa(unsigned slot){
    if(slot>1)return 0;
    if(!H->initialized)return 1;
    if(__atomic_load_n(&H->pinned[slot],__ATOMIC_ACQUIRE)||
       __atomic_load_n(&H->blocked[slot],__ATOMIC_ACQUIRE)||!C->history_reserve)return 0;
    void* ctx=*(void**)(tls()-0x28);
    for(unsigned reader=0;reader<G6HN_READERS;++reader)
        if(H->reader[slot][reader]&&!g6sync_wait(ctx,fence_address(slot,reader+1),H->reader[slot][reader],(g6sync_reserve_fn)C->history_reserve)){
            __atomic_add_fetch(&H->sync_failed,1,__ATOMIC_RELAXED);__atomic_store_n(&H->blocked[slot],1,__ATOMIC_RELEASE);return 0;
        }
    /* Revoke before recording any writer, including a TAA whose identity
       later fails publication. Never leave old metadata pointing at new data. */
    if(H->snapshot.slot==slot)H->snapshot.valid=0;
    H->producer[slot]=0;
    return 1;
}
static int motion_scale(const unsigned char* context,float out[2]);
void g6n_hist_taa(uint64_t generation,unsigned slot,const uint32_t camera[256]){
    if(!C->history_split||H->quarantined||slot>1||!H->context.active||!H->context.prepared||generation!=H->context.identity.generation)return;
    struct g6hn_snapshot* p=&H->snapshot;p->valid=0;
    if(!g6n_lux_snapshot(*(void**)(tls()-0x28),generation)){H->context.failed=1;return;}
    if(g6n_motion_selected()){g6hs_submitted(&H->context,0,0,1);return;}
    uint32_t completion=ticket();
    if(!completion||!g6sync_barrier(*(void**)(tls()-0x28),fence_address(slot,0),completion,(g6sync_reserve_fn)C->history_reserve)){
        __atomic_add_fetch(&H->sync_failed,1,__ATOMIC_RELAXED);H->context.failed=1;return;
    }
    H->producer[slot]=completion;p->producer_ticket=completion;
    p->camera=H->context.camera;p->generation=generation;p->slot=slot;p->address=S->gpu[slot]+G6N_BYTES;
    /* Postfx initializes this worker's scale before TAA. GI can record on
       another viewport/thread, so its shared diagnostic value is not ours. */
    float scale[2]={0};int scale_valid=motion_scale(0,scale);
    copy(p->motion_scale,scale,8);
    const float* current=(const float*)(camera+40);const float* previous=(const float*)(camera+88);
    for(unsigned j=0;j<2;++j)p->lens[j]=(current[j]-previous[j])*(j?-.5f:.5f);
    p->valid=scale_valid&&(camera[2]&2u)!=0;g6hs_submitted(&H->context,0,0,1);++H->taa_snapshots;
}
/* 6949330..69498c4 selects this exact producer slot from rendering TLS.
   Read the CPU source even after the native uploader replaced ctx's raw CB. */
static int motion_scale(const unsigned char* context,float out[2]){
    (void)context;
    if(*(const uint64_t*)0xa7e9cd0ull||*(const uint64_t*)0xa7e9cd8ull)return 0;
    uint64_t thread=tls();
    unsigned slot=*(const uint8_t*)(thread-0x144)+*(const uint8_t*)(thread-0x3f8);
    const uint32_t* bits=(const void*)(0xc436140ull+(uint64_t)slot*0x120+0x4c);
    for(unsigned i=0;i<2;++i)if(!(bits[i]&0x7fffffffu)||(bits[i]&0x7f800000u)==0x7f800000u)return 0;
    copy(out,bits,8);return 1;
}
int g6n_hist_motion_begin(void* ctx,unsigned consumer,struct g6hm_parameters* parameters,struct g6hn_read_scope* scope){
    if(!parameters||!scope||consumer>=G6HN_READERS)return -1;
    *parameters=(struct g6hm_parameters){0};*scope=(struct g6hn_read_scope){0};
    struct g6hs_context* h=&H->context;
    const struct g6hn_snapshot previous_value=H->previous_snapshot;
    const struct g6hn_snapshot* previous=&previous_value;
    parameters->snapshot=previous->address;copy(parameters->previous_scale,previous->motion_scale,8);
    parameters->depth_absolute=.00001f;parameters->depth_relative=.01f;
    parameters->width=parameters->pitch=1920;parameters->height=1080;
    for(unsigned j=0;j<2;++j)parameters->current_lens[j]=(h->camera.projection[8+j]-previous->camera.projection[8+j])*(j?-.5f:.5f);
    copy(parameters->previous_lens,previous->lens,8);
    float scale[2];
    parameters->valid=motion_scale(ctx,scale)&&previous->valid&&previous->generation+1==h->identity.generation&&
        previous->slot<2&&!__atomic_load_n(&H->blocked[previous->slot],__ATOMIC_ACQUIRE)&&previous->producer_ticket&&
        h->previous[h->identity.eye].generation+2==h->identity.generation&&
        g6hc_previous_zw(parameters->previous_zw,&h->camera,&previous->camera);
    if(!parameters->valid)return 0;
    uint32_t claim=2u<<consumer,value=__atomic_load_n(&H->pinned[previous->slot],__ATOMIC_ACQUIRE);
    do{
        if(!(value&1u)||(value&claim)){parameters->valid=0;return 0;}
    }while(!__atomic_compare_exchange_n(&H->pinned[previous->slot],&value,value|claim,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED));
    if(!g6sync_wait(ctx,fence_address(previous->slot,0),previous->producer_ticket,(g6sync_reserve_fn)C->history_reserve))return -1;
    scope->slot=previous->slot;scope->consumer=consumer;scope->active=1;return 1;
}
void g6n_hist_motion_end(void* ctx,struct g6hn_read_scope* scope){
    if(!scope||!scope->active||scope->slot>=2||scope->consumer>=G6HN_READERS)return;
    unsigned slot=scope->slot;uint32_t completion=ticket();
    if(!completion||!g6sync_barrier(ctx,fence_address(slot,scope->consumer+1),completion,(g6sync_reserve_fn)C->history_reserve)){
        __atomic_store_n(&H->blocked[slot],1,__ATOMIC_RELEASE);__atomic_add_fetch(&H->sync_failed,1,__ATOMIC_RELAXED);H->context.failed=1;
    }else H->reader[slot][scope->consumer]=completion;
    /* Different batches may execute in a different order than their CPU
       callbacks. Keep the pin and wait both reader fences next graph. */
    scope->active=0;
}
void g6n_hist_capture_cb(void* payload){
    if(!C->history_split||H->quarantined||!H->context.active||!H->context.prepared||!payload||
       *(const uint64_t*)(tls()-0x20)!=H->context.identity.primary+0x770)return;
    struct g6hs_context* h=&H->context;
    if(g6n_motion_enabled()&&g6mc_query(M,h->identity.generation,0)>0){
        /* RCX is native stack rbp-2D0, immediately before 66A900 copies it
           into the command upload. Never modify a queued GPU constant buffer.
           GI28 consumes these fields before the late temporal dispatch. */
        if(!g6gc_build(H->gi_cb,payload,&h->camera,&h->previous[h->identity.eye])){
            h->failed=1;copy(H->gi_cb,payload,sizeof(H->gi_cb));
            *(uint32_t*)(H->gi_cb+0x20)=0;
        }
        copy((unsigned char*)payload+0x10c,H->gi_cb+0x10c,4);
        copy((unsigned char*)payload+0x180,H->gi_cb+0x180,12);
        copy((unsigned char*)payload+0x20,H->gi_cb+0x20,4);
    }else copy(H->gi_cb,payload,sizeof(H->gi_cb));
    if(g6n_motion_selected()&&!g6n_motion_history_valid()){
        *(uint32_t*)(H->gi_cb+0x20)=0;*(uint32_t*)((unsigned char*)payload+0x20)=0;
    }
    H->gi_cb_generation=h->identity.generation;
}
static uint64_t gi_without_history(unsigned char* ctx,uint32_t x,uint32_t y,uint32_t z){
    uint64_t(*original)(void*,uint32_t,uint32_t,uint32_t)=(void*)0xd20b80ull;
    /* Native GI has already uploaded valid at this point. Invalidate this
       dispatch's private upload, never overwrite a queued GPU allocation. */
    uint16_t handle=*(const uint16_t*)0xb7f0480ull;unsigned index=handle>>2;
    if(!handle||index>=G6CB_SLOT_COUNT||H->gi_cb_generation!=H->context.identity.generation)return 0;
    unsigned char payload[544];copy(payload,H->gi_cb,sizeof(payload));
    *(uint32_t*)(payload+0x20)=0;
    struct g6cb_scope scope={0};struct g6cb_native binding={(void*)0x894f350ull,(void*)0xd308d0ull};
    if(!g6cb_begin_bytes(&scope,ctx,handle,payload,sizeof(payload),&binding))return 0;
    uint64_t result=original(ctx,x,y,z);g6cb_end(&scope);return result;
}
uint64_t g6n_hist_execute(void* pointer_ctx,uint32_t x,uint32_t y,uint32_t z){
    uint64_t(*original)(void*,uint32_t,uint32_t,uint32_t)=(void*)0xd20b80ull;
    unsigned char* ctx=pointer_ctx;
    if(!C->history_split||H->quarantined||!H->initialized||!S->ready||!S->gpu[0])return original(ctx,x,y,z);
    if(!H->motion.ready&&!H->motion.rejected)g6hm_prepare(&H->motion,S->gpu[0]+G6N_HISTORY_GPU_OFFSET);
    if(!g6n_motion_enabled())H->scale_valid=motion_scale(ctx,H->scale);++H->gi_dispatches;
    struct g6hs_context* h=&H->context;
    if(!h->active||!h->prepared||!H->gi.busy||*(const uint64_t*)(tls()-0x20)!=h->identity.primary+0x770)return original(ctx,x,y,z);
    if(h->failed)goto rejected;
    uint64_t program=*(uint64_t*)(ctx+0x10),owned=g6hm_program(&H->motion,program);
    if(owned)owned=g6n_lux_program(program,owned);
    uint32_t index=*(const uint32_t*)(ctx+0x12110);
    unsigned char payload[608];struct g6cb_scope scope={0};
    struct g6cb_native binding={(void*)0x894f350ull,(void*)0xd308d0ull};
    const unsigned char* common=(const void*)(0xe7d0920ull+(uint64_t)index*480);
    if(!owned||h->identity.motion_mode>1||index>=8||!equal(common,h->camera.view,64)||!equal(common+64,h->camera.projection,64)||!g6hs_camera_cb(h,payload,common))goto rejected;
    uint16_t handle=*(const uint16_t*)0xe7d1d12ull;
    if(g6n_motion_enabled()){
        /* Direct composed MV; the clone only gates native history validity
           on this GPU generation. It does not compose or correct lens again. */
        uint64_t tag,generation;int valid=g6n_motion_consumer_gate(&tag,&generation);
        struct g6hm_parameters parameters;
        g6hm_direct_parameters(&parameters,tag,generation,valid);
        copy(payload+480,&parameters,sizeof(parameters));
        if(!g6cb_begin_bytes(&scope,ctx,handle,payload,sizeof(payload),&binding))goto rejected;
        *(uint64_t*)(ctx+0x10)=owned;*(uint64_t*)(ctx+0x20)|=0x20000;
        uint64_t result=original(ctx,x,y,z);
        *(uint64_t*)(ctx+0x10)=program;*(uint64_t*)(ctx+0x20)|=0x20000;g6cb_end(&scope);
        g6hs_submitted(h,0,1,0);++H->gi_private;return result;
    }
    struct g6hm_parameters parameters;struct g6hn_read_scope reader;
    if(g6n_hist_motion_begin(ctx,G6HN_GI_READER,&parameters,&reader)<0)goto rejected;
    if(parameters.valid)++H->gi_warm;else ++H->gi_cold;
    copy(payload+480,&parameters,128);
    if(!g6cb_begin_bytes(&scope,ctx,handle,payload,sizeof(payload),&binding)){
        g6n_hist_motion_end(ctx,&reader);goto rejected;
    }
    *(uint64_t*)(ctx+0x10)=owned;*(uint64_t*)(ctx+0x20)|=0x20000;
    uint64_t result=original(ctx,x,y,z);
    *(uint64_t*)(ctx+0x10)=program;*(uint64_t*)(ctx+0x20)|=0x20000;
    g6cb_end(&scope);
    g6n_hist_motion_end(ctx,&reader);
    g6hs_submitted(h,0,1,0);++H->gi_private;return result;
rejected:
    ++H->gi_rejected;h->failed=1;
    ++h->reset_event;g6g_reset(&H->gi,h->reset_event,G6G_RESET_FORCED);
    return gi_without_history(ctx,x,y,z);
}
