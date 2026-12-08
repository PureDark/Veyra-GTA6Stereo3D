#ifndef G6_GI_PROBE_COLD_H
#define G6_GI_PROBE_COLD_H
#include <stdint.h>
enum {G6PC_SCRATCH_BYTES=0x8000};
struct g6pc_state {uint64_t original,owned;uint32_t ready,rejected;};
/* Only captured PS5 GI28. Build once before publication into an immutable
   256-byte-aligned GPU-readable block. No allocations or GPU synchronization
   are performed here. Caller owns block lifetime, program binding/restore,
   and native cache invalidation around dispatch. A different program after
   ready is rejected rather than overwriting a potentially in-flight clone.
   The clone tests native GI CB +0x20; cold sets only local previous UV=(2,2),
   exercising all four original bounds rejects. Global MV remains untouched. */
int g6pc_prepare(struct g6pc_state* state,uint64_t scratch,uint64_t original_program);
uint64_t g6pc_program(const struct g6pc_state* state,uint64_t original_program);
#endif
