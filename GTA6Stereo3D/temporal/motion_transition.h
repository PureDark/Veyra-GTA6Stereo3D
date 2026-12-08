#ifndef G6_MOTION_TRANSITION_H
#define G6_MOTION_TRANSITION_H
#include <stdint.h>

enum {
    G6MT_DRAW_CB = 0x12610,
    G6MT_OPERATIONS = 0x12690,
    G6MT_OPERATION_COUNT = 0x1e690,
    G6MT_OPERATION_AUX = 0x1e698,
    G6MT_MAX_OPERATIONS = 2048,
    G6MT_OPERATION_BYTES = 24
};

/* Same native command-recorder thread only. Submit the resource-dependency
   prefix of 6E08E0, without inspecting its desired compute program. Uses the
   original sorter and operation emitter; does not manufacture cache flags.
   Returns 0 on invalid context/count, 1 after the native operation prefix.
   Zero pending count preserves the auxiliary field, as the original does. */
int g6mt_flush(void* context);

/* Views must be the current native SRV/UAV objects, not a copied TSHARP. All
   three refer to engine pool-tracked textures. No DSV or owner is accepted.
   Call begin before custom reads/writes; after custom commands are published,
   invalidate their compute cache separately, then call end before native
   consumers. This API never installs compute/graphics programs or bindings.
   It does not cover private non-engine snapshot/compose intermediate buffers;
   their producer/consumer barriers remain the caller's responsibility. */
int g6mt_begin(void* context,const void* depth_srv,const void* motion_uav);
int g6mt_end(void* context,const void* motion_srv);
#endif
