#pragma once
#include <stdint.h>
#include <stddef.h>

enum { G6PO_IDLE=0, G6PO_ARMED=1, G6PO_WRITING=2, G6PO_READY=3 };
enum { G6PO_VERSION=1, G6PO_MAX_BONES=1200, G6PO_JOINTS=20, G6PO_SEGMENTS=16 };
enum { G6PO_OK=0, G6PO_BAD_INPUT=1, G6PO_BAD_LAYOUT=2, G6PO_ABORTED=3 };
enum { G6PO_BEFORE=1, G6PO_AFTER=2, G6PO_SOLVED=4, G6PO_COMMITTED=8 };
enum { G6PO_F_WH_FOUND=1, G6PO_F_WH_DUPLICATE=2 };
enum { G6PO_J_SENTINEL=1, G6PO_J_NATIVE_MATCH=2, G6PO_J_CHANNEL_UNCHANGED=4,
       G6PO_J_OVERLAP_EXACT=8, G6PO_J_OVERLAP_PARTIAL=16,
       G6PO_J_OVERLAP_UNCONTROLLED=32 };
enum { G6PO_TRANSLATION=1, G6PO_ROTATION=2, G6PO_SCALE=4 };

struct g6po_stamp {
    uint64_t time_us,generation,sequence,camera,calls,player_calls,applied;
    uint32_t reason,epoch;
};
struct g6po_identity {
    uint64_t actor,schema,pose,channels,mapping;
    uint32_t n,segment_count;
};
struct g6po_input {
    struct g6po_identity identity;
    struct g6po_stamp stamp;
    uint32_t count,controlled[G6PO_JOINTS],reserved;
};
struct g6po_segment {
    uint64_t segment,records;
    uint32_t first,count;
};
struct g6po_joint {
    uint32_t bone,segment,local_index,bone_hash;
    uint16_t mapping_words[5],rotation_index;
    uint32_t flags;
    /* Exact float bits, including the native 0xffffffff component sentinel. */
    uint32_t channel_before[4],bind_rotation[4],local_before[4],local_after[4],channel_after[4];
    uint32_t changed,overlap_fields,overlap_count,first_overlap_bone;
    uint32_t controlled_overlap_mask,first_overlap_field;
};
struct g6po_observer {
    uint32_t phase,version,bytes,request_id;
    uint64_t serial;
    uint32_t result,stages,flags,count;
    struct g6po_identity identity;
    struct g6po_stamp before,after;
    uint32_t wh_bone,wh_hash;
    uint32_t wh_accum_before[12],wh_accum_after[12];
    struct g6po_segment segments[G6PO_SEGMENTS];
    struct g6po_joint joints[G6PO_JOINTS];
};
_Static_assert(sizeof(struct g6po_stamp)==64,"stamp ABI");
_Static_assert(sizeof(struct g6po_joint)==136,"joint ABI");
_Static_assert(sizeof(struct g6po_observer)==3424,"observer ABI");
_Static_assert(offsetof(struct g6po_observer,joints)==704,"joint offset ABI");

extern __attribute__((visibility("hidden"))) struct g6po_observer g6n_pose_observer;
/* Default-off fast check. No other observer work or game reads in IDLE. */
__attribute__((visibility("hidden"))) unsigned g6po_wanted(void);
/* Call after rig_pose, before solving, under the existing VRIK lock. Arrays
 * contain n native 48-byte QTS values. Native writer already consumed the
 * supplied channels/mapping. Returns a nonzero token only after claiming ARM.
 * Even a rejected claim publishes READY and returns zero. */
__attribute__((visibility("hidden"))) uint64_t g6po_begin(
    const struct g6po_input*,const void* local,const void* accum);
/* Pair every nonzero begin with finish, including all solve/gate abort paths.
 * after/local/accum/changed may be NULL on abort. outcome contains SOLVED and
 * COMMITTED only when those events actually occurred. Never writes game data. */
__attribute__((visibility("hidden"))) void g6po_finish(uint64_t token,
    const struct g6po_stamp* after,const void* local,const void* accum,
    const unsigned char* changed,unsigned outcome);
