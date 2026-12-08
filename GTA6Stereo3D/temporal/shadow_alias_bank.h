#ifndef G6_SHADOW_ALIAS_BANK_H
#define G6_SHADOW_ALIAS_BANK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Offline candidate. No process access, native calls, GPU reads or allocation. */
enum { G6SH_ALIAS_COUNT = 14, G6SH_GROUP_COUNT = 4, G6SH_LAYOUT_VERSION = 1 };
enum g6sh_group {
    G6SH_PRIMARY = 0, G6SH_AUX = 1, G6SH_LOD = 2, G6SH_PREV_DEPTH = 3
};
enum g6sh_alias {
    G6SH_PRIMARY_OWNER0, G6SH_PRIMARY_OWNER1,
    G6SH_PRIMARY_VIEW0, G6SH_PRIMARY_VIEW1,
    G6SH_AUX_OWNER0, G6SH_AUX_OWNER1,
    G6SH_AUX_VIEW0, G6SH_AUX_VIEW1,
    G6SH_LOD_OWNER0, G6SH_LOD_OWNER1,
    G6SH_LOD_VIEW0, G6SH_LOD_VIEW1,
    G6SH_PREV_DEPTH_OWNER, G6SH_PREV_DEPTH_VIEW
};
enum g6sh_result {
    G6SH_OK = 0, G6SH_INVALID_ARGUMENT = -1, G6SH_INVALID_LAYOUT = -2,
    G6SH_RESOURCE_FAILURE = -3, G6SH_BUSY = -4, G6SH_NOT_READY = -5,
    G6SH_ALIAS_CHANGED = -6, G6SH_STALE_TICKET = -7,
    G6SH_STALE_FRAME = -8, G6SH_COUNTER_EXHAUSTED = -9
};

#ifdef G6_HISTORY_NATIVE
__attribute__((visibility("hidden")))
#endif
extern const uint16_t g6sh_alias_offsets[G6SH_ALIAS_COUNT];

struct g6sh_aliases { uint64_t value[G6SH_ALIAS_COUNT]; };
struct g6sh_layout {
    uint32_t version;
    uint32_t enabled_groups; /* (1 << group); primary and previous depth required. */
    uint64_t singleton;      /* Identity only; never dereferenced by this core. */
    uint64_t resource_epoch; /* Host increments before a native resize/recreate. */
    uint32_t mode;
    uint16_t width[G6SH_GROUP_COUNT];
    uint16_t height[G6SH_GROUP_COUNT];
    uint8_t format[G6SH_GROUP_COUNT]; /* Engine formats, not GNM raw formats. */
};

struct g6sh_callbacks {
    void *context;
    /* Called only at a host-proven native init/resize boundary. Output is zero
       on entry. Return nonzero on success; report partial owned handles on
       failure so destroy can release them. All handles must be independent of
       originals/other eyes. This callback must not publish singleton aliases. */
    int (*create)(void *context, unsigned eye, const struct g6sh_layout *layout,
                  const struct g6sh_aliases *original, struct g6sh_aliases *out);
    /* Called at a host-proven safe lifetime boundary, never per frame. Entries
       may be partial/zero. Release views before owners; no underlying double
       release. Core filters original/other-eye aliases from failed candidates. */
    void (*destroy)(void *context, unsigned eye, struct g6sh_aliases *owned);
};

struct g6sh_eye {
    struct g6sh_aliases resource; /* Physical pair slots, never native parity. */
    uint64_t generation;         /* Successful complete graphs since reset. */
    uint64_t epoch;
    uint64_t last_frame;
    uint32_t phase;              /* Full per-eye counter, not a phase modulo. */
    uint8_t valid;
    uint8_t lod_valid;
};

struct g6sh_ticket {
    uint64_t serial;
    uint64_t epoch;
    uint64_t generation;
    uint64_t frame;
    uint32_t phase;
    uint8_t eye;
    uint8_t native_slot;
    uint8_t current_slot;
    uint8_t valid;
    uint8_t lod_valid;
};

struct g6sh_bank {
    struct g6sh_layout layout;
    struct g6sh_aliases original;
    struct g6sh_eye eye[2];
    struct g6sh_callbacks callbacks;
    struct g6sh_ticket active_ticket;
    struct g6sh_aliases active_aliases;
    uint64_t serial;
    uint64_t epoch;
    uint8_t ready;
    uint8_t active;
    uint8_t faulted;
};

void g6sh_bank_init(struct g6sh_bank *bank);

/* All calls for a bank are serialized by the host. Native aliases must be
   restored before native allocation/release. There is deliberately no function
   that clones a whole singleton or copies a GPU texture on the CPU. */
int g6sh_bank_create(struct g6sh_bank *bank, const struct g6sh_layout *layout,
                    const struct g6sh_aliases *original,
                    const struct g6sh_callbacks *callbacks);

/* Host reads the 14 native fields into aliases, calls begin, then publishes the
   returned aliases before the first producer. native_slot is the joined graph's
   render slot. frame is a nonzero monotonic frame identity (per eye). */
int g6sh_bank_begin(struct g6sh_bank *bank, const struct g6sh_layout *layout,
                   unsigned eye, unsigned native_slot, uint64_t frame,
                   struct g6sh_aliases *aliases, struct g6sh_ticket *ticket);

/* Call after trace/spatial/depth update have all been recorded. Always restores
   aliases on a matching scope. Success advances only this eye; failure keeps
   phase/generation but invalidates it because prevDepth may already be written.
   A successful CPU transaction does not imply a completed GPU fence. */
int g6sh_bank_finish(struct g6sh_bank *bank, const struct g6sh_layout *layout,
                    const struct g6sh_ticket *ticket, int graph_complete,
                    int lod_valid, struct g6sh_aliases *aliases);

/* Cancels an active scope and restores originals. Idle restore verifies that
   originals are still present; it never overwrites unknown new native aliases. */
int g6sh_bank_restore(struct g6sh_bank *bank, const struct g6sh_layout *layout,
                     struct g6sh_aliases *aliases);

/* eye_mask bits 0/1. This resets metadata only, not GPU pixels. The host must
   implement the shader's cold-start/reset contract for ticket.valid == 0. */
int g6sh_bank_reset(struct g6sh_bank *bank, unsigned eye_mask);

/* Requires no active aliases and host-guaranteed GPU/resource lifetime safety.
   Frees only private resources, never original native owners/views. */
int g6sh_bank_destroy(struct g6sh_bank *bank);

#ifdef __cplusplus
}
#endif
#endif
