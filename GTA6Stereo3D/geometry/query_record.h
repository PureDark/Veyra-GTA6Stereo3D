#pragma once
#include "query_abi.h"
#include "query_timing.h"
#include "history_gpu_sync.h"
enum {G6BQ_POOL_BYTES=0x100000,G6BQ_BANK_BASE=0x10000,G6BQ_BANK_STRIDE=0x40000,
      G6BQ_RAYS_OFFSET=0x1000,G6BQ_HITS_OFFSET=0x4000,G6BQ_STACKS_OFFSET=0x14000,
      G6BQ_TIMING_OFFSET=0x90000,G6BQ_FENCE_OFFSET=0x90100};
enum {G6BQ_FREE=0,G6BQ_SUBMITTED=1,G6BQ_READY=2,G6BQ_BROKEN=3};
struct g6bq_bank {
    struct qt_pool timing;struct qt_slot timing_slot;struct qt_handle handle;
    struct qt_sample sample;uint32_t phase,count;uint64_t frame;
};
struct g6bq_pool {
    uint64_t gpu;uint32_t initialized,ticket;struct g6bq_bank bank[2];
};
/* Fresh, private, CPU/GPU coherent region only. Initialization happens before
 * any query submission, never while a bank is in flight. No heap allocation. */
int g6bq_initialize(struct g6bq_pool*,uint64_t gpu,uint64_t bytes);
/* Caller serializes recorder/poll/release, validates native shader/scene lifetime
 * and invokes after the native BVH consumer in the SAME graphics DCB. */
int g6bq_record(struct g6bq_pool*,void* ctx,g6sync_reserve_fn,
               uint64_t scene,const uint32_t filter[4],
               const struct g6bq_ray*,uint32_t count,uint64_t frame,unsigned enabled);
int g6bq_poll(struct g6bq_pool*,unsigned bank);
int g6bq_release(struct g6bq_pool*,unsigned bank,uint64_t frame);
