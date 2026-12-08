#pragma once
#include <stdint.h>
#include <stddef.h>
/* Independent GPU kernels. No install or dispatch is implied by this ABI.
   Raw capture must finish before compose writes the aliased native UAV.
   Both snapshot allocations contain full float depth + packed half2 motion.
   A native immutable upload owns this root until the recorded GPU work ends. */
struct g6mf_root {
    uint32_t depth[8],motion[8],output[8];
    uint64_t current,previous;
    uint32_t valid,reserved0;
    float current_scale[2],previous_scale[2],current_lens[2],previous_lens[2];
    uint32_t reserved1[2];
    float previous_zw[8];
    float depth_absolute,depth_relative;
    /* Sampling follows the actual jittered previous image. Remove this
       current-to-same-eye raster UV delta from the published native MV. */
    float raster_delta[2];
    /* Identity only: producer/consumer visibility still needs the enclosing
       graphics-queue barrier. Zero generations are never published. */
    uint64_t generation,previous_generation;
    uint64_t require_tag,require_value,signal_tag;
    float camera_xyw[12];
    uint32_t camera_valid;
    float adjacent_xyw[12];
    uint32_t adjacent_valid,reserved2[32];
};
_Static_assert(offsetof(struct g6mf_root,current)==96,"current snapshot ABI");
_Static_assert(offsetof(struct g6mf_root,previous_zw)==160,"depth reprojection ABI");
_Static_assert(offsetof(struct g6mf_root,generation)==208,"generation ABI");
_Static_assert(offsetof(struct g6mf_root,require_tag)==224,"capture prerequisite ABI");
_Static_assert(offsetof(struct g6mf_root,signal_tag)==240,"restore signal ABI");
_Static_assert(offsetof(struct g6mf_root,camera_xyw)==248,"same-eye camera fallback ABI");
_Static_assert(offsetof(struct g6mf_root,camera_valid)==296,"camera fallback validity ABI");
_Static_assert(offsetof(struct g6mf_root,adjacent_xyw)==300,"adjacent camera classification ABI");
_Static_assert(offsetof(struct g6mf_root,adjacent_valid)==348,"adjacent camera validity ABI");
_Static_assert(sizeof(struct g6mf_root)==480,"immutable root upload ABI");
enum { G6MF_CAPTURE=0, G6MF_COMPOSE=0x1000, G6MF_RESTORE=0x2000 };
enum { G6MF_TAG_OFFSET=0xff0000 };
