#ifndef G6_MOTION_UPLOAD_H
#define G6_MOTION_UPLOAD_H
#include "history_cb_binding.h"

/* Verified 8927130 ABI. The callback copies source bytes synchronously into
   the command arena and returns this slot's inline 64-byte descriptor. */
typedef void* (__attribute__((sysv_abi))*g6mu_upload_fn)(void* arena,uint64_t index,
                                                     const void* source,uint64_t bytes);
struct g6mu_native {
    struct g6cb_native binding;
    g6mu_upload_fn upload;
};
struct g6mu_scope {
    struct g6cb_scope binding;
    uint64_t gpu;
    uint16_t bytes;
    uint8_t reserved[6];
    uint8_t descriptor[G6CB_DESCRIPTOR_BYTES];
};

/* Zero-initialize scope. Own the native context on this render thread.
   bytes is 480..4096, divisible by 16; the borrowed original CB slot must
   satisfy g6cb_begin_bytes. Native callbacks and handle are caller-verified.
   Source may be reused immediately after success. Record all GPU reads of
   scope->gpu on THIS context before end, then call end on every exit path.
   The copied descriptor is stable across restoration of the inline slot.
   No heap allocation or CPU wait is introduced here. The native arena can
   wait/roll command storage when exhausted; this API is not wait-free. */
int g6mu_begin(struct g6mu_scope*,void* context,uint16_t handle,
               const void* source,uint16_t bytes,const struct g6mu_native*);
/* Restores original raw/uploaded binding and transfers its retained pool
   reference back. The private upload enters native arena retirement, not
   immediate reuse; already-recorded GPU commands retain their lifetime.
   Invalidate the scope's publication to prohibit reuse for later frames. */
int g6mu_end(struct g6mu_scope*);
#endif
