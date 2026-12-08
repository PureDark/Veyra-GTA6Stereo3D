#pragma once
#include "motion_field.h"
#include "motion_upload.h"
#include "history_gpu_sync.h"
struct g6mr_fence { uint64_t address;uint32_t ticket; };
enum { G6MR_COMPOSE=0,G6MR_RESTORE=1,G6MR_MAX_WAIT=4 };
struct g6mr_arguments {
    void* context;
    uint64_t shader;
    uint16_t handle;
    unsigned operation,wait_count;
    struct g6mr_fence waits[G6MR_MAX_WAIT],scratch,complete;
    const struct g6mf_root* root;
};
/* Caller owns the native recording context. The caller must establish the
   native RT/DB -> SRV/UAV transition before this function; the barriers here
   cover the private compute stores and immutable snapshot dependencies.
   Returns 1 only after one reservation contains every command. There is no
   partial capture/compose or CPU wait. Native upload can roll its own arena.
   Scratch and completion are distinct initialized GPU fence locations. */
int g6mr_record(const struct g6mr_arguments*,const struct g6mu_native*,g6sync_reserve_fn);
