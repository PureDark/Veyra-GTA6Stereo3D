#pragma once
#include <stdint.h>
enum {G6BQ_DISPATCH_WORDS=29};
/* shader and root belong to the caller's preallocated query region. The kernel
 * uses six user SGPRs, group ID X in s6, and 64 workitems per group. */
unsigned g6bq_commands(uint32_t*,unsigned capacity,uint64_t shader,uint64_t root,unsigned rays);
