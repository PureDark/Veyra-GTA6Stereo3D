#pragma once
#include <stdint.h>
#include "camera_protocol.h"
enum {G6T_CAMERA_WORDS=256,G6T_CAMERA_BYTES=1024,G6T_CAMERA_COPIES=3,G6T_META_USED=3136};
/* Row-vector, right-handed camera; raw float32 bit patterns. No GPU readback.
 * Flags: current=1, preceding TAA=2, projection includes jitter=4, row-vector=8,
 * right-handed=16. Matrices: view, projection, inverse view, then previous triple.
 */
int g6t_camera_capture(uint32_t out[256],const unsigned char* viewport,
    const uint32_t previous[256],const uint32_t dims[4],uint64_t taa,int reset);
void g6t_camera_seal(uint32_t camera[256],uint32_t pair,uint64_t taa,uint64_t stamp);
