#pragma once
#include "query_record.h"
enum {G6BQ_IDLE=0,G6BQ_ARMED=1,G6BQ_RECORDING=2,G6BQ_INFLIGHT=3,G6BQ_CAPTURE_READY=4,G6BQ_REJECTED=5};
enum {G6BQ_METADATA=0,G6BQ_QUERY_ON=1,G6BQ_QUERY_OFF=2};
enum {G6BQ_NO_ERROR=0,G6BQ_NOT_READY=1,G6BQ_WRONG_PASS=2,G6BQ_BAD_RESOURCE=3,
      G6BQ_BAD_CAMERA=4,G6BQ_RECORD_FAILED=5,G6BQ_CAMERA_UNMATCHED=6,G6BQ_GPU_ERROR=7};
struct g6bq_control {
    uint32_t phase,version,mode,count;
    uint32_t scene_slot,error,selected_pass,route;
    uint32_t native_dispatch_recorded,reserved;
    uint64_t request,graph,context,viewport,scene,filter;
    uint64_t render,seen_callbacks,seen_graphs,code_hash,captured_request;
    float eye_offsets[2],convergence,tmax;
    /* CPU requests supply pixel (linear1920x1080), eye, tmin, tag only.
       Origins/directions are generated at the consumer from its camera. */
    struct g6bq_ray rays[G6BQ_MAX_RAYS];
    uint32_t query_camera[256],matched_camera[256];
    uint32_t filter_descriptor[4],scene_descriptor[4];
    uint64_t root_gpu,hits_gpu,rays_gpu;
    struct qt_sample timing;
};
extern struct g6bq_control g6n_bvh_query;
void g6n_bvh_after_consumer(void* context,unsigned route,uint64_t cursor_before);
void g6n_bvh_graph(void);
void g6n_bvh_taa(uint64_t viewport,const uint32_t camera[256]);
void g6n_bvh_query_direct_hook(void);
void g6n_bvh_query_indirect_hook(void);
