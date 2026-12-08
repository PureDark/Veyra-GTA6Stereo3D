#include "query_native.h"
#include "native.h"
#include "camera.h"
#include "query_identity.h"
#include "query_memory.h"
#ifndef G6N_BVH_GPU_OFFSET
#error "Unified build must append a dedicated BVH GPU region; never reuse old history storage"
#endif
extern struct g6n_config g6n_configuration;
extern struct g6n_state g6n_storage;
#define C (&g6n_configuration)
#define S (&g6n_storage)
__attribute__((section(".g6_bvh_query"),visibility("hidden")))
struct g6bq_control g6n_bvh_query={.version=2,.scene_slot=685,.eye_offsets={-.032f,.032f},.convergence=3,.tmax=150};
struct g6bq_taa {uint64_t graph,viewport;uint32_t camera[256];};
struct g6bq_private {uint32_t lock,bank;uint64_t graph;struct g6bq_pool pool;struct g6bq_taa taa[2];};
__attribute__((section(".g6_bvh_query"),visibility("hidden")))
static struct g6bq_private g6n_bvh_query_private;
#define state g6n_bvh_query_private
#define Q (&g6n_bvh_query)
static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
#ifdef G6BQ_TEST_TLS
extern uint64_t g6bq_test_tls(void);
static uint64_t tls(void){return g6bq_test_tls();}
#else
static uint64_t tls(void){uint64_t t;__asm__ volatile("mov %%fs:0,%0":"=r"(t));return t;}
#endif
static uint64_t fnv(const void* p,unsigned n){const unsigned char* b=p;uint64_t h=14695981039346656037ull;while(n--){h^=*b++;h*=1099511628211ull;}return h;}
static int finite(float f){uint32_t u;memcpy(&u,&f,4);return (u&0x7f800000u)!=0x7f800000u;}
static void reject(unsigned reason){Q->error=reason;__atomic_store_n(&Q->phase,G6BQ_REJECTED,__ATOMIC_RELEASE);}
void g6n_bvh_graph(void){__atomic_add_fetch(&state.graph,1,__ATOMIC_RELAXED);}
static unsigned selected(void* ctx){
    uint64_t material=*(const uint64_t*)0xb7f0430ull;
    if(!ptr(material)||*(const uint8_t*)0xb7f0438ull!=1)return 0;
    uint64_t programs=*(const uint64_t*)(material+0xc60),techniques=*(const uint64_t*)(material+0xc68),passes=*(const uint64_t*)(material+0xc70);
    if(!ptr(programs)||!ptr(techniques)||!ptr(passes))return 0;
    unsigned first=(*(const uint32_t*)(techniques+4)>>15)&511;
    uint64_t record=*(const uint64_t*)((unsigned char*)ctx+0x12198),program=*(const uint64_t*)((unsigned char*)ctx+0x10);
    for(unsigned pass=37;pass<=42;++pass)if(record==passes+24*(first+pass)){
        unsigned index=*(const uint8_t*)(record+5);
        if(*(const uint64_t*)(programs+index*8)!=program)return 0;
        return pass;
    }
    return 0;
}
static int consumes(unsigned slot,unsigned pass){
    return slot==795?(pass==38||pass==40):
        slot==685?(pass>=37&&pass<=40):0;
}
static unsigned code_size(unsigned pass){
    switch(pass){case 37:return G6BQ_GI37_BYTES;case 38:return G6BQ_GI38_BYTES;
        case 39:return G6BQ_GI39_BYTES;case 40:return G6BQ_GI40_BYTES;default:return 0;}
}
static uint64_t code_identity(unsigned pass){
    switch(pass){case 37:return G6BQ_GI37_FNV;case 38:return G6BQ_GI38_FNV;
        case 39:return G6BQ_GI39_FNV;case 40:return G6BQ_GI40_FNV;default:return 0;}
}
static int descriptor(void* ctx,unsigned slot,uint32_t out[4]){
    const unsigned char* c=ctx;
    if(*(const uint16_t*)(c+0x6200+slot*2))return 0;
    uint64_t object=*(const uint64_t*)(c+0x40+slot*8);if(!ptr(object))return 0;
    uint64_t at=*(const uint64_t*)(object+0x18);if(!ptr(at))return 0;
    memcpy(out,(void*)at,16);return 1;
}
static int dispatched(void* ctx,unsigned route,uint64_t before){
    const unsigned char* c=ctx;
    if(route>1||!before||!(*(const uint32_t*)(c+0x1e6a0)&1))return 0;
    uint64_t after=*(const uint64_t*)(c+0x12620),end=*(const uint64_t*)(c+0x12628);
    if(after==before||after<0x100000020ull||after>=0x4000000000ull||(after&3)||after>end)return 0;
    const uint32_t* tail=(const void*)(uintptr_t)after;
    if(!route)return tail[-5]==0xc0031500&&tail[-4]&&tail[-3]&&tail[-2]&&(tail[-1]&1);
    /* A recorded ME indirect command does not certify nonzero GPU dimensions. */
    return tail[-3]==0xc0011600&&(tail[-1]&1);
}
static int rays(void){
    const float* v=(const void*)Q->query_camera;
    const float* proj=v+32;const float* inverse=v+48;
    if(!Q->count||Q->count>G6BQ_MAX_RAYS||!finite(Q->convergence)||Q->convergence<=0||
       !finite(Q->tmax)||Q->tmax<=0)return 0;
    for(unsigned j=0;j<Q->count;++j){
        struct g6bq_ray* r=&Q->rays[j];
        if(r->pixel>=1920*1080||r->eye>1||!finite(r->tmin)||r->tmin<0||r->tmin>=Q->tmax)return 0;
        float offset=Q->eye_offsets[r->eye];if(!finite(offset)||offset < -.5f||offset>.5f)return 0;
        float x=((float)(r->pixel%1920)+.5f)*(2.f/1920.f)-1.f;
        float y=1.f-((float)(r->pixel/1920)+.5f)*(2.f/1080.f);
        float dx=(x+proj[8])/proj[0]-offset/Q->convergence,dy=(y+proj[9])/proj[5];
        float len=0;
        for(unsigned k=0;k<3;++k){
            /* Native GI traversal uses camera-relative scene coordinates.
               Keep orientation and eye displacement, not absolute translation.
               Control version 2 distinguishes this from old absolute rays. */
            r->origin[k]=offset*inverse[k];
            r->direction[k]=dx*inverse[k]+dy*inverse[4+k]-inverse[8+k];
            len+=r->direction[k]*r->direction[k];
        }
        if(!finite(len)||len<=0)return 0;
        len=__builtin_sqrtf(len);
        for(unsigned k=0;k<3;++k){r->direction[k]/=len;if(!finite(r->origin[k])||!finite(r->direction[k]))return 0;}
        r->tmax=Q->tmax;
    }
    return 1;
}
void g6n_bvh_taa(uint64_t viewport,const uint32_t camera[256]){
    unsigned phase=__atomic_load_n(&Q->phase,__ATOMIC_ACQUIRE);
    if((phase!=G6BQ_ARMED&&phase!=G6BQ_RECORDING&&phase!=G6BQ_INFLIGHT)||!camera||
       __atomic_exchange_n(&state.lock,1,__ATOMIC_ACQUIRE))return;
    phase=__atomic_load_n(&Q->phase,__ATOMIC_ACQUIRE);
    if(phase!=G6BQ_ARMED&&phase!=G6BQ_RECORDING&&phase!=G6BQ_INFLIGHT){
        __atomic_store_n(&state.lock,0,__ATOMIC_RELEASE);return;
    }
    uint64_t graph=__atomic_load_n(&state.graph,__ATOMIC_RELAXED);
    struct g6bq_taa* last=&state.taa[graph&1];last->graph=graph;last->viewport=viewport;
    memcpy(last->camera,camera,1024);
    /* GI and TAA use distinct viewport copies. Pair the exact 48 matrix
       words within the same graph, not the address of their owning copies. */
    if(phase==G6BQ_INFLIGHT&&Q->graph==graph&&
       (camera[2]&33)==33&&!memcmp(camera+16,Q->query_camera+16,192)&&!Q->render){
        memcpy(Q->matched_camera,camera,1024);Q->render=g6a_u64(camera+G6A_RENDER);
    }
    __atomic_store_n(&state.lock,0,__ATOMIC_RELEASE);
}
void g6n_bvh_after_consumer(void* ctx,unsigned route,uint64_t before){
    unsigned phase=__atomic_load_n(&Q->phase,__ATOMIC_ACQUIRE);
    if(phase!=G6BQ_ARMED&&phase!=G6BQ_INFLIGHT)return;
    if(__atomic_exchange_n(&state.lock,1,__ATOMIC_ACQUIRE))return;
    phase=__atomic_load_n(&Q->phase,__ATOMIC_ACQUIRE);
    if(phase!=G6BQ_ARMED&&phase!=G6BQ_INFLIGHT)goto done;
    ++Q->seen_callbacks;Q->seen_graphs=__atomic_load_n(&state.graph,__ATOMIC_RELAXED);
    if(phase==G6BQ_INFLIGHT){
        int ready=g6bq_poll(&state.pool,state.bank);
        if(ready<0)reject(G6BQ_GPU_ERROR);
        else if(ready&&Q->render){Q->timing=state.pool.bank[state.bank].sample;__atomic_store_n(&Q->phase,G6BQ_CAPTURE_READY,__ATOMIC_RELEASE);}
        else if(ready&&Q->seen_graphs>Q->graph+2)reject(G6BQ_CAMERA_UNMATCHED);
        goto done;
    }
    if(!ctx||Q->mode>G6BQ_QUERY_OFF||(Q->scene_slot!=685&&Q->scene_slot!=795)){
        reject(G6BQ_BAD_RESOURCE);goto done;
    }
    unsigned pass=selected(ctx);
    if(Q->mode!=G6BQ_METADATA&&!consumes(Q->scene_slot,pass))goto done;
    unsigned recorded=(unsigned)dispatched(ctx,route,before);
    if(Q->mode!=G6BQ_METADATA&&!recorded)goto done;
    /* Reclaim only the previous request's completed bank; controller must have
       copied it before arming the next request. Inflight banks are untouched. */
    for(unsigned i=0;i<2;++i)if(state.pool.bank[i].phase==G6BQ_READY)
        g6bq_release(&state.pool,i,state.pool.bank[i].frame);
    __atomic_store_n(&Q->phase,G6BQ_RECORDING,__ATOMIC_RELEASE);Q->error=0;Q->render=0;Q->route=route;
    Q->native_dispatch_recorded=recorded;
    Q->captured_request=Q->request;Q->root_gpu=Q->hits_gpu=Q->rays_gpu=Q->code_hash=0;
    memset(Q->matched_camera,0,sizeof(Q->matched_camera));memset(&Q->timing,0,sizeof(Q->timing));
    memset(Q->query_camera,0,sizeof(Q->query_camera));memset(Q->scene_descriptor,0,sizeof(Q->scene_descriptor));
    memset(Q->filter_descriptor,0,sizeof(Q->filter_descriptor));Q->scene=Q->filter=0;
    Q->context=(uint64_t)(uintptr_t)ctx;Q->viewport=*(const uint64_t*)(tls()-0x20);
    Q->graph=Q->seen_graphs;Q->selected_pass=pass;
    if(!S->ready||!S->gpu[0]||!C->armed||!ctx||!Q->graph||!C->history_reserve||!ptr(Q->viewport)){
        reject(G6BQ_NOT_READY);goto done;
    }
    if(!descriptor(ctx,Q->scene_slot==685?685:795,Q->scene_descriptor)||!descriptor(ctx,89,Q->filter_descriptor)){
        reject(G6BQ_BAD_RESOURCE);goto done;
    }
    memcpy(&Q->scene,Q->scene_descriptor,8);
    Q->filter=Q->filter_descriptor[0]|((uint64_t)(Q->filter_descriptor[1]&0xffff)<<32);
    uint32_t dims[4]={1920,1080,1920,1080},previous[256]={0};
    if(!g6t_camera_capture(Q->query_camera,(const void*)(uintptr_t)Q->viewport,previous,dims,Q->graph,0)){
        reject(G6BQ_BAD_CAMERA);goto done;
    }
    if(Q->mode==G6BQ_METADATA){__atomic_store_n(&Q->phase,G6BQ_CAPTURE_READY,__ATOMIC_RELEASE);goto done;}
    /* The selected shader must itself consume this root. Policy is explicitly
       GI59's opaque-geometry filter (identical for its 795 and 685 paths),
       rather than claiming all GI37/38 material policies are interchangeable. */
    if(Q->mode>G6BQ_QUERY_OFF||!consumes(Q->scene_slot,Q->selected_pass)){
        reject(G6BQ_WRONG_PASS);goto done;
    }
    uint64_t program=*(const uint64_t*)((unsigned char*)ctx+0x10);
    uint64_t wrapper=*(const uint64_t*)(program+0x100);if(!ptr(wrapper)){reject(G6BQ_WRONG_PASS);goto done;}
    uint64_t table=*(const uint64_t*)(wrapper+0x20);if(!ptr(table)){reject(G6BQ_WRONG_PASS);goto done;}
    const uint32_t* t=(const void*)(uintptr_t)table;
    uint64_t code=((uint64_t)t[1]<<8)|((uint64_t)t[3]<<40);
    unsigned code_bytes=code_size(Q->selected_pass);
    uint64_t code_hash=code_identity(Q->selected_pass);
    if(t[0]!=0x20c||t[2]!=0x20d||t[4]!=0x22a||(t[5]&0xffffff)!=code_bytes||!ptr(code)){
        reject(G6BQ_WRONG_PASS);goto done;
    }
    Q->code_hash=fnv((const void*)(uintptr_t)code,code_bytes);
    if(Q->code_hash!=code_hash){reject(G6BQ_WRONG_PASS);goto done;}
    uint64_t bindings=*(const uint64_t*)(program+0xd0);
    if(!ptr(bindings)){reject(G6BQ_BAD_RESOURCE);goto done;}
    uint32_t filter_word=*(const uint32_t*)(bindings+100);
    if((filter_word&0x7ff)!=89||((filter_word>>16)&0x3ff)*8!=0x130||!(filter_word&0x8000)){
        reject(G6BQ_BAD_RESOURCE);goto done;
    }
    if(!rays()){reject(G6BQ_BAD_CAMERA);goto done;}
    if(!state.pool.initialized&&!g6bq_initialize(&state.pool,S->gpu[0]+G6N_BVH_GPU_OFFSET,G6BQ_POOL_BYTES)){
        reject(G6BQ_NOT_READY);goto done;
    }
    int bank=g6bq_record(&state.pool,ctx,(g6sync_reserve_fn)C->history_reserve,Q->scene,
        Q->filter_descriptor,Q->rays,Q->count,Q->graph,Q->mode==G6BQ_QUERY_ON);
    if(bank<0){reject(G6BQ_RECORD_FAILED);goto done;}
    state.bank=(unsigned)bank;Q->root_gpu=state.pool.gpu+G6BQ_BANK_BASE+bank*G6BQ_BANK_STRIDE;
    Q->hits_gpu=Q->root_gpu+G6BQ_HITS_OFFSET;Q->rays_gpu=Q->root_gpu+G6BQ_RAYS_OFFSET;
    const struct g6bq_taa* last=&state.taa[Q->graph&1];
    if(last->graph==Q->graph&&(last->camera[2]&33)==33&&
       !memcmp(last->camera+16,Q->query_camera+16,192)){
        memcpy(Q->matched_camera,last->camera,1024);Q->render=g6a_u64(last->camera+G6A_RENDER);
    }
    __atomic_store_n(&Q->phase,G6BQ_INFLIGHT,__ATOMIC_RELEASE);
done:
    __atomic_store_n(&state.lock,0,__ATOMIC_RELEASE);
}
