#pragma once
#include <stdint.h>

/* Private CB data only. The native adjacent-frame camera/MV contract stays
   unchanged. Origin packs signed 16-bit X/Y cells in the last dword. */
struct g6hc_camera {
    float view[16],projection[16];
    uint32_t origin[4];
    float jitter[2];
    uint64_t generation,owner;
    uint32_t eye,history,settings,width,height;
};
/* Copy current CB, replacing only previous view/projection/product. Return 2
   for cold/current seed, 1 for a matching same-eye previous camera, 0 for
   malformed input (output untouched). No native bindings are written. */
int g6hc_build(unsigned char output[480],const unsigned char current_cb[480],
               const struct g6hc_camera* current,const struct g6hc_camera* previous);
/* Capture the published render viewport, after native projection conversion.
   Caller supplies the graph-frozen identity, not a later TAA frame counter. */
int g6hc_capture(struct g6hc_camera*,const void* viewport,uint64_t generation,
                 uint64_t owner,unsigned eye,uint32_t history,uint32_t settings);
/* Current device clip -> previous device clip Z/W, including packed origin.
   The previous camera can be the other eye (adjacent native MV segment). */
int g6hc_previous_zw(float out[8],const struct g6hc_camera* current,const struct g6hc_camera* previous);
/* Current clip -> N-2 same-eye clip X/Y/W, with current raster jitter in
   both projections. Used only for rejected-pixel camera motion fallback. */
int g6hc_same_eye_xyw(float out[12],const struct g6hc_camera* current,const struct g6hc_camera* previous);
/* Current raster clip -> adjacent N-1 actual raster clip (including its own
   jitter). Only a reference for detecting object residual in the raw MV;
   never published as the same-eye fallback. */
int g6hc_adjacent_xyw(float out[12],const struct g6hc_camera* current,const struct g6hc_camera* previous);
