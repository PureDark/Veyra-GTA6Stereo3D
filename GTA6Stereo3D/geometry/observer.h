#pragma once
#include <stdint.h>
#include "history_cb_binding.h"
enum { G6BVH_IDLE=0, G6BVH_ARMED=1, G6BVH_WRITING=2, G6BVH_READY=3, G6BVH_REJECTED=4, G6BVH_SLOTS=8 };
struct g6bvh_observer {
    uint32_t phase, requested_count;
    uint16_t requested_slots[G6BVH_SLOTS];
    uint32_t version, captured_count;
    /* generation is a raw history observation. Mono can report zero or stale
       history here; it does not establish a frame-matched geometry identity. */
    uint64_t context, program, viewport, generation, dirty;
    uint64_t generic_scene_pointers[2]; /* Context slots 795 and 685, GI59 local bindings. */
    uint64_t pointers[G6CB_SLOT_COUNT];
    uint16_t lengths[G6CB_SLOT_COUNT];
    uint8_t descriptors[G6BVH_SLOTS][G6CB_DESCRIPTOR_BYTES];
    uint16_t generic_scene_lengths[2];
};
extern __attribute__((visibility("hidden"))) struct g6bvh_observer g6n_bvh_observer;
/* The caller owns context. The controller may write requests only in IDLE,
   then publish ARMED. It reads payload only after observing READY with an
   acquire operation, and must return to IDLE before publishing another request. */
__attribute__((visibility("hidden"))) void g6bvh_observe(void* context, uint64_t generation, uint64_t viewport);
