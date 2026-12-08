#ifndef G6_LOCAL_SHADOW_BANK_H
#define G6_LOCAL_SHADOW_BANK_H
#include <stdint.h>
#include <stddef.h>

enum { G6LS_HANDLES=20, G6LS_GROUPS=5 };
enum { G6LS_OK=1, G6LS_ARGUMENT=-1, G6LS_ALIAS=-2, G6LS_BUSY=-3,
       G6LS_STALE=-4, G6LS_CPU=-5 };
/* Native hash map: bucket groups, live entries, bucket pointer. A zero header
   is the native constructor state; native insertion owns bucket allocation.
   Headers are moved between eyes, never cloned with a shared bucket pointer. */
struct g6ls_id_map { uint32_t groups,entries; uint64_t buckets; };
struct g6ls_cpu {
    struct g6ls_id_map ids[2];
    uint32_t shadow_index,id_index,light_count;
};
struct g6ls_image { uint64_t handle[G6LS_HANDLES]; struct g6ls_cpu cpu; };
struct g6ls_eye { struct g6ls_image image; uint64_t last_frame; uint32_t valid,phase; };
struct g6ls_bank {
    struct g6ls_image original;
    struct g6ls_eye eye[2];
    uint64_t layout,epoch,frame;
    uint32_t enabled,active,ready,faulted;
};
/* Addresses are metadata only. Order per group: owner0, owner1, view0, view1.
   Groups: primary A, primary B, optional A, screen bounds, atlas offsets. */
uintptr_t g6ls_alias_address(unsigned index);
/* Allocator supplies two independent banks at a proven native allocation
   boundary. No alias is published and no GPU memory is accessed by this core. */
int g6ls_init(struct g6ls_bank*,uint64_t layout,uint32_t enabled,
             const struct g6ls_image* original,const struct g6ls_image owned[2]);
/* Host-joined GRAPH boundary, before native shadow/id-map parity advances.
   Preserve BOTH native parity counters; never derive either from eye ID. */
int g6ls_begin(struct g6ls_bank*,unsigned eye,uint64_t frame,uint64_t epoch,
              struct g6ls_image* native);
/* Called after all native consumers finish recording. Always capture mutated
   native map headers/parities, even on failure; failed output is invalidated.
   complete must include local trace and GI scene-depth completion, not the
   directional-shadow daytime gate. Restores original aliases/CPU state. */
int g6ls_finish(struct g6ls_bank*,uint64_t frame,int complete,struct g6ls_image* native);
int g6ls_invalidate(struct g6ls_bank*,uint64_t epoch);
int g6ls_warm(const struct g6ls_bank*);
#endif
