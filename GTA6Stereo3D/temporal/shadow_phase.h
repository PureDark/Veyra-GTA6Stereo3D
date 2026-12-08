#ifndef G6_SHADOW_PHASE_H
#define G6_SHADOW_PHASE_H
#include <stdint.h>
enum {G6SP_COUNT=3,G6SP_POOL_OFFSET=0x120000,G6SP_POOL_BYTES=0x10000};
struct g6sp_program {uint64_t slot,original,owned;};
struct g6sp_state {
    struct g6sp_program program[G6SP_COUNT];
    uint64_t selections,restores;
    uint32_t ready,selected,rejected,used_bytes;
};
/* Joined CPU graph boundary only. Code/metadata are immutable once published;
   queued native commands retain their private program and upload references.
   All three current-depth selectors change together, or none are published. */
int g6sp_prepare(struct g6sp_state*,const uint64_t slots[G6SP_COUNT],uint64_t pool);
int g6sp_select(struct g6sp_state*);
int g6sp_restore(struct g6sp_state*);
#endif
