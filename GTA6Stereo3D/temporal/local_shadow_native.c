#include "native.h"
#include "history_native.h"
#include "local_shadow_native.h"
#include "local_shadow_bank.h"
#include "local_shadow_resources.h"
#include "shadow_constants.h"
#include "motion_native.h"
extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6hn_state g6n_history_storage;
extern __attribute__((visibility("hidden"))) void g6n_local_producer_original(void);
extern __attribute__((visibility("hidden"))) void g6n_local_trace_original(void);
#define C (&g6n_configuration)
#define H (&g6n_history_storage)
struct local_retired { struct local_retired* next; struct g6ls_bank bank; };
struct g6ln_state {
    uint64_t magic;
    struct g6ls_bank bank;
    struct g6ls_layout layout;
    struct local_retired* retired;
    uint64_t resource_epoch,reset[2],created,selected,completed,rejected,retired_count;
    uint64_t producers,traces,uploads,cold,warm,scope_context,scope_tls,native_restores,single_slot;
    uint32_t pending,seen_producer,seen_trace,seen_upload,bad,scope,quarantined,native_slot;
    int32_t result;
};
__attribute__((section(".g6_history"),visibility("hidden"))) struct g6ln_state g6n_local_shadow_storage;
#define L (&g6n_local_shadow_storage)
static void copy(void* d,const void* p,size_t n){uint8_t* a=d;const uint8_t* b=p;while(n--)*a++=*b++;}
static void zero(void* p,size_t n){uint8_t* a=p;while(n--)*a++=0;}
static uint64_t tls(void){
#ifdef G6_LOCAL_SHADOW_ADAPTER_TEST
    extern uint64_t local_shadow_test_tls;return local_shadow_test_tls;
#else
    uint64_t p;__asm__ volatile("mov %%fs:0,%0":"=r"(p));return p;
#endif
}
static void* allocate(void* unused,size_t n){(void)unused;return C->host_malloc?((void*(*)(size_t))C->host_malloc)(n):0;}
static void release(void* unused,void* p){(void)unused;if(p&&C->host_free)((void(*)(void*))C->host_free)(p);}
static void image(struct g6ls_image* a,int write){
    for(unsigned i=0;i<G6LS_HANDLES;++i){uint64_t* p=(void*)g6ls_alias_address(i);if(write)*p=a->handle[i];else a->handle[i]=*p;}
    if(write){
        copy((void*)0xb7efaf0ull,a->cpu.ids,sizeof(a->cpu.ids));
        *(uint32_t*)0xbdaae58ull=a->cpu.shadow_index;*(uint32_t*)0xb7efb10ull=a->cpu.id_index;*(uint32_t*)0xb7efb14ull=a->cpu.light_count;
    }else{
        copy(a->cpu.ids,(const void*)0xb7efaf0ull,sizeof(a->cpu.ids));
        a->cpu.shadow_index=*(const uint32_t*)0xbdaae58ull;a->cpu.id_index=*(const uint32_t*)0xb7efb10ull;a->cpu.light_count=*(const uint32_t*)0xb7efb14ull;
    }
}
static int selected(void){
    const struct g6hs_context* h=&H->context;
    return L->bank.active&&!L->quarantined&&!H->quarantined&&h->active&&!h->failed&&
        L->bank.frame==h->identity.generation&&L->bank.active==h->identity.eye+1&&
        H->gi.ready&&H->gi.busy&&H->gi.active==h->identity.eye&&H->gi.token==h->identity.generation&&
        *(const uint8_t*)0xb7efe0cull==1&&*(const uint8_t*)0xc56711aull==1;
}
static void quarantine(void){L->quarantined=1;H->quarantined=1;H->hooks.unsafe=1;H->hooks.enable_create=0;++L->rejected;}
static int finish(int complete){
    if(!L->bank.active)return 1;
    struct g6ls_image a;image(&a,0);unsigned eye=L->bank.active-1;
    L->result=g6ls_finish(&L->bank,L->bank.frame,complete,&a);
    if(L->result!=G6LS_OK){quarantine();return 0;}
    image(&a,1);if(complete){++L->completed;L->reset[eye]=H->context.reset_event;}return 1;
}
void g6n_local_shadow_graph_begin(void){
    if(L->quarantined||H->quarantined)return;
    const struct g6hs_context* h=&H->context;
    finish(selected()&&h->prepared&&h->advanced&&h->seen_taa&&h->seen_gi&&!L->bad&&
           L->seen_producer&&L->seen_trace&&
           (!*(const uint32_t*)0xb7efb14ull||L->seen_upload));
    L->seen_producer=L->seen_trace=L->seen_upload=L->bad=0;
}
void g6n_local_shadow_graph_select(const struct g6x_record* r){
    const struct g6hs_context* h=&H->context;
    if(!C->history_split||L->quarantined||H->quarantined||!L->bank.ready||L->bank.active||
       !h->active||h->failed||!g6n_motion_selected()||!H->gi.ready||!H->gi.busy||
       H->gi.active!=h->identity.eye||H->gi.token!=h->identity.generation||*(const uint8_t*)0xb7efe0cull!=1||
       *(const uint8_t*)0xc56711aull!=1)return;
    struct g6ls_image a;image(&a,0);
    L->result=g6ls_begin(&L->bank,h->identity.eye,h->identity.generation,h->epoch,&a);
    if(L->result==G6LS_OK){image(&a,1);L->native_slot=r->render_slot;++L->selected;}else ++L->rejected;
}
static int resize_joined(const struct g6r_registers* regs){
    uint64_t rbp=regs->rbp,rsp=regs->original_rsp;
    if(!rsp||(rbp&7)||rbp<rsp||rbp-rsp>0x10000||*(const uint64_t*)(rbp+8)!=0x892fd9eull)return 0;
    uint64_t dispatcher=*(const uint64_t*)rbp;
    if((dispatcher&7)||dispatcher<=rbp||dispatcher-rbp>0x10000||*(const uint64_t*)(dispatcher+8)!=0x8fd296bull)return 0;
    uint64_t render=*(const uint64_t*)dispatcher;
    if((render&7)||render<=dispatcher||render-dispatcher>0x10000||!*(const uint8_t*)(render-0x40))return 0;
    return !*(const uint32_t*)0xeab665cull&&(*(const uint32_t*)(tls()-0xf0)&2)&&*(const uint8_t*)0xe7bdd41ull;
}
void g6n_local_shadow_event(unsigned kind,const struct g6r_registers* regs){
    if(!C->history_split||L->quarantined||H->quarantined||!C->host_malloc||!C->host_free)return;
    L->magic=0x31434f4c483647ull;
    if(kind==5||kind==7){
        if(L->bank.ready&&(L->bank.active||H->context.active)&&(kind!=5||!resize_joined(regs))){quarantine();return;}
        if(!finish(0))return;
        if(L->bank.ready){
            struct local_retired* node=allocate(0,sizeof(*node));
            if(node){node->bank=L->bank;node->next=L->retired;L->retired=node;}
            /* GPU aliases and native hash-map buckets may still be referenced.
               Keep the old bank until process exit, including allocation failure. */
            ++L->retired_count;zero(&L->bank,sizeof(L->bank));
        }
        ++L->resource_epoch;L->pending=kind==5;return;
    }
    if(kind!=6||!L->pending||L->bank.ready)return;L->pending=0;
    /* Native single-slot mode has no temporal atlas. Do not invent a second
       slot or allocate per-eye histories for this valid configuration. */
    if(*(const uint8_t*)0xc56711aull!=1){++L->single_slot;return;}
    struct g6ls_image original,owned[2];image(&original,0);
    if(!g6ls_describe(&L->layout,&original,L->resource_epoch)){++L->rejected;return;}
    struct g6ls_api api;zero(&api,sizeof(api));g6g_ps5_api(&api.gpu);
    api.render_texture=(g6ls_render_texture_fn)0x3c6a690ull;
    __typeof__(api.gpu.stage_alloc) alloc=allocate;__typeof__(api.gpu.stage_free) drop=release;
    __asm__ volatile("":"+r"(alloc),"+r"(drop));api.gpu.stage_alloc=alloc;api.gpu.stage_free=drop;api.gpu.max_stage_bytes=64u*1024u*1024u;
    if(!g6ls_resources_create(&L->layout,&api,&original,owned)){++L->rejected;return;}
    L->result=g6ls_init(&L->bank,L->resource_epoch,L->layout.enabled,&original,owned);
    if(L->result==G6LS_OK)++L->created;
    else{g6ls_resources_destroy(&api,&owned[0]);g6ls_resources_destroy(&api,&owned[1]);++L->rejected;}
}
int g6n_local_shadow_upload(void* ctx,void* dest,const uint8_t* src,uint64_t* result){
    if(!L->scope||(uint64_t)ctx!=L->scope_context||tls()!=L->scope_tls)return 0;
    uint64_t(G6G_NATIVE *original)(void*,void*,const void*)=(void*)0x66a900ull;
    const struct g6hs_context* h=&H->context;
    uint64_t singleton=*(const uint64_t*)0xc567830ull;
    unsigned slot=*(const uint32_t*)0xeab6fecull;
    const uint8_t* data=src?*(const void* const*)(src+8):0;
    if(!src||*(const uint32_t*)src!=1||*(const uint64_t*)(src+16)!=240||slot>1||slot!=L->native_slot||
       (uint64_t)data!=singleton+0x60+240ull*slot||!dest||*(const uint32_t*)dest||
       *(const uint64_t*)((const uint8_t*)dest+8)!=singleton+0x370){
        L->bad=1;++L->rejected;*result=original(ctx,dest,src);return 1;
    }
    /* The non-temporal local pass still shares this GPU CB with directional
       shadows. Re-upload its untouched native payload, bypassing directional
       cold/ray/phase substitution even when no local bank exists. */
    if(L->scope==1){*result=original(ctx,dest,src);++L->native_restores;return 1;}
    if(!selected()){L->bad=1;++L->rejected;*result=original(ctx,dest,src);return 1;}
    uint8_t descriptor[64],payload[240];copy(descriptor,src,64);copy(payload,data,240);
    unsigned eye=h->identity.eye;
    int cold=!g6ls_warm(&L->bank)||L->reset[eye]!=h->reset_event||!h->prepared||!g6n_motion_history_valid();
    int constants=g6sh_constants_build(payload,data,&h->camera,cold?0:&h->previous[eye]);
    if(constants!=1)cold=1;if(!constants){L->bad=1;++L->rejected;}
    *(uint32_t*)(payload+0xdc)=L->bank.eye[eye].phase;
    if(cold){*(uint32_t*)(payload+0xd4)=1;*(uint32_t*)(payload+0xe4)|=8;++L->cold;}else ++L->warm;
    *(void**)(descriptor+8)=payload;*result=original(ctx,dest,descriptor);
    L->seen_upload=1;++L->uploads;return 1;
}
void g6n_local_producer_call(void){
    g6n_local_producer_original();
    if(selected()){L->seen_producer=1;++L->producers;}
}
void g6n_local_trace_call(void){
    if(C->history_split&&!L->quarantined&&!H->quarantined&&H->context.active&&!H->context.failed&&
       *(const uint32_t*)0xb7efb14ull&&*(const uint64_t*)0xc567830ull){
        int isolated=selected();
        if(!isolated)L->native_slot=*(const uint32_t*)0xeab6fecull;
        L->scope_tls=tls();L->scope_context=*(const uint64_t*)(L->scope_tls-0x28);L->scope=isolated?2:1;
        ((void(G6G_NATIVE *)(void*))0x66a4f0ull)((void*)(uintptr_t)*(const uint64_t*)0xc567830ull);
        L->scope=0;
    }
    g6n_local_trace_original();
    if(selected()){L->seen_trace=1;++L->traces;}
}
