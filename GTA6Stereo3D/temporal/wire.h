#pragma once
#include <stdint.h>
#include "camera.h"
enum {G6T_WIDTH=1920,G6T_HEIGHT=1080,G6T_COUNT=2073600,G6T_PAYLOAD=14515200,
      G6T_BLOCKS=8100,G6T_CHECKS=32400,G6T_METADATA=14547600,G6T_METADATA_BYTES=3136};
struct g6t_root {
    uint32_t output[8],color[8];
    uint64_t snapshot;
    uint32_t reserved[6],ui[8],depth[8],motion[8],dims[4],pad0[12];
    uint32_t header[16],data_tag[32],color_tag[32],metadata[16],camera[256];
    uint64_t extra, ped_pixels, ped_render;
    uint32_t ped_eye;
};
_Static_assert(__builtin_offsetof(struct g6t_root,depth)==0x80,"depth ABI");
_Static_assert(__builtin_offsetof(struct g6t_root,snapshot)==0x40,"TAA snapshot ABI");
_Static_assert(__builtin_offsetof(struct g6t_root,ui)==0x60,"UI descriptor ABI");
_Static_assert(__builtin_offsetof(struct g6t_root,header)==0x100,"header ABI");
_Static_assert(__builtin_offsetof(struct g6t_root,color_tag)==0x1c0,"color tag ABI");
_Static_assert(__builtin_offsetof(struct g6t_root,metadata)==0x240,"metadata ABI");
_Static_assert(__builtin_offsetof(struct g6t_root,camera)==0x280,"camera ABI");
_Static_assert(__builtin_offsetof(struct g6t_root,extra)==0x680,"extra stream ABI");
_Static_assert(__builtin_offsetof(struct g6t_root,ped_pixels)==0x688,"frozen PED byte-plane ABI");
enum {G6T_PED_BASE=G6T_METADATA+G6T_METADATA_BYTES,G6T_PED_BYTES=G6T_BLOCKS*36};
void g6t_tag(uint32_t out[32],unsigned kind,uint32_t pair);
void g6t_headers(struct g6t_root*,uint32_t pair,unsigned color_profile,uint64_t taa,uint64_t timestamp);
