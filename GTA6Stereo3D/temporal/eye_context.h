#ifndef G6_EYE_CONTEXT_H
#define G6_EYE_CONTEXT_H
#include <stdint.h>

/* TAA2 CPU jitter only. No GPU handle, previous-render jitter, motion, or
   global native render counter is saved/restored by this module. */
enum { G6E_EMPTY=0, G6E_GENERATED=1, G6E_CONFIRMED=2 };
enum { G6E_PHASES=32 };
/* Data-mode lifetime only. Native CPU TAA still owns both slot indices and
   its render counter; increasing its divisor also covers non-AFW rendering. */
struct g6e_period {
    uint32_t lock, active, original, reserved;
    uint64_t context;
};
int g6e_period_update(struct g6e_period*,void* context,int enabled);
struct g6e_pending {
    uint64_t frame, stamp, sequence;
    uint32_t eye, phase;
    float sample[2], raster[2];
};
struct g6e_eye {
    uint64_t next, completed;
    float sample[2], raster[2];
};
struct g6e_context {
    uint32_t lock, disable_requested, enabled, borrowed;
    uint64_t context;
    uint32_t history, settings, mode, period;
    uint32_t slot, saved_index, written_index, repeat;
    uint64_t generated, committed, rejected, expired, resets;
    struct g6e_eye eyes[2];
    struct g6e_pending pending[2];
};
/* Separate storage keeps the established context/state offsets unchanged.
   A render completion can arrive while native generation owns context.lock. */
enum { G6E_COMPLETION_SLOTS=4 };
struct g6e_completion {
    uint32_t state,eye;
    uint64_t frame;
    uint32_t history,settings;
    float raster[2];
};
struct g6e_completions {
    uint64_t submitted,dropped;
    struct g6e_completion slots[G6E_COMPLETION_SLOTS];
};

/* Same prospective-eye rule as g6a_solve, including same-frame reentry. */
unsigned g6e_predict_eye(uint64_t previous_frame,unsigned previous_eye,uint64_t frame);

/* Only call for the verified primary-camera jitter call, with its native
   updateSlot and the stable generation identity/eye used by frame_at.
   The identity is not the later transport frame number.
   Returns 1 with the module lock held and ONLY this slot's index borrowed.
   The caller must call the original jitter function and then g6e_end.
   Returns 0 without borrowing: call the original normally, never g6e_end. */
int g6e_begin(struct g6e_context*,void* context,unsigned update_slot,
              uint64_t frame,unsigned eye,uint32_t history,uint32_t settings,uint64_t now);
/* Restores the borrowed index immediately after generation. Records generated
   samples, leaving native current/previous jitter outputs exactly as produced. */
void g6e_end(struct g6e_context*,void* context);
/* Confirm only after the actual scene camera selects this frame/eye. */
int g6e_confirm(struct g6e_context*,uint64_t frame,unsigned eye,uint32_t history,uint32_t settings);
/* Commit only after matching actual TAA input/eye metadata has been verified.
   raster must be the actual input viewport jitter numerator: normalized jitter
   multiplied by the original rounded viewport dimensions. It must match the
   generated ctx+0xc pair, NOT the unconverted NDC or raw +/-0.5 sample pair.
   Called once after original TAA CPU evaluate returns; native counter stays native. */
int g6e_complete(struct g6e_context*,uint64_t frame,unsigned eye,uint32_t history,uint32_t settings,const float raster[2]);
/* Nonblocking publication: 1 means queued, not necessarily committed. Records
   retain exact generation/eye/epoch/raster checks when the short drain runs. */
int g6e_submit(struct g6e_context*,struct g6e_completions*,uint64_t frame,unsigned eye,uint32_t history,uint32_t settings,const float raster[2]);
unsigned g6e_drain(struct g6e_context*,struct g6e_completions*);
/* No persistent native fields are owned after g6e_end. If called during a
   borrowed call, end restores its index and discards the pending generation. */
void g6e_disable(struct g6e_context*);
#endif
