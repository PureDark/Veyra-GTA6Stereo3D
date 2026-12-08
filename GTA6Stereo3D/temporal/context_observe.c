#include "native.h"
#ifdef G6_ENABLE_BVH_QUERY
#include "query_native.h"
#endif
#ifdef G6_HISTORY_NATIVE
#include "history_native.h"
#endif
#ifdef G6_CONTEXT_TEST
extern struct g6n_config test_config;
extern struct g6n_state test_state;
extern uint64_t test_registry,test_tls;
extern uint32_t test_update_slot,test_render_slot;
#define C (&test_config)
#define S (&test_state)
#else
extern __attribute__((visibility("hidden"))) struct g6n_config g6n_configuration;
extern __attribute__((visibility("hidden"))) struct g6n_state g6n_storage;
#define C (&g6n_configuration)
#define S (&g6n_storage)
#endif
static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const volatile unsigned char* b=p;while(n--)*a++=*b++;}
static int equal(const void* a,const void* b,unsigned n){const unsigned char* x=a;const volatile unsigned char* y=b;while(n--)if(*x++!=*y++)return 0;return 1;}
static int pointer(uint64_t p){return p>=0x100000000ull&&p<0x4000000000ull&&!(p&7);}
static uint64_t hash(const void* p,unsigned n){const unsigned char* b=p;uint64_t h=14695981039346656037ull;while(n--){h^=*b++;h*=1099511628211ull;}return h;}
static int viewport(struct g6x_viewport* out,uint64_t address){
    const unsigned char* v=(const void*)address;out->address=address;
    copy(out->matrices,v+0x40,192);copy(out->fov,v+0x6d8,4);copy(out->fov+1,v+0x6e8,4);
    copy(out->lens_jitter,v+0x6f8,24);copy(out->tail,v+0x720,8);
    // Detect ordinary concurrent publication; this is observational, not a
    // native seqlock and cannot prove that an ABA overwrite did not occur.
    return equal(out->matrices,v+0x40,192)&&equal(out->fov,v+0x6d8,4)&&
        equal(out->fov+1,v+0x6e8,4)&&equal(out->lens_jitter,v+0x6f8,24)&&equal(out->tail,v+0x720,8);
}
void g6n_context_event(unsigned kind,uint64_t argument){
#ifdef G6_ENABLE_BVH_QUERY
    if(kind==G6X_GRAPH&&__atomic_load_n(&g6n_bvh_extension_ready,__ATOMIC_ACQUIRE))g6n_bvh_graph();
#endif
    if(!C->context_observe||!S->ready||!C->armed)return;
    struct g6x_observer* h=&S->context_observer;
    uint64_t graph=kind==G6X_GRAPH?__atomic_add_fetch(&h->graph,1,__ATOMIC_RELAXED):__atomic_load_n(&h->graph,__ATOMIC_RELAXED);
    if(__atomic_exchange_n(&h->lock,1,__ATOMIC_ACQUIRE)){
        __atomic_add_fetch(&h->dropped,1,__ATOMIC_RELAXED);return;
    }
    uint64_t sequence=h->next+1;
    struct g6x_record* r=&h->records[(sequence-1)%G6X_COUNT];
    __atomic_store_n(&r->sequence,0,__ATOMIC_RELEASE);
    unsigned char* bytes=(void*)r;for(unsigned i=8;i<sizeof(*r);++i)bytes[i]=0;
    r->kind=kind;r->argument=argument;r->graph=graph;r->stamp=((uint64_t(*)(void))C->time)();
#ifdef G6_CONTEXT_TEST
    r->tls=test_tls;r->registry=test_registry;r->update_slot=test_update_slot;r->render_slot=test_render_slot;
#else
    __asm__ volatile("mov %%fs:0,%0":"=r"(r->tls));
    r->registry=*(const uint64_t*)0xc567780ull;
    r->update_slot=*(const uint32_t*)0xeab6fe8ull;r->render_slot=*(const uint32_t*)0xeab6fecull;
#endif
    r->tls_viewport=*(const uint64_t*)(r->tls-0x20);r->tls_flags=*(const uint32_t*)(r->tls-0xf0);
    if(__atomic_exchange_n(&S->camera_lock,1,__ATOMIC_ACQUIRE)){r->status=G6X_CAMERA_BUSY;goto done;}
    r->scene_owner=S->scene.owner;r->scene_frame=S->scene.frame;r->scene_next=S->scene.next;
    r->jitter_generation=S->jitter_generation;r->scene_source=S->scene_jitter_source;
    for(unsigned i=0;i<4;++i){
        const struct g6n_scene_fact* f=&S->scene.facts[i];struct g6x_fact* dst=&r->facts[i];
        dst->generation=S->scene_jitter_frames[i];dst->stamp=f->stamp;dst->sequence=f->sequence;dst->applied=f->applied;
        dst->eye=f->eye;dst->settings=f->settings;dst->history=f->history;
        dst->motion_mode=S->scene_motion_modes[i];
        if(f->eye<2){const struct g6a_eye_camera* eye=&f->eyes[f->eye];
            dst->view_hash=hash(eye->view,64);dst->inverse_hash=hash(eye->inverse,64);
            copy(dst->focal_centre,eye->projection,4);copy(dst->focal_centre+1,eye->projection+5,4);
            copy(dst->focal_centre+2,eye->projection+8,8);
        }
        copy(dst->jitter,S->scene_jitter_fields[i],16);
    }
    if(!pointer(r->registry)){r->status|=G6X_BAD_REGISTRY;goto unlock;}
    const unsigned char* registry=(const void*)r->registry;
    uint64_t entries=*(const uint64_t*)registry;unsigned count=*(const uint16_t*)(registry+8);
    if(count>256||(count&&!pointer(entries))){r->status|=G6X_BAD_REGISTRY;goto unlock;}
    if(pointer(r->scene_owner))for(unsigned i=0;i<count;++i){
        uint64_t p=((const uint64_t*)entries)[i];
        // Only native live registry entries are followed. Never dereference
        // the hook argument or TLS viewport merely because it looks like a VA.
        if(!pointer(p)||*(const uint64_t*)p!=0xa5bab80ull)continue;
        if(*(const uint64_t*)(p+0x758)!=r->scene_owner)continue;
        ++r->candidates;r->primary=p;
    }
    if(!r->candidates){r->status|=G6X_NO_PRIMARY;goto unlock;}
    if(r->candidates!=1){r->primary=0;r->status|=G6X_MULTIPLE;goto unlock;}
    if(kind!=G6X_GRAPH&&argument!=r->primary){r->status|=G6X_WRONG_ARGUMENT;goto unlock;}
    r->owner=*(const uint64_t*)(r->primary+0x758);
    copy(&r->primary_flags,(const void*)(r->primary+0x750),4);
    if(viewport(&r->source,r->primary+0x20))r->status|=G6X_SOURCE_STABLE;
    if(viewport(&r->render,r->primary+0x770))r->status|=G6X_RENDER_STABLE;
    if(*(const uint64_t*)r->primary!=0xa5bab80ull||*(const uint64_t*)(r->primary+0x758)!=r->owner)r->status|=G6X_OWNER_CHANGED;
unlock:
    __atomic_store_n(&S->camera_lock,0,__ATOMIC_RELEASE);
done:
#ifdef G6_HISTORY_NATIVE
    g6n_hist_context(r);
#endif
    __atomic_store_n(&r->sequence,sequence,__ATOMIC_RELEASE);
    __atomic_store_n(&h->next,sequence,__ATOMIC_RELEASE);
    __atomic_store_n(&h->lock,0,__ATOMIC_RELEASE);
}
