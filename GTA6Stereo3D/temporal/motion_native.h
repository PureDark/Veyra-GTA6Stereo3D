#pragma once
#include "context_observe.h"
/* Fixed per-graph orchestration; pixel work stays on the GPU. */
void g6n_motion_initialize(void);
void g6n_motion_graph(void);
void g6n_motion_prepared(const struct g6x_record*);
int g6n_motion_enabled(void);
int g6n_motion_selected(void);
int g6n_motion_history_valid(void);
uint64_t g6n_motion_export_tag(uint64_t generation);
int g6n_motion_export_valid(uint64_t generation);
void g6n_motion_publish(uint32_t camera[256],uint64_t generation);
int g6n_motion_consumer_gate(uint64_t* tag,uint64_t* generation);
/* 0 outside this mode, 1 recorded, -1 rejected for the active graph. */
int g6n_motion_stage(unsigned stage,void* context);

uint64_t g6n_motion_raw_export(uint32_t camera[256],uint64_t generation,float lens_pixels[2]);
