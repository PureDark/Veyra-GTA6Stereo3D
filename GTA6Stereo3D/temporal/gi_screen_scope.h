#ifndef G6_GI_SCREEN_SCOPE_H
#define G6_GI_SCREEN_SCOPE_H
#include "history_cb_binding.h"
enum g6gs_reason {
    G6GS_NONE, G6GS_OUTSIDE, G6GS_FOREIGN, G6GS_COLD, G6GS_SCOPE,
    G6GS_HISTORY, G6GS_GENERATION, G6GS_SLOT, G6GS_CAMERA, G6GS_BUILD,
    G6GS_BINDING, G6GS_END, G6GS_REASONS
};
struct g6gs_scope {
    struct g6cb_scope binding;
    unsigned char payload[G6CB_BYTES];
    uint64_t generation;
};
/* Independent observable storage; no change to transport or existing state ABI. */
struct g6gs_state {
    uint64_t dispatches,candidates,begun,completed,rejected;
    uint64_t reasons[G6GS_REASONS],last_generation;
    uint32_t last_reason,reserved;
};
extern struct g6gs_state g6n_gi_screen_storage;
/* Zero-initialized stack scope, valid until matching end after D20B80.
   Only +1A0..+1DF changes in the private 480B common CB. */
void g6n_gi_screen_begin(void* context,struct g6gs_scope* scope);
void g6n_gi_screen_end(struct g6gs_scope* scope);
void g6n_gi_screen_hook(void);
#endif
