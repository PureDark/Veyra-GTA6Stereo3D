#ifndef G6_GI_PROBE_SCOPE_H
#define G6_GI_PROBE_SCOPE_H
#include "gi_probe_cold.h"
#include "motion_upload.h"
enum {G6PQ_SCRATCH_BYTES=2*G6PC_SCRATCH_BYTES};
struct g6pq_state {struct g6pc_state normal,cold;uint32_t ready,reserved;};
struct g6pq_scope {
    void* context;
    uint64_t original,owned;
    uint32_t active,cold;
    struct g6mu_scope upload;
};
struct g6pq_arguments {
    uint64_t normal_program,cold_program;
    const void* source_cb; /* Verified current generation's 544B CPU payload. */
    uint64_t tag,expected_generation;
    uint16_t handle;
    uint8_t reserved[6];
    struct g6mu_native native;
};
/* Build once, same recorder thread, before either clone is published. Normal
   checks GI CB+20 and optional appended GPU tag; forced-cold never consults
   that potentially stale CB. Scratch is immutable while GPU-referenced. */
int g6pq_prepare(struct g6pq_state*,uint64_t scratch,uint64_t original_program);
uint64_t g6pq_program(const struct g6pq_state*,uint64_t original_program,int force_cold);
unsigned g6pq_normal_code_bytes(void);
/* Stack scope must be zeroed. normal_program=0 forces cold with no CB upload.
   Otherwise upload an immutable560B copy: original544B + tag + expected64.
   tag=expected=0 disables GPU gating for native same-eye-camera mode. Failed
   normal upload/validation automatically falls back to the cold clone. The
   caller MUST make source CB+20 zero if CPU history is unavailable; a matching
   GPU tag must attest this frame's output and the required raw source pair.
   Successful begin must always be paired with end after original D20B80. */
int g6pq_begin(struct g6pq_scope*,void* context,const struct g6pq_arguments*);
int g6pq_end(struct g6pq_scope*);
/* Host-owned callback may record stage0, select clones and call g6pq_begin.
   Leave the zero scope inactive when no intervention is intended. */
void g6n_motion_probe_begin(void* context,struct g6pq_scope* scope);
void g6n_motion_probe_hook(void);
#endif
