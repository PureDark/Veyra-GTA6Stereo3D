#pragma once
#include <stdint.h>
/* TAA2U uses a signed 2.4 secondary sampler bias. 1080p -> 4K:
 * log2(.5) - 1 + 1/16 = -1.9375, exactly representable by that field. */
#define G6_MIP_BIAS_BITS 0xbff80000u
struct g6t_mip_scope {
    void* context;
    uint32_t mode,effective,manual,target;
    unsigned char restricted;
};
/* 0: inactive, 1: scoped override, 2: unsupported context/settings. */
unsigned g6t_mip_begin(struct g6t_mip_scope*,void*,int,uint32_t);
uint32_t g6t_mip_end(struct g6t_mip_scope*);
