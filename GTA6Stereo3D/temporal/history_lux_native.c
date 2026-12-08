#include "native.h"
#include "history_native.h"
#include "history_lux_native.h"
#include "history_lux_bank.h"
#include "history_lux_snapshot.h"
#include "history_lux_snapshot_data.h"
#include "gi_probe_scope.h"
extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6n_state g6n_storage;
extern __attribute__((visibility("hidden"))) struct g6hn_state g6n_history_storage;
extern __attribute__((visibility("hidden"))) struct g6pq_state g6n_motion_probe_storage;
struct g6ln_state {
    struct g6lb_state bank;
    uint64_t gpu,generation[2],epoch[2],reset[2],copies,rejected;
    uint64_t material[2],programs[2];
    uint32_t ticket,initialized;
};
__attribute__((section(".g6_history"),visibility("hidden"))) struct g6ln_state g6n_lux_storage;
#define C (&g6n_configuration)
#define S (&g6n_storage)
#define H (&g6n_history_storage)
#define L (&g6n_lux_storage)
enum {G6LN_CODE=0x130000,G6LN_SNAPSHOTS=0x130100,G6LN_FENCE=0x130200,G6LN_POOL=0x131000};
_Static_assert(sizeof(g6ls_shader_bytes)<=G6LN_SNAPSHOTS-G6LN_CODE,"Lux kernel slot");
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
static void copy(void* d,const void* p,unsigned n){uint8_t* a=d;const uint8_t* b=p;while(n--)*a++=*b++;}
static uint64_t program_slot(unsigned kind,unsigned pass){
    uint64_t material=*(const uint64_t*)(kind?0xb7f4650ull:0xb7f0430ull);
    unsigned technique=*(const uint8_t*)(kind?0xb7f4659ull:0xb7f0438ull);
    if(!ptr(material)||technique!=(kind?0u:1u))return 0;
    uint64_t programs=*(const uint64_t*)(material+0xc60),techniques=*(const uint64_t*)(material+0xc68),passes=*(const uint64_t*)(material+0xc70);
    if(!ptr(programs)||!ptr(techniques)||!ptr(passes))return 0;
    unsigned base=(*(const uint32_t*)(techniques+4*technique)>>15)&511;
    unsigned index=*(const uint8_t*)(passes+24*(base+pass)+5);
    return programs+8*index;
}
int g6n_lux_graph_begin(void){
    if(!G6_ENABLE_LUX_HISTORY)return 1;
    /* A material rebuild must never make us dereference its old alias table.
       GI/SR resource quarantine alone does not invalidate this shader table:
       restore our aliases before disabling the history path. */
    if(L->initialized)for(unsigned kind=0;kind<2;++kind){
        uint64_t material=*(const uint64_t*)(kind?0xb7f4650ull:0xb7f0430ull);
        if(material!=L->material[kind]||!ptr(material)||*(const uint64_t*)(material+0xc60)!=L->programs[kind]){
            ++L->bank.rejected;return 0;
        }
    }
    if(!g6lb_restore(&L->bank))return 0;
    if(H->quarantined||!C->history_split||!S->ready||!S->gpu[0]||L->bank.rejected)return 0;
    /* A graph callback also runs during startup/loading, before these material
       techniques and histories are usable. Do not prepare or reject shaders
       until native GI/SR resource creation and the data path are ready. */
    if(!H->initialized||!H->gi.ready||!H->sr.attached||!S->runtime.input.mode)return 0;
    uint64_t gpu=S->gpu[0]+G6N_HISTORY_GPU_OFFSET;
    if(L->initialized)return L->gpu==gpu&&L->bank.ready;
    if(!g6hm_prepare(&H->motion,gpu))return 0;
    struct g6lb_input in[G6LX_PATCH_COUNT]={0};
    for(unsigned i=0;i<G6LX_PATCH_COUNT;++i){
        unsigned kind=g6lx_patches[i].kind,pass=g6lx_patches[i].pass_index;struct g6lb_input* p=in+i;
        p->slot=program_slot(kind,pass);if(!p->slot)return 0;
        p->original=*(const uint64_t*)p->slot;if(!ptr(p->original))return 0;
        p->source=p->original;p->source_bytes=g6lx_patches[i].native_bytes;
        if(!kind&&(pass==53||pass==54)){
            p->source=g6hm_program(&H->motion,p->original);p->source_bytes=g6hm_code_bytes(&H->motion,p->source);p->special=1;
        }else if(!kind&&pass==28){
            if(!g6pq_prepare(&g6n_motion_probe_storage,gpu+0x110000,p->original))return 0;
            p->source=g6pq_program(&g6n_motion_probe_storage,p->original,0);p->source_bytes=g6pq_normal_code_bytes();p->special=1;
        }else if(kind&&(pass==11||pass==13||pass==16)){
            p->source=g6n_hist_sr_lux_source(p->original,&p->source_bytes);p->special=1;
        }
        /* Global previous-Lux does not imply a same-eye bank. GI29/30 read
           shared BDAB658 (F17643A5); deferred/PPR variants are not proven to
           consume these private histories. Keep their native scale intact. */
        if(!kind&&(pass==3||pass==8||pass==29||pass==30||pass==59||pass==60))p->special=G6LB_NATIVE;
        if(!p->source||!p->source_bytes)return 0;
    }
    if(!g6lb_prepare(&L->bank,in,gpu+G6LN_POOL,G6N_HISTORY_GPU_BYTES-G6LN_POOL,gpu+G6LN_SNAPSHOTS))return 0;
    for(unsigned kind=0;kind<2;++kind){
        L->material[kind]=*(const uint64_t*)(kind?0xb7f4650ull:0xb7f0430ull);
        L->programs[kind]=*(const uint64_t*)(L->material[kind]+0xc60);
    }
    copy((void*)(gpu+G6LN_CODE),g6ls_shader_bytes,sizeof(g6ls_shader_bytes));
    /* Once, before publication. Cold graphs retain native bindings. */
    for(unsigned i=0;i<0x100;++i)*(uint8_t*)(gpu+G6LN_SNAPSHOTS+i)=0;
    *(uint64_t*)(gpu+G6LN_FENCE)=0;
    __asm__ volatile("sfence":::"memory");L->gpu=gpu;L->initialized=1;return 1;
}
void g6n_lux_graph_select(void){
    if(!G6_ENABLE_LUX_HISTORY)return;
    struct g6hs_context* h=&H->context;
    if(!h->active||!L->initialized)return;
    unsigned eye=h->identity.eye;uint64_t previous=h->previous[eye].generation;
    if(!previous)return;
    if(previous+2!=h->identity.generation||L->generation[eye]!=previous||L->epoch[eye]!=h->epoch||
       L->reset[eye]!=h->reset_event||!g6lb_select(&L->bank,eye)){
        h->failed=1;++L->rejected;
    }
}
uint64_t g6n_lux_program(uint64_t original,uint64_t variant){return G6_ENABLE_LUX_HISTORY?g6lb_wrap(&L->bank,original,variant):variant;}
static uint64_t current_scale(void* context){
    if(!context)return 0;
    unsigned index=*(const uint32_t*)0xc303abcull;
    uint16_t handle=*(const uint16_t*)0xc436b20ull;
    if(index>1||handle!=0x74)return 0;
    uint64_t owner=*(const uint64_t*)(0xc303760ull+8*index);if(!ptr(owner))return 0;
    uint64_t view=*(const uint64_t*)(owner+0x28);if(!ptr(view))return 0;
    if(*(const uint64_t*)((const uint8_t*)context+0x40+(handle>>2)*8)!=view||*(const uint64_t*)(view+8)!=owner)return 0;
    uint64_t desc=*(const uint64_t*)(view+0x18);if(!ptr(desc))return 0;
    const uint32_t* d=(const void*)desc;
    if((d[1]&0xffff0000u)!=0x00100000u||d[2]!=1||d[3]!=0x5204)return 0;
    uint64_t address=d[0]|((uint64_t)(d[1]&65535)<<32);
    return ptr(address)&&!(address&15)?address:0;
}
int g6n_lux_snapshot(void* ctx,uint64_t generation){
    if(!G6_ENABLE_LUX_HISTORY)return 1;
    struct g6hs_context* h=&H->context;
    if(!L->initialized||!h->active||!h->prepared||h->failed||generation!=h->identity.generation)return 0;
    unsigned eye=h->identity.eye;L->generation[eye]=0;
    uint64_t source=current_scale(ctx);
    if(!source||L->ticket>0xfffffffcu)goto reject;
    uint32_t ticket=L->ticket+1;L->ticket+=2;
    struct g6ls_arguments a={ctx,L->gpu+G6LN_CODE,source,L->gpu+G6LN_SNAPSHOTS+eye*64,generation,L->gpu+G6LN_FENCE,ticket,*(const uint16_t*)0xe7d1d12ull};
    struct g6mu_native upload={{(void*)0x894f350ull,(void*)0xd308d0ull},(void*)0x8927130ull};
    if(!g6ls_record(&a,&upload,(g6sync_reserve_fn)C->history_reserve))goto reject;
    L->epoch[eye]=h->epoch;L->reset[eye]=h->reset_event;L->generation[eye]=generation;++L->copies;return 1;
reject:
    ++L->rejected;h->failed=1;return 0;
}
