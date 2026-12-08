#pragma once
#include <stdint.h>
struct g6t_resolve { uint64_t table,original,owned; uint32_t ready,rejected; uint32_t resources,selected; };
int g6t_resolve_prepare(struct g6t_resolve*,const void* ctx,uint64_t scratch,const uint32_t targets[2][8]);
int g6t_resolve_select(struct g6t_resolve*,int slot,unsigned profile,uint64_t snapshot,const uint32_t depth[8],const uint32_t motion[8]);
void g6t_resolve_ped(struct g6t_resolve*,const uint32_t stencil[8],uint64_t output);
void g6t_resolve_restore(struct g6t_resolve*);
/* Optional GPU completion tag; set only while the selected slot is owned. */
void g6t_resolve_motion_gate(struct g6t_resolve*,uint64_t tag,uint64_t generation);
/* Display-only mapping of the captured color; native output is unchanged. */
void g6t_resolve_display(struct g6t_resolve*,unsigned enabled,unsigned stops);

void g6t_resolve_raw_motion(struct g6t_resolve*,uint64_t snapshot,const float lens_pixels[2]);
