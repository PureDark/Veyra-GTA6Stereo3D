#ifndef DIBR_QUERY_TIMING_H
#define DIBR_QUERY_TIMING_H
#include <stddef.h>
#include <stdint.h>

/* Single CPU recorder, one graphics queue, one private CPU/GPU-coherent
 * readback allocation. Write no commands directly into a live command buffer:
 * the caller appends verified packets through its own recording interface. */
enum { QT_STRIDE=64, QT_BEGIN_WORDS=6, QT_END_WORDS=16 };
enum qt_result { QT_INVALID=-1, QT_NOT_READY=0, QT_OK=1 };
struct qt_slot { uint64_t generation, render_id; unsigned state, enabled; };
struct qt_pool {
    struct qt_slot *slots;
    volatile const uint64_t *mapped;
    uint64_t gpu_base, generation;
    uint32_t count, cursor;
};
struct qt_handle { uint64_t generation; uint32_t slot; };
struct qt_sample { uint64_t render_id, begin_ticks, end_ticks; unsigned enabled; };

/* The caller owns and zeroes a fresh readback allocation before any submission.
 * Reinitialisation requires all prior users to be idle; coherent==1 certifies
 * that GPU timestamp and ticket writes reach the CPU through this mapping. */
int qt_init(struct qt_pool *, struct qt_slot *, uint32_t count, uint64_t gpu_base,
            volatile const uint64_t *cpu_base, size_t bytes, int coherent);
int qt_reserve(struct qt_pool *, uint64_t render_id, unsigned enabled, struct qt_handle *);
int qt_begin(struct qt_pool *, struct qt_handle, uint32_t *out, size_t capacity_words);
int qt_end(struct qt_pool *, struct qt_handle, uint32_t *out, size_t capacity_words);
/* Only cancel commands that have not been submitted to any queue; discard
 * their command buffer before returning its telemetry slot to the pool. */
int qt_cancel(struct qt_pool *, struct qt_handle);
int qt_submitted(struct qt_pool *, struct qt_handle);
int qt_collect(struct qt_pool *, struct qt_handle, struct qt_sample *);
#endif
