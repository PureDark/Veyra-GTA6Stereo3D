#pragma once
#include <stdint.h>

enum { G6X_COUNT=16, G6X_GRAPH=1, G6X_PREPARE_IN=2, G6X_PREPARE_OUT=3 };
enum { G6X_CAMERA_BUSY=1, G6X_BAD_REGISTRY=2, G6X_NO_PRIMARY=4,
       G6X_MULTIPLE=8, G6X_WRONG_ARGUMENT=16, G6X_SOURCE_STABLE=32,
       G6X_RENDER_STABLE=64, G6X_OWNER_CHANGED=128 };
/* A raw copy, not a selected eye or generation. Native projection may change
   its Z convention during prepare; retain every matrix word for comparison. */
struct g6x_viewport {
    uint64_t address;
    float matrices[48],fov[2],lens_jitter[6],tail[2];
};
struct g6x_fact {
    uint64_t generation,stamp,sequence,applied,view_hash,inverse_hash;
    uint32_t eye,settings,history,motion_mode;
    float focal_centre[4],jitter[4];
};
struct g6x_record {
    uint64_t sequence,stamp,graph,tls,tls_viewport,argument,primary,owner;
    uint64_t scene_owner,scene_frame,jitter_generation,scene_source,registry;
    uint32_t kind,status,tls_flags,update_slot,render_slot,candidates,primary_flags,scene_next;
    struct g6x_viewport source,render;
    struct g6x_fact facts[4];
};
struct g6x_observer {
    uint32_t lock,reserved;
    uint64_t next,dropped,graph;
    struct g6x_record records[G6X_COUNT];
};
void g6n_context_event(unsigned kind,uint64_t primary);
