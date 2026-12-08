#ifndef G6_HISTORY_GPU_SYNC_H
#define G6_HISTORY_GPU_SYNC_H
#include <stdint.h>

enum {
    G6SYNC_DRAW_BUFFER=0x12610,
    G6SYNC_RESERVE_FROM_LINK=0xa550,
    G6SYNC_BARRIER_WORDS=23,
    G6SYNC_WAIT_WORDS=15
};
/* Captured AGC reserve-NOP entry, 80058e640, relative to link 800598b90.
   The loader must verify these bytes and executable mapping before publishing
   the callback. Runtime code need not read potentially execute-only pages. */
#define G6SYNC_RESERVE_PREFIX "\x85\xf6\x0f\x84\x9b\x00\x00\x00\x55\x48\x89\xe5\x41\x57\x41\x56\x53\x50\x48\x8b\x4f\x10\x48\x8b\x57\x18\x8b\x47\x30\x45\x31\xc0"
typedef uint32_t* (__attribute__((sysv_abi))*g6sync_reserve_fn)(void* draw_buffer,uint32_t dwords);

/* context is the native rendering context (TLS[-28]), NOT the TAA2 object.
   Only the owning recorder thread may call these, before native linking or
   submission. The native reserve callback handles rollover/overflow; this
   module never edits its cursor, guessed layout, or an already submitted IB.

   fence must be dedicated, zero-initialized, GPU-visible and 8-byte aligned.
   ticket must be nonzero. Use separate producer/reader fences, with signals
   ordered monotonically per fence. Waits compare unsigned >=, so a newer
   completed ticket also satisfies an older dependency. This does not protect
   snapshot contents: record the reader completion dependency before reusing
   its slot. Do not wrap/reuse tickets while commands remain in flight.

   Success means commands were RECORDED, not that GPU work completed. Publish
   snapshot metadata only after the producer barrier records successfully.
   A failed consumer wait must prevent the dependent dispatch. If a reader
   completion barrier fails after dispatch, pin the slot until a native GPU
   completion is known; do not silently reuse the snapshot allocation. */
int g6sync_barrier(void* context,uint64_t fence,uint32_t ticket,g6sync_reserve_fn reserve);
int g6sync_wait(void* context,uint64_t fence,uint32_t ticket,g6sync_reserve_fn reserve);
/* Packet-only forms for an all-or-nothing multi-dispatch reservation. */
unsigned g6sync_wait_commands(uint32_t* out,unsigned capacity,uint64_t fence,uint32_t ticket);
unsigned g6sync_barrier_commands(uint32_t* out,unsigned capacity,uint64_t fence,uint32_t ticket);
#endif
