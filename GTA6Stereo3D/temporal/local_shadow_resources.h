#ifndef G6_LOCAL_SHADOW_RESOURCES_H
#define G6_LOCAL_SHADOW_RESOURCES_H
#include "local_shadow_bank.h"
#include "gi_eye_history.h"
struct g6ls_layout { uint64_t epoch; uint32_t enabled; uint8_t texture[3][14]; };
typedef void *(G6G_NATIVE *g6ls_render_texture_fn)(uint32_t,void*,const void*,const void*,
    uint32_t,const struct g6g_initial_data*,uint32_t,uint32_t,const void*);
struct g6ls_api { struct g6g_api gpu; g6ls_render_texture_fn render_texture; };
/* CPU descriptors only. Fixed native shape: two slots, 0x180 entries per
   8-byte buffer, texture formats 3e/2a/(optional)3e. */
int g6ls_describe(struct g6ls_layout*,const struct g6ls_image*,uint64_t epoch);
int g6ls_resources_create(const struct g6ls_layout*,const struct g6ls_api*,
                         const struct g6ls_image* original,struct g6ls_image owned[2]);
/* Only for unpublished allocations or a separately proven GPU-idle lifetime.
   Native hash-map buckets are deliberately not freed by GPU-resource APIs. */
void g6ls_resources_destroy(const struct g6ls_api*,struct g6ls_image*);
#endif
