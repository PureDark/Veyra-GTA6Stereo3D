#include "gi_screen_scope.h"
#include "native.h"
#include "history_native.h"
#include "motion_native.h"
extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6hn_state g6n_history_storage;
__attribute__((section(".g6_history"),visibility("hidden"))) struct g6gs_state g6n_gi_screen_storage;
_Static_assert(sizeof(struct g6gs_scope)<=640,"GI29/30 assembly scope capacity");
#define C (&g6n_configuration)
#define H (&g6n_history_storage)
#define Q (&g6n_gi_screen_storage)
static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const unsigned char* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,unsigned n){const unsigned char* x=a;const unsigned char* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
#ifndef G6GS_TLS
static uint64_t tls(void){uint64_t t;__asm__ volatile("mov %%fs:0,%0":"=r"(t));return t;}
#define G6GS_TLS() tls()
#endif
#ifndef G6GS_NATIVE
#define G6GS_NATIVE(address) ((void*)(uintptr_t)(address))
#endif
static void reason(unsigned why,uint64_t generation,int failed){
    __atomic_add_fetch(&Q->reasons[why],1,__ATOMIC_RELAXED);
    __atomic_store_n(&Q->last_reason,why,__ATOMIC_RELAXED);
    __atomic_store_n(&Q->last_generation,generation,__ATOMIC_RELAXED);
    if(failed){__atomic_add_fetch(&Q->rejected,1,__ATOMIC_RELAXED);H->context.failed=1;}
}
void g6n_gi_screen_begin(void* context,struct g6gs_scope* scope){
    struct g6hs_context* h=&H->context;uint64_t generation=h->identity.generation;
    __atomic_add_fetch(&Q->dispatches,1,__ATOMIC_RELAXED);
    if(!C->history_split||!H->initialized||H->quarantined||!h->active||!h->prepared||!g6n_motion_selected()){
        reason(G6GS_OUTSIDE,generation,0);return;
    }
    uint64_t t=G6GS_TLS(),viewport=*(const uint64_t*)(t-0x20);
    if(!context||context!=*(void**)(t-0x28)||!h->identity.primary||viewport!=h->identity.primary+0x770){
        reason(G6GS_FOREIGN,generation,0);return;
    }
    __atomic_add_fetch(&Q->candidates,1,__ATOMIC_RELAXED);
    if(!scope||scope->binding.active){reason(G6GS_SCOPE,generation,1);return;}
    if(h->failed||!h->advanced||h->identity.eye>1||h->identity.motion_mode||h->gi!=&H->gi||
       !H->gi.ready||!H->gi.busy||H->gi.active!=h->identity.eye||H->gi.token!=generation||H->gi_cb_generation!=generation){
        reason(G6GS_HISTORY,generation,1);return;
    }
    uint64_t tag=0,motion_generation=0;
    /* A cold pair is expected at startup/reset and must not prevent the next
       graph from establishing a valid previous camera. GPU pixel work stays
       in the existing early-compose path; this hook never reads GPU tags. */
    if(!g6n_motion_enabled()||!g6n_motion_consumer_gate(&tag,&motion_generation)){
        reason(G6GS_COLD,generation,0);return;
    }
    const struct g6hc_camera* c=&h->camera;const struct g6hc_camera* p=&h->previous[h->identity.eye];
    if(!generation||motion_generation!=generation||!tag||c->generation!=generation||generation<3||
       p->generation!=generation-2||c->owner!=h->identity.owner||c->eye!=h->identity.eye||
       c->history!=h->identity.history||c->settings!=h->identity.settings){
        reason(G6GS_GENERATION,generation,1);return;
    }
    unsigned index=*(const uint32_t*)((const unsigned char*)context+0x12110);
    if(index>=8){reason(G6GS_SLOT,generation,1);return;}
    const unsigned char* common=G6GS_NATIVE(0xe7d0920ull+(uint64_t)index*480);
    const unsigned char* view=(const void*)viewport;
    if(!equal(common,c->view,64)||!equal(common+64,c->projection,64)||
       !equal(view+0x280,c->view,64)||!equal(view+0x2c0,c->projection,64)||!equal(view+0x708,c->jitter,8)){
        reason(G6GS_CAMERA,generation,1);return;
    }
    unsigned char built[G6CB_BYTES];
    if(g6hs_camera_cb(h,built,common)!=1){reason(G6GS_BUILD,generation,1);return;}
    copy(scope->payload,common,G6CB_BYTES);copy(scope->payload+0x1a0,built+0x1a0,64);
    const struct g6cb_native binding={G6GS_NATIVE(0x894f350ull),G6GS_NATIVE(0xd308d0ull)};
    uint16_t handle=*(const uint16_t*)G6GS_NATIVE(0xe7d1d12ull);
    if(!g6cb_begin_bytes(&scope->binding,context,handle,scope->payload,G6CB_BYTES,&binding)){
        reason(G6GS_BINDING,generation,1);return;
    }
    scope->generation=generation;__atomic_add_fetch(&Q->begun,1,__ATOMIC_RELAXED);
    reason(G6GS_NONE,generation,0);
}
void g6n_gi_screen_end(struct g6gs_scope* scope){
    if(!scope||!scope->binding.active)return;
    if(!g6cb_end(&scope->binding)){reason(G6GS_END,scope->generation,1);return;}
    __atomic_add_fetch(&Q->completed,1,__ATOMIC_RELAXED);
}
