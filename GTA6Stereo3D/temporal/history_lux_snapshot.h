#pragma once
#include <stddef.h>
#include "motion_upload.h"
#include "history_gpu_sync.h"

/* A same-graphics-queue copy after this eye's GI/SR readers, before native
   postfx updates the opposite Lux slot. No CPU access to GPU scalar values.
   Source is 16 bytes; destination is a 64-byte slot whose first 24 bytes are
   {coefficients[16], generation64}. Keep both alive through GPU completion.
   fence must not overlap those bytes. Reserve two monotonically increasing
   tickets: ticket for the pre-copy barrier, ticket+1 for copy completion. */
struct g6ls_arguments {
    void* context;
    uint64_t shader,source,destination,generation,fence;
    uint32_t ticket;
    uint16_t handle;
};
struct g6ls_root {
    uint64_t source,destination,generation,reserved[57];
};
_Static_assert(offsetof(struct g6ls_root,destination)==8,"Lux destination ABI");
_Static_assert(offsetof(struct g6ls_root,generation)==16,"Lux generation ABI");
_Static_assert(sizeof(struct g6ls_root)==480,"immutable Lux upload ABI");
/* Success means commands were recorded, not that GPU copy has completed.
   The caller publishes this generation only after success, and consumers
   must acquire completion and check the GPU generation before using it. */
int g6ls_record(const struct g6ls_arguments*,const struct g6mu_native*,g6sync_reserve_fn);
