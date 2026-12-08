#ifndef G6_MOTION_DISPATCH_H
#define G6_MOTION_DISPATCH_H
#include <stdint.h>

enum {
    G6MD_WORDS=25,
    G6MD_LAST_PROGRAM=0x18,
    G6MD_COMPUTE_DIRTY=0x123b8,
    G6MD_USER_DIRTY=0x1e728
};

/* Build one 8x8x1 Wave64 dispatch for the native graphics DCB. No commands
   are written on invalid inputs or insufficient capacity. The caller owns
   reserve/publication, immutable root lifetime and GPU memory barriers.
   A composite capture/barrier/compose/barrier may use one native reserve.
   shader is 256-byte aligned; the immutable 480-byte root is 16-byte aligned.
   This only changes compute program registers and s0/s1, not CU masks or
   global compute limits. x/y are threadgroup counts; z is always one. */
unsigned g6md_commands(uint32_t* out,unsigned capacity,uint64_t shader,
                       uint64_t root,uint32_t x,uint32_t y);

/* Call after publishing any commands from g6md_commands, before the owning
   recorder resumes native work. Mirrors the native temporary-compute path
   66ACE1 / 66AD6D..7E. It preserves desired program, bindings and graphics
   state, and invalidates actual compute program + stage0 user SGPR cache.
   Same-context calls must be serialized by the native recorder contract. */
void g6md_invalidate(void* context);
#endif
