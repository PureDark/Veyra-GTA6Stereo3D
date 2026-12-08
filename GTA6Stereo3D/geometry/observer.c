#include "observer.h"
__attribute__((section(".g6_bvh_observer"),visibility("hidden")))
struct g6bvh_observer g6n_bvh_observer={.version=1};
static void copy(void* dest,const void* src,unsigned size){
    unsigned char* d=dest;const unsigned char* s=src;
    while(size--)*d++=*s++;
}
void g6bvh_observe(void* context,uint64_t generation,uint64_t viewport){
    struct g6bvh_observer* state=&g6n_bvh_observer;
    unsigned expected=G6BVH_ARMED;
    if(!__atomic_compare_exchange_n(&state->phase,&expected,G6BVH_WRITING,0,
                                   __ATOMIC_ACQUIRE,__ATOMIC_RELAXED))return;
    unsigned count=state->requested_count;
    if(!context||count>G6BVH_SLOTS)goto rejected;
    for(unsigned i=0;i<count;i++)if(state->requested_slots[i]>=G6CB_SLOT_COUNT)goto rejected;
    const unsigned char* bytes=context;
    state->version=1;state->captured_count=count;
    state->context=(uint64_t)(uintptr_t)context;
    state->viewport=viewport;state->generation=generation;
    copy(&state->program,bytes+0x10,sizeof(state->program));
    copy(&state->dirty,bytes+G6CB_DIRTY,sizeof(state->dirty));
    copy(&state->generic_scene_pointers[0],bytes+0x40+795*8,8);
    copy(&state->generic_scene_pointers[1],bytes+0x40+685*8,8);
    copy(&state->generic_scene_lengths[0],bytes+0x6200+795*2,2);
    copy(&state->generic_scene_lengths[1],bytes+0x6200+685*2,2);
    copy(state->pointers,bytes+G6CB_POINTERS,sizeof(state->pointers));
    copy(state->lengths,bytes+G6CB_LENGTHS,sizeof(state->lengths));
    for(unsigned i=0;i<count;i++)
        copy(state->descriptors[i],bytes+G6CB_DESCRIPTORS+
             state->requested_slots[i]*G6CB_DESCRIPTOR_BYTES,G6CB_DESCRIPTOR_BYTES);
    __atomic_store_n(&state->phase,G6BVH_READY,__ATOMIC_RELEASE);
    return;
rejected:
    __atomic_store_n(&state->phase,G6BVH_REJECTED,__ATOMIC_RELEASE);
}
