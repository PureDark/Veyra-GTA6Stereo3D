#pragma once
#include <stdint.h>
#include "lux_patch.h"
enum {G6LB_GENERIC=0,G6LB_WRAPPED=1,G6LB_NATIVE=2};
struct g6lb_input {
    uint64_t slot,original,source;
    unsigned source_bytes,special;
};
struct g6lb_program {
    uint64_t slot,original,source,owned[2];
    unsigned special;
};
struct g6lb_state {
    struct g6lb_program programs[G6LX_PATCH_COUNT];
    uint64_t used_bytes,selections,restores;
    unsigned ready,rejected,selected,eye;
};
/* Prepare immutable clones once. No material aliases are published here.
   source may already contain the existing MV suffix; native is checked first. */
int g6lb_prepare(struct g6lb_state*,const struct g6lb_input[G6LX_PATCH_COUNT],
                uint64_t pool,unsigned pool_bytes,uint64_t snapshots);
/* Only at the joined graph boundary, with no CPU recorders active. */
int g6lb_restore(struct g6lb_state*);
int g6lb_select(struct g6lb_state*,unsigned eye);
uint64_t g6lb_wrap(const struct g6lb_state*,uint64_t original,uint64_t source);
