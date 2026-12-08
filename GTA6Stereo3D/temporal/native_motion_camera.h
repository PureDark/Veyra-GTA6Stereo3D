#pragma once
#include "history_context.h"

/* Previous matrices for the postprocessing consumers of GPU-composed MV.
   Native geometry/object/bone/deformation generation remains N-1. */
enum { G6MC_NATIVE=0, G6MC_CAMERA_SAME_EYE=1 };
enum { G6MC_REJECTED=-1, G6MC_UNMODIFIED=0, G6MC_WARM=1, G6MC_COLD=2 };
struct g6mc_reference {
    uint64_t generation,reference_generation;
    uint32_t mode,eye;
    int result;
};
struct g6mc_state {
    struct g6hs_identity identity;
    uint64_t graph,epoch,reset_event,cold_floor,last_generation;
    uint64_t reference_generation;
    uint64_t applied_generation;
    int result;
    unsigned armed,postfx;
    float previous_view[16],previous_projection[16];
    uint64_t graphs,applied,warm,cold,rejected,duplicates;
};

/* Called once at the joined graph boundary, AFTER g6hs_graph. It freezes only
   the mode carried by the accepted source identity. Zero-init state once.
   Do not sample the current network command here or in prepared/query. */
void g6mc_graph(struct g6mc_state*,const struct g6hs_context*);
/* Geometry and shared native consumers keep N-1. Calculate N-2 matrices
   privately for split-history consumers, without modifying the viewport. */
void g6mc_graph_postfx(struct g6mc_state*,const struct g6hs_context*);
/* The production caller runs at the primary postprocessing entry, after
   geometry has recorded its native N-1 camera constants.
   Only exact primary+770 is accepted. With graph_postfx, no game bytes change;
   only private previous_view/previous_projection are published. */
int g6mc_prepared(struct g6mc_state*,const struct g6hs_context*,void* viewport);
/* Query exact frozen generation, never a global latest-eye/mode. Returns -1
   when requested camera mode has not actually been applied (or failed).
   COLD means previous camera=current, not complete N-2 object/bone motion.
   If h failed after prepare, caller must reject this frame separately. */
int g6mc_query(const struct g6mc_state*,uint64_t generation,struct g6mc_reference*);
/* Actual previous matrices installed in the native common-CB source. View is
   rebased to CURRENT packed origin. Projection retains previous lens but uses
   CURRENT raster jitter, so no additional jitter-delta correction is needed.
   Returns WARM/COLD, or -1 without touching outputs. Current color lens never
   changes. These matrices match the complete two-step same-eye field. */
int g6mc_previous(const struct g6mc_state*,uint64_t generation,float view[16],float projection[16]);
