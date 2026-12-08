#pragma once
#include <stdint.h>
#define G6H_COUNT 128
enum {G6H_ADVANCE=1,G6H_RENDER=2,G6H_REFLECTION=3,G6H_GI=4,G6H_JITTER=5,G6H_CAMERA=6,G6H_TAA=7};
struct g6h_record {
    uint64_t sequence,stamp,tls,viewport,taa_frame,scene_frame;
    uint32_t kind,flags,update_slot,render_slot,eye,history;
    uint32_t sr_frame,gi_frame,sr_index[4],gi_index,matched;
    float position[4],sr_previous[4],gi_previous[12];
    uint64_t sr_resource[2],gi_resource[2];
};
_Static_assert(sizeof(struct g6h_record)<=256,"bounded passive history record");
struct g6h_observer {
    uint32_t lock,padding;
    uint64_t next,dropped;
    struct g6h_record records[G6H_COUNT];
};
void g6n_history_event(unsigned);
