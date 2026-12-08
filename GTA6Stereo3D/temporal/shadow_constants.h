#pragma once
#include "history_camera.h"

/* Private RT-shadow material CB upload source (0xf0 bytes).
   +00..2f: three previous-view ray rows, +30..38: current-minus-previous
   packed-origin displacement. All bytes from +3c onward stay native.

   Cameras must be graph-frozen native camera-relative view/projection
   snapshots. projection[8]/[9] already include the eye's lens AND jitter;
   camera.jitter must not be added again. Only the native perspective layout
   (projection[11] == -1, projection[15] == 0) is supported here.

   Return 1: previous is the compatible same-eye N-2 camera.
   Return 2: cold; seed current rays and zero displacement. The host MUST
   independently disable shadow history (native +d4 and LOD +e4 contracts),
   and pass NULL after reset or whenever the alias-bank ticket is invalid.
   Return 0: malformed input; output untouched, host must reject history.

   Exact in-place output == current_cb is supported. No GPU reads, native
   writes, allocations, global camera changes or phase/reset changes. */
int g6sh_constants_build(unsigned char output[0xf0],
                         const unsigned char current_cb[0xf0],
                         const struct g6hc_camera* current,
                         const struct g6hc_camera* previous);
