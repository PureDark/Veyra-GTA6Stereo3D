#pragma once
#include "context_observe.h"
#include "history_camera.h"
#include "sr_eye_history.h"
#include "gi_eye_history.h"

struct g6hs_identity { uint64_t generation,owner,primary; uint32_t eye,history,settings,motion_mode; };
struct g6hs_context {
    struct g6sr_context *sr;
    struct g6g_state *gi;
    struct g6hs_identity identity;
    struct g6hc_camera camera,previous[2];
    uint64_t epoch,reset_event,graphs,accepted,rejected,finished;
    uint64_t last_generation,prepared_graph;
    unsigned active,prepared,advanced;
    _Atomic unsigned seen_sr,seen_gi,seen_taa;
    unsigned gi_inputs,seed_hook;
    _Atomic unsigned failed;
    unsigned paired;
    int sr_result,gi_result;
};
/* A graph record must come from the already joined native recording boundary.
   This module never allocates/releases GPU resources or touches native MV. */
int g6hs_identify(const struct g6x_record*,const struct g6x_viewport*,struct g6hs_identity*);
void g6hs_graph(struct g6hs_context*,const struct g6x_record*,int enabled);
int g6hs_prepared(struct g6hs_context*,const struct g6x_record*,const void* viewport);
int g6hs_advance(struct g6hs_context*,int reset);
int g6hs_sr(struct g6hs_context*,const void* viewport);
int g6hs_gi_seed(struct g6hs_context*,void* rows48);
void g6hs_submitted(struct g6hs_context*,int sr,int gi,int taa);
void g6hs_finish(struct g6hs_context*);
int g6hs_camera_cb(struct g6hs_context*,unsigned char out[480],const unsigned char current[480]);
