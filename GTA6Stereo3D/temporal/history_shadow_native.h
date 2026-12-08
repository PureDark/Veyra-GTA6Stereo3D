#pragma once
#include "context_observe.h"
#ifndef G6_ENABLE_SHADOW_HISTORY
#define G6_ENABLE_SHADOW_HISTORY 0
#endif
#if G6_ENABLE_SHADOW_HISTORY
void g6n_shadow_graph_begin(void);
void g6n_shadow_graph_select(const struct g6x_record*);
#else
static inline void g6n_shadow_graph_begin(void){}
static inline void g6n_shadow_graph_select(const struct g6x_record* r){(void)r;}
#endif
