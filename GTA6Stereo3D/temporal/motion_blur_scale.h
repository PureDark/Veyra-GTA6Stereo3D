#pragma once
#include <stdint.h>
#define G6MB_ABI __attribute__((sysv_abi))
/* Parent must freeze these facts for the actual primary postfx graph.
   enabled means complete two-tick same-eye motion is used by this consumer. */
struct g6mb_identity {
    uint64_t generation,epoch,reset_event;
    uint32_t enabled,reserved;
};
struct g6mb_state {
    uint32_t lock,valid;
    struct g6mb_identity current;
    float timestep,factor;
};
/* One record per generation. No waits, allocations or per-object work.
   Invalid/noncontiguous history returns native strength (factor 1). */
float G6MB_ABI g6mb_factor(struct g6mb_state*,const struct g6mb_identity*,float timestep);
/* Required parent callback: validate primary graph/view/epoch and actual
   motion path before returning 1. No global mutable timer is read here. */
int G6MB_ABI g6n_motion_blur_context(unsigned site,const void* postfx,struct g6mb_identity*);
void G6MB_ABI g6n_motion_blur_apply(unsigned site,const void* postfx,float* strength);
extern struct g6mb_state g6n_motion_blur_storage;
