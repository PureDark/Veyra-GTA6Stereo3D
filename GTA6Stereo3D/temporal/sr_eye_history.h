#pragma once
#include <stddef.h>
#include <stdint.h>

/* Native game calls are SysV, including in the Windows offline harness. */
#if defined(__x86_64__) && (defined(__clang__) || defined(__GNUC__))
#define G6SR_ABI __attribute__((sysv_abi))
#else
#define G6SR_ABI
#endif
#define G6SR_VIEWPORT_BYTES 0x730

struct g6sr_initial_data { const void *source; uint64_t bytes; void *external; };
struct g6sr_resources {
    void *aux[6], *aux_view[6];                /* b7f4460 / 4490; [0..1] null */
    void *special[6], *view[6], *second[6];    /* b7f4540 / 4570 / 45a0 */
    void *extra[2], *extra_view[2];            /* b7f45e0 / 45f0 */
    void *signal[2], *signal_view[2];          /* b7f4600 / 4610 */
};
struct g6sr_cpu {
    uint32_t index[4], count, weight;
    uint8_t enabled, valid, reserved[2];
    uint32_t parameters[4], cb_count, cb_weight;
    uint8_t previous[G6SR_VIEWPORT_BYTES];
};
struct g6sr_bindings {
    void **resources[9];
    uint32_t *index, *count, *weight, *parameters, *cb_count, *cb_weight;
    uint8_t *enabled, *valid, *previous;
    uint64_t *previous_guard;
};
struct g6sr_ops {
    void *(G6SR_ABI *texture)(uint32_t, void *, void *, const uint8_t *, const float *, const struct g6sr_initial_data *, uint32_t, void *);
    void *(G6SR_ABI *resource)(void *, const uint8_t *, uint32_t, uint32_t, const struct g6sr_initial_data *, uint32_t, uint32_t, const float *, const float *, void *);
    void *(G6SR_ABI *special)(void *, const uint8_t *, void *);
    void *(G6SR_ABI *view)(void *, const uint8_t *, void *);
    void *(G6SR_ABI *second)(void *, const uint8_t *, void *);
    void (G6SR_ABI *release_texture)(void *);
    void (G6SR_ABI *release_special)(void *);
    void (G6SR_ABI *release_view)(void *);
    void (G6SR_ABI *release_second)(void *);
    void (G6SR_ABI *release_resource)(void *);
    uint32_t (G6SR_ABI *linear_bytes)(const uint8_t *, uint32_t, uint32_t);
    int (G6SR_ABI *guard_acquire)(uint64_t *);
    void (G6SR_ABI *guard_release)(uint64_t *);
    void (G6SR_ABI *viewport_construct)(void *);
    /* CPU linear staging only. Caller supplies its existing allocator. */
    void *(*allocate)(void *user, size_t);
    void (*deallocate)(void *user, void *);
    void *user;
};
struct g6sr_bank {
    struct g6sr_resources resources;
    struct g6sr_cpu cpu;
    uint64_t generation;
    uint32_t ready, seed_previous;
};
struct g6sr_context {
    struct g6sr_ops ops;
    struct g6sr_bindings game;
    struct g6sr_bank bank[2];
    uint64_t epoch, generation;
    uint32_t attached, selected, in_frame, advanced;
    uint32_t original_defined, failed;
};
enum g6sr_result {
    G6SR_OK = 0, G6SR_BAD_ARGUMENT = -1, G6SR_BAD_RESOURCES = -2,
    G6SR_ALLOCATION_FAILED = -3, G6SR_BUSY = -4, G6SR_NOT_READY = -5,
    G6SR_IDENTITY_MISMATCH = -6, G6SR_RESOURCES_CHANGED = -7
};

/* These only fill local structs; they do not call the game. */
void g6sr_native_ops(struct g6sr_ops *ops);
void g6sr_native_bindings(struct g6sr_bindings *game);
int g6sr_initialize(struct g6sr_context *, const struct g6sr_ops *, const struct g6sr_bindings *);

/* Call after native allocator returns, in its quiescent lifecycle window.
 * Adopts the visible original bank and creates/zero-initializes only the other
 * bank. During resize the native allocator has already updated visible handles;
 * obsolete inactive handles are released first. Failure leaves visible handles
 * intact and disables eye selection. Never pass a CPU-only barrier as GPU idle.
 * original_defined is proof from the host that native warm-up has occurred; it
 * does NOT assert the contents merely because allocation succeeded. */
int g6sr_prepare(struct g6sr_context *, int original_defined);
int g6sr_mark_original_defined(struct g6sr_context *);

/* Called at a common SR/GI graph boundary with VERIFIED render identity, before
 * Advance. No allocation/free. Previous graph workers must have joined. */
int g6sr_select(struct g6sr_context *, uint32_t eye, uint64_t generation, uint64_t epoch);
/* After native Advance, before all CB/consumers. native_reset comes from the
 * common reset event, NOT from the history-valid bit which also gates passes. */
int g6sr_after_advance(struct g6sr_context *, int native_reset);
/* Before SR constants consumes previous, using its actual TLS current viewport.
 * Proper native guard protocol precedes cold-eye seed; no all-zero matrix. */
int g6sr_before_constants(struct g6sr_context *, const void *current_viewport);
/* At the joined CPU recording boundary. produced_history means the host proved
 * required native producers were recorded; return alone is not that proof and
 * is not a GPU fence. Preserve the native command-queue ordering across frames. */
int g6sr_finish(struct g6sr_context *, uint64_t generation, int produced_history);
void g6sr_reset(struct g6sr_context *, uint64_t epoch);
/* Joined CPU boundary: retain allocations, save/invalidate both eyes and restore
 * borrowed bank0 for normal mono rendering. No GPU idle is required. */
int g6sr_suspend(struct g6sr_context *, uint64_t epoch);
/* Transfer inactive-bank ownership at a joined CPU lifecycle boundary, without
 * freeing anything. The visible bank stays owned by the native allocator.
 * Caller retains ops and retired handles until a proven GPU-idle collection. */
int g6sr_retire_inactive(struct g6sr_context *, struct g6sr_resources *retired);
void g6sr_collect_retired(const struct g6sr_ops *, struct g6sr_resources *retired);
/* Before native teardown in its GPU-safe lifecycle. Frees inactive bank only;
 * native teardown owns the still-visible bank and all shared resources. */
int g6sr_release_inactive(struct g6sr_context *);

_Static_assert(sizeof(struct g6sr_resources) == 0x130, "SR handle set");
_Static_assert(sizeof(struct g6sr_initial_data) == 24, "native initial data ABI");
