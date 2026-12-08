#pragma once
#include "context_observe.h"
#include "history_resource_hooks.h"
void g6n_local_shadow_graph_begin(void);
void g6n_local_shadow_graph_select(const struct g6x_record*);
void g6n_local_shadow_event(unsigned,const struct g6r_registers*);
/* A nonzero return consumes the upload, including a rejected local scope.
   This is called before the directional 240B upload override. */
int g6n_local_shadow_upload(void*,void*,const uint8_t*,uint64_t* result);
