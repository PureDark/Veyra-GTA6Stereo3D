#include "native.h"
#ifdef G6_HISTORY_NATIVE
#include "history_native.h"
#endif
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
void g6n_history_event(unsigned kind){
#ifdef G6_HISTORY_NATIVE
    g6n_hist_event(kind);
#endif
    // No debugger, allocation, file IO, waits, or game writes. Observations
    // can be dropped on contention rather than serializing engine jobs.
    if(!C->history_observe||!S->ready||!C->armed)return;
    struct g6h_observer* h=&S->history_observer;
    if(__atomic_exchange_n(&h->lock,1,__ATOMIC_ACQUIRE)){
        __atomic_add_fetch(&h->dropped,1,__ATOMIC_RELAXED);return;
    }
    uint64_t sequence=h->next+1;
    struct g6h_record* r=&h->records[(sequence-1)%G6H_COUNT];
    __atomic_store_n(&r->sequence,0,__ATOMIC_RELEASE);
    r->kind=kind;r->stamp=((uint64_t(*)(void))C->time)();
    uint64_t tls;__asm__ volatile("mov %%fs:0,%0":"=r"(tls));
    r->tls=tls;r->viewport=*(const uint64_t*)(tls-0x20);r->flags=*(const uint32_t*)(tls-0xf0);
    r->update_slot=*(const uint32_t*)0xeab6fe8ull;r->render_slot=*(const uint32_t*)0xeab6fecull;
    r->taa_frame=__atomic_load_n(&S->taa_count,__ATOMIC_ACQUIRE);
    r->scene_frame=0;r->eye=G6A_MONO;r->history=0;r->matched=0;
    for(unsigned i=0;i<4;++i)r->position[i]=0;
    const unsigned char* viewport=(const void*)r->viewport;
    if(r->viewport>=0x100000000ull&&r->viewport<0x4000000000ull&&!(r->viewport&15)){
        if(!__atomic_exchange_n(&S->camera_lock,1,__ATOMIC_ACQUIRE)){
            // An advance worker can have no gameplay viewport. Do not follow
            // an unrecognized TLS pointer just because it looks like a VA.
            int known=r->viewport==S->main_viewport||r->viewport==S->scene.owner+0x10;
            for(unsigned i=0;i<4;++i){
                const struct g6a_camera_state* v=&S->camera_views[i];
                if(v->viewport==r->viewport)known=1;
                if(v->active&&v->eye<2&&v->viewport==r->viewport&&equal(v->eyes[v->eye].view,viewport+0x40,64)){
                    r->scene_frame=v->frame;r->eye=v->eye;r->history=v->history;r->matched=i+1;break;
                }
            }
            if(known)copy(r->position,viewport+0xf0,16);
            __atomic_store_n(&S->camera_lock,0,__ATOMIC_RELEASE);
        }
    }
    copy(r->sr_index,(const void*)0xb7f3e60ull,16);
    r->sr_frame=*(const uint32_t*)0xb7f3e70ull;r->gi_frame=*(const uint32_t*)0xb7efe58ull;
    r->gi_index=*(const uint32_t*)0xb7efe5cull;
    copy(r->sr_previous,(const void*)(0xb7f4770ull+0xf0),16);
    copy(r->gi_previous,(const void*)0xb7f0510ull,48);
    copy(r->sr_resource,(const void*)0xb7f45e0ull,16);
    copy(r->gi_resource,(const void*)0xb7eff90ull,16);
    __atomic_store_n(&r->sequence,sequence,__ATOMIC_RELEASE);
    __atomic_store_n(&h->next,sequence,__ATOMIC_RELEASE);
    __atomic_store_n(&h->lock,0,__ATOMIC_RELEASE);
}
