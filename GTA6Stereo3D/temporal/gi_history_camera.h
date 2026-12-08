#pragma once
#include "history_camera.h"

/* Same-eye camera displacement: xyz and dot(xyz,current view column 2).
   Return 1 warm, 2 cold (zero displacement), 0 malformed current camera.
   On failure output is untouched. No GPU access or allocation. */
int g6gc_displacement(float output[4],const struct g6hc_camera* current,
                      const struct g6hc_camera* previous);

/* GI CB 22E306C7: +10C is dot(current-minus-previous camera position,
   current third camera axis); +180 is the same world-space displacement.
   Build a private upload source, never modify an already queued allocation.
   Return 1 for an exact same-eye N-2 reference, 2 for cold/current seed, or
   0 for malformed current input (output untouched). Cold also clears +20.
   The host must pass NULL after its reset/mode boundary and independently
   reject GI28 history via invalid motion/probe data: GI28 does not read +20.
   Requires the native camera-relative view (zero translation). */
int g6gc_build(unsigned char output[544],const unsigned char current_cb[544],
               const struct g6hc_camera* current,const struct g6hc_camera* previous);
