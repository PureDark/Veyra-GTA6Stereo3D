#include "native.h"
#include "history_native.h"
#include "history_shadow_native.h"
#include "shadow_alias_bank.h"
#include "shadow_constants.h"
#include "motion_native.h"
#include "local_shadow_native.h"
#include "shadow_phase.h"

extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6hn_state g6n_history_storage;
extern __attribute__((visibility("hidden"))) struct g6n_state g6n_storage;
#define C (&g6n_configuration)
#define H (&g6n_history_storage)
struct shadow_retired { struct shadow_retired* next; struct g6sh_bank bank; };
struct g6sn_state {
    uint64_t magic;
    struct g6sh_bank bank;
    struct g6sh_ticket ticket;
    struct shadow_retired* retired;
    uint64_t resource_epoch,context_epoch,epoch[2],reset[2];
    uint64_t created,selected,completed,rejected,uploads,depth_writes,retired_count;
    uint64_t zero_bytes,allocation_bytes;
    uint64_t constants_warm,constants_cold,constants_invalid;
    uint32_t original_lod,seen_upload,seen_depth,native_cold,native_upload,bad_constants,quarantined;
    int32_t result;
};
__attribute__((section(".g6_history"),visibility("hidden"))) struct g6sn_state g6n_shadow_storage;
#define Q (&g6n_shadow_storage)
struct shadow_phase_state {
    struct g6sp_state programs;
    uint64_t singleton,material,table,gpu;
};
__attribute__((section(".g6_history"),visibility("hidden"))) struct shadow_phase_state g6n_shadow_phase_storage;
#define P (&g6n_shadow_phase_storage)
static void copy(void* d,const void* p,size_t n){uint8_t* a=d;const uint8_t* b=p;while(n--)*a++=*b++;}
static void zero(void* p,size_t n){uint8_t* a=p;while(n--)*a++=0;}
static int equal(const void* a,const void* b,size_t n){const uint8_t* x=a;const uint8_t* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
static uint64_t tls(void){
#ifdef G6_SHADOW_ADAPTER_TEST
    extern uint64_t shadow_test_tls;return shadow_test_tls;
#else
    uint64_t p;__asm__ volatile("mov %%fs:0,%0":"=r"(p));return p;
#endif
}
static int resize_joined(const struct g6r_registers* regs){
    uint64_t rbp=regs->rbp,rsp=regs->original_rsp;
    if(!rsp||(rbp&7)||rbp<rsp||rbp-rsp>0x10000||*(const uint64_t*)(rbp+8)!=0x684af55ull)return 0;
    uint64_t callback=*(const uint64_t*)rbp;
    if((callback&7)||callback<=rbp||callback-rbp>0x10000||*(const uint64_t*)(callback+8)!=0x892fd9eull)return 0;
    uint64_t dispatcher=*(const uint64_t*)callback;
    if((dispatcher&7)||dispatcher<=callback||dispatcher-callback>0x10000||*(const uint64_t*)(dispatcher+8)!=0x8fd296bull)return 0;
    uint64_t render=*(const uint64_t*)dispatcher;
    if((render&7)||render<=dispatcher||render-dispatcher>0x10000||!*(const uint8_t*)(render-0x40))return 0;
    return !*(const uint32_t*)0xeab665cull&&(*(const uint32_t*)(tls()-0xf0)&2)&&*(const uint8_t*)0xe7bdd41ull;
}
static uint64_t singleton(void){return *(const uint64_t*)0xc567830ull;}
static int phase_restore(void){
    if(!P->programs.ready)return 1;
    /* A rebuild must not let us follow a freed program table. The native
       resource lifecycle calls this while the old singleton is still owned. */
    uint64_t p=singleton();
    if(p!=P->singleton||*(const uint64_t*)(p+0x240)!=P->material||
       *(const uint64_t*)(P->material+0xc60)!=P->table)return 0;
    return g6sp_restore(&P->programs);
}
static int phase_prepare(void){
    if(!g6n_storage.ready||!g6n_storage.gpu[0])return 0;
    uint64_t p=singleton(),m=*(const uint64_t*)(p+0x240);
    if(!ptr(m)||*(const uint8_t*)(p+0x308)!=0||*(const uint8_t*)(p+0x309)!=2)return 0;
    uint64_t table=*(const uint64_t*)(m+0xc60),tech=*(const uint64_t*)(m+0xc68),passes=*(const uint64_t*)(m+0xc70);
    uint64_t gpu=g6n_storage.gpu[0]+G6N_HISTORY_GPU_OFFSET+G6SP_POOL_OFFSET;
    if(!ptr(table)||!ptr(tech)||!ptr(passes))return 0;
    if(P->programs.ready)return P->singleton==p&&P->material==m&&P->table==table&&P->gpu==gpu&&!P->programs.rejected;
    const unsigned techniques[3]={0,2,0},indices[3]={0,1,6};uint64_t slots[3];
    for(unsigned i=0;i<3;++i){
        unsigned base=(*(const uint32_t*)(tech+4*techniques[i])>>15)&511;
        slots[i]=table+8ull*(*(const uint8_t*)(passes+24*(base+indices[i])+5));
    }
    if(!g6sp_prepare(&P->programs,slots,gpu))return 0;
    P->singleton=p;P->material=m;P->table=table;P->gpu=gpu;return 1;
}
static void* allocate(size_t n){return C->host_malloc?((void*(*)(size_t))C->host_malloc)(n):0;}
static void release(void* p){if(p&&C->host_free)((void(*)(void*))C->host_free)(p);}
static uint64_t underlying(uint64_t p){return ptr(p)?*(const uint64_t*)(p+8):0;}
static unsigned base(unsigned g){return g<3?g*4:12;}
static unsigned count(unsigned g){return g<3?2:1;}
static void aliases(struct g6sh_aliases* a,int write){
    uint64_t p=Q->bank.layout.singleton;
    for(unsigned i=0;i<G6SH_ALIAS_COUNT;++i){
        uint64_t* field=(void*)(p+g6sh_alias_offsets[i]);
        if(write)*field=a->value[i];else a->value[i]=*field;
    }
}
static void destroy(void* context,unsigned eye,struct g6sh_aliases* a){
    (void)context;(void)eye;
    for(unsigned g=0;g<4;++g)for(unsigned s=0;s<count(g);++s){
        unsigned b=base(g)+s,v=b+count(g);
        if(a->value[v])((g6g_release_fn)0x1fc9f00ull)((void*)a->value[v]);
        if(a->value[b])((g6g_release_fn)0x3dced50ull)((void*)a->value[b]);
        a->value[b]=a->value[v]=0;
    }
}
static int describe(struct g6sh_layout* l,struct g6sh_aliases* a,uint64_t p){
    static const uint8_t formats[4]={0x39,0x3e,0x3d,0x36};
    if(!ptr(p))return 0;
    zero(l,sizeof(*l));l->version=G6SH_LAYOUT_VERSION;l->singleton=p;
    l->resource_epoch=Q->resource_epoch;l->mode=*(const uint32_t*)(p+8);
    for(unsigned i=0;i<G6SH_ALIAS_COUNT;++i)a->value[i]=*(const uint64_t*)(p+g6sh_alias_offsets[i]);
    for(unsigned g=0;g<4;++g){
        unsigned b=base(g),n=count(g);
        if(!a->value[b]&&(g==1||g==2)){
            for(unsigned i=0;i<2*n;++i)if(a->value[b+i])return 0;
            continue;
        }
        l->enabled_groups|=1u<<g;l->format[g]=formats[g];
        for(unsigned s=0;s<n;++s){
            uint64_t r=underlying(a->value[b+s]);
            if(!ptr(r)||underlying(a->value[b+n+s])!=r)return 0;
            const uint8_t* d=(const void*)(r+0x38);
            if(!*(const uint16_t*)d||!*(const uint16_t*)(d+2)||*(const uint16_t*)(d+4)!=1||
               d[6]!=1||d[7]!=formats[g]||d[10]!=1||!*(const uint64_t*)(r+0x18))return 0;
            if(s&&(l->width[g]!=*(const uint16_t*)d||l->height[g]!=*(const uint16_t*)(d+2)))return 0;
            l->width[g]=*(const uint16_t*)d;l->height[g]=*(const uint16_t*)(d+2);
        }
    }
    return 1;
}
static int create(void* context,unsigned eye,const struct g6sh_layout* l,const struct g6sh_aliases* original,struct g6sh_aliases* out){
    (void)context;(void)eye;(void)original;
    void* stage=0;size_t capacity=0;int result=0;
    const uint32_t clear[4]={0};
    for(unsigned g=0;g<4;++g)if(l->enabled_groups&(1u<<g)){
        uint8_t desc[14]={0};
        *(uint16_t*)desc=l->width[g];*(uint16_t*)(desc+2)=l->height[g];
        desc[4]=desc[6]=desc[10]=1;desc[7]=l->format[g];desc[8]=0xff;
        uint32_t bytes=((g6g_linear_bytes_fn)0x2653d90ull)(desc,0,1);
        if(!bytes||bytes>64u*1024u*1024u)goto done;
        if(bytes>capacity){
            release(stage);stage=allocate(bytes);capacity=0;
            if(!stage)goto done;
            zero(stage,bytes);capacity=bytes;Q->zero_bytes+=bytes;
        }
        struct g6g_initial_data init={stage,bytes,0};
        for(unsigned s=0;s<count(g);++s){
            unsigned b=base(g)+s,v=b+count(g);uint8_t view[28]={0};
            void* owner=((g6g_create_texture_fn)0x1fc6540ull)(0,0,0,desc,clear,&init,0x88,0);
            if(!owner)goto done;
            out->value[b]=(uint64_t)owner;
            uint64_t r=underlying((uint64_t)owner);
            if(!ptr(r)||!equal((const void*)(r+0x38),desc,8))goto done;
            copy(view,(const void*)0x9eb0c60ull,16);*(uint32_t*)(view+16)=4095;
            unsigned f=((const uint8_t*)owner)[0x13];
            if((f<=0x37&&((UINT64_C(0x80010000100000)>>f)&1))||f==0x76)view[24]=1;
            out->value[v]=(uint64_t)((g6g_create_view_fn)0x1fc9780ull)((void*)r,view,0);
            if(!out->value[v]||underlying(out->value[v])!=r)goto done;
            Q->allocation_bytes+=bytes;
        }
    }
    result=1;
done:release(stage);return result;
}
static int visible(void){return Q->bank.ready&&singleton()==Q->bank.layout.singleton;}
static void finish(int complete){
    if(!Q->bank.active)return;
    if(!visible()){++Q->rejected;return;}
    struct g6sh_aliases a;aliases(&a,0);
    unsigned eye=Q->ticket.eye;
    uint8_t* lod=(void*)(singleton()+0x3d0);
    Q->result=g6sh_bank_finish(&Q->bank,&Q->bank.layout,&Q->ticket,complete,*lod!=0,&a);
    if(Q->result!=G6SH_OK){++Q->rejected;return;}
    aliases(&a,1);*lod=Q->original_lod;Q->native_cold=1;
    if(complete){++Q->completed;Q->epoch[eye]=H->context.epoch;Q->reset[eye]=H->context.reset_event;}
}
void g6n_shadow_graph_begin(void){
    g6n_local_shadow_graph_begin();
    if(!phase_restore()){Q->quarantined=1;H->quarantined=1;++Q->rejected;return;}
    if(Q->quarantined||H->quarantined)return;
    if(!Q->bank.active){if(Q->native_upload)Q->native_cold=0;}
    else {
        const struct g6hs_context* h=&H->context;
        finish(h->active&&h->identity.generation==Q->ticket.frame&&h->prepared&&h->advanced&&
               h->seen_taa&&!h->failed&&Q->seen_upload&&Q->seen_depth&&!Q->bad_constants);
    }
    Q->native_upload=Q->seen_upload=Q->seen_depth=Q->bad_constants=0;
}
void g6n_shadow_graph_select(const struct g6x_record* r){
    g6n_local_shadow_graph_select(r);
    const struct g6hs_context* h=&H->context;
    if(!C->history_split||Q->quarantined||H->quarantined||!h->active||h->failed||!g6n_motion_selected()||!visible()||Q->bank.active)return;
    if(*(const uint32_t*)(singleton()+8)!=Q->bank.layout.mode){Q->result=G6SH_INVALID_LAYOUT;++Q->rejected;return;}
    if(!phase_prepare()){++Q->rejected;return;}
    if(Q->context_epoch!=h->epoch){
        Q->result=g6sh_bank_reset(&Q->bank,3);if(Q->result!=G6SH_OK){++Q->rejected;return;}
        Q->context_epoch=h->epoch;
    }
    struct g6sh_aliases a;aliases(&a,0);
    if(!g6sp_select(&P->programs)){++Q->rejected;return;}
    Q->result=g6sh_bank_begin(&Q->bank,&Q->bank.layout,h->identity.eye,r->render_slot,h->identity.generation,&a,&Q->ticket);
    if(Q->result!=G6SH_OK){g6sp_restore(&P->programs);++Q->rejected;return;}
    uint8_t* lod=(void*)(singleton()+0x3d0);Q->original_lod=*lod;*lod=Q->ticket.lod_valid;
    aliases(&a,1);++Q->selected;
}
/* Native init/resize/release only. Published GPU resources are retired, never
   freed just because the CPU reached a graph or destructor. */
void g6n_shadow_event(unsigned kind,const struct g6r_registers* regs){
    if(kind>=5){g6n_local_shadow_event(kind,regs);return;}
    if(!C->history_split||Q->quarantined||H->quarantined||!C->host_malloc||!C->host_free)return;
    Q->magic=0x31574853483647ull;
    if(kind==4){
        if(visible()&&Q->bank.active&&regs->rbx==singleton()){
            __atomic_store_n(&Q->seen_depth,1,__ATOMIC_RELEASE);++Q->depth_writes;
        }
        return;
    }
    if(kind==1||kind==3){
        /* Retiring GPU objects does not join CPU recorders. Only the proven
           resize callback may restore aliases while a graph is active. */
        if(Q->bank.ready&&(Q->bank.active||H->context.active)&&
           (kind!=1||!resize_joined(regs))){
            Q->quarantined=1;H->quarantined=1;H->hooks.unsafe=1;H->hooks.enable_create=0;
            ++Q->rejected;return;
        }
        if(!phase_restore()){Q->quarantined=1;H->quarantined=1;++Q->rejected;return;}
        finish(0);
        if(Q->bank.active){++Q->rejected;return;}
        if(Q->bank.ready){
            struct shadow_retired* node=allocate(sizeof(*node));
            if(node){node->bank=Q->bank;node->next=Q->retired;Q->retired=node;}
            /* Exceptional node-allocation failure also retains GPU resources
               until process exit, rather than freeing queued references. */
            ++Q->retired_count;zero(&Q->bank,sizeof(Q->bank));
        }
        ++Q->resource_epoch;Q->context_epoch=0;return;
    }
    if(kind!=2||Q->bank.ready||Q->bank.active)return;
    struct g6sh_layout l;struct g6sh_aliases a;
    if(!describe(&l,&a,singleton())){Q->result=G6SH_INVALID_LAYOUT;++Q->rejected;return;}
    struct g6sh_callbacks api;api.context=0;
    __typeof__(api.create) creator=create;__typeof__(api.destroy) destructor=destroy;
    /* Keep callback addresses runtime RIP-relative in this raw PIC image. */
    __asm__ volatile("":"+r"(creator),"+r"(destructor));
    api.create=creator;api.destroy=destructor;
    Q->result=g6sh_bank_create(&Q->bank,&l,&a,&api);
    if(Q->result==G6SH_OK)++Q->created;else ++Q->rejected;
}
uint64_t g6n_shadow_upload(void* ctx,void* destination,const uint8_t* source){
    uint64_t local_result;
    if(g6n_local_shadow_upload(ctx,destination,source,&local_result))return local_result;
    uint64_t(G6G_NATIVE *original)(void*,void*,const void*)=(void*)0x66a900ull;
    if(Q->quarantined||H->quarantined)return original(ctx,destination,source);
    const struct g6hs_context* h=&H->context;
    if(!source||*(const uint32_t*)source!=1||*(const uint64_t*)(source+16)!=240)return original(ctx,destination,source);
    const uint8_t* data=*(const void* const*)(source+8);
    if(!data)return original(ctx,destination,source);
    int active=visible()&&Q->bank.active&&h->active&&h->identity.generation==Q->ticket.frame;
    if(!active&&!Q->native_cold)return original(ctx,destination,source);
    uint8_t descriptor[64],payload[240];copy(descriptor,source,sizeof(descriptor));copy(payload,data,sizeof(payload));
    if(active){
        /* 66a4f0 selects its CPU source by render slot, not the current TLS
           viewport (LOD/shadow setup may temporarily bind another viewport). */
        unsigned slot=*(const uint32_t*)0xeab6fecull;
        if(slot!=Q->ticket.native_slot||(uint64_t)data!=singleton()+0x60+240ull*slot||
           !destination||*(const uint32_t*)destination||*(const uint64_t*)((const uint8_t*)destination+8)!=singleton()+0x370){
            Q->bad_constants=1;++Q->rejected;return original(ctx,destination,source);
        }
        unsigned eye=Q->ticket.eye;
        int cold=!Q->ticket.valid||Q->epoch[eye]!=h->epoch||Q->reset[eye]!=h->reset_event||
                 !h->prepared||h->failed||!g6n_motion_history_valid();
        int constants=g6sh_constants_build(payload,data,&h->camera,cold?0:&h->previous[eye]);
        if(constants!=1)cold=1;
        if(!constants){Q->bad_constants=1;++Q->constants_invalid;}
        else if(constants==1)++Q->constants_warm;else ++Q->constants_cold;
        *(uint32_t*)(payload+0xdc)=Q->ticket.phase;
        if(cold){*(uint32_t*)(payload+0xd4)=1;*(uint32_t*)(payload+0xe4)|=8;}
        __atomic_store_n(&Q->seen_upload,1,__ATOMIC_RELEASE);++Q->uploads;
    }else{
        *(uint32_t*)(payload+0xd4)=1;*(uint32_t*)(payload+0xe4)|=8;Q->native_upload=1;
    }
    *(void**)(descriptor+8)=payload;
    /* 66af27 copies all CPU source bytes into native upload storage before
       returning; no stack pointer survives this call. Native barriers remain. */
    return original(ctx,destination,descriptor);
}
