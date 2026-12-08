#pragma once
#include <stdint.h>
/* Candidate only until every mixed-use native scale consumer is classified.
   Ordinary transport builds must keep the existing behavior. */
#ifndef G6_ENABLE_LUX_HISTORY
#define G6_ENABLE_LUX_HISTORY 0
#endif
/* Joined CPU graph boundary; never wait for the GPU or read GPU coefficients. */
int g6n_lux_graph_begin(void);
void g6n_lux_graph_select(void);
uint64_t g6n_lux_program(uint64_t original,uint64_t motion_variant);
int g6n_lux_snapshot(void* context,uint64_t generation);
uint64_t g6n_hist_sr_lux_source(uint64_t original,unsigned* bytes);
