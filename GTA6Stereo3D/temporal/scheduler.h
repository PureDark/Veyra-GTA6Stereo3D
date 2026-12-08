#pragma once
#include <stdint.h>
// Single-owner state machine. Hooks enqueue events; the pacing owner calls these
// functions. No allocation, sleeps, guessed addresses or console I/O here.
enum g6t_phase { G6T_FREE, G6T_WRITING, G6T_READY, G6T_QUEUED, G6T_DISPLAYED, G6T_RESERVED };
struct g6t_slot {
    uint32_t phase, pair, color_index, send_data;
    uint64_t fence, color_arg, submit_count, data_arg;
};
struct g6t_scheduler {
    struct g6t_slot slots[2];
    uint32_t enabled,next_pair;
    uint64_t epoch;
};
struct g6t_flip { uint64_t count,arg;uint32_t current,queued,pending; };
void g6t_init(struct g6t_scheduler*,uint32_t first_pair);
void g6t_enable(struct g6t_scheduler*,int enabled);
int g6t_begin(struct g6t_scheduler*,uint32_t color_index,uint64_t color_arg,uint64_t gpu_fence);
void g6t_complete(struct g6t_scheduler*,uint64_t completed_fence);
// Returns buffer slot 0/1 to enqueue at VideoOut index 2/3, or -1. Does not
// pretend submission succeeded; g6t_submitted must receive the actual result.
int g6t_poll(struct g6t_scheduler*,struct g6t_flip);
void g6t_submitted(struct g6t_scheduler*,unsigned slot,struct g6t_flip,int result);
