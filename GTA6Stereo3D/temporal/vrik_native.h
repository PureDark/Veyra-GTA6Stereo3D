#pragma once
#include "vrik.h"
#include "vrik_protocol.h"
#define G6V_CODE_OFFSET 0x44000ull
#define G6V_DATA_OFFSET 0x54000ull
#define G6V_MODULE_BYTES 0xa0000ull
#define G6V_JOB_SITE 0x8d44e97ull
#define G6V_JOB_BYTES 14u
#define G6V_TRACKING_TIMEOUT_US 500000ull
#define G6V_JOB_ORIGINAL {0x4c,0x89,0xff,0x48,0x89,0xde,0x4c,0x89,0xf2,0xe8,0xcb,0x05,0xd6,0xf9}
struct g6v_status {
    uint64_t calls,player_calls,applied,rejected,calibrations,player,schema,camera,sequence;
    uint32_t reason,epoch,write_enabled,lock;
};
extern struct g6v_mailbox g6v_incoming;
extern struct g6v_status g6v_status;
void g6v_after_pose(void* schema,const void* channels,const void* mapping);
/* The complete first-person render pose is rebuilt independently by the game.
 * Solve it before its skinning palettes, without copying hidden-head scales. */
struct g6v_shadow_status {
    uint64_t calls,applied,rejected,busy,generation,actor,schema;
    uint32_t reason,lock;
};
extern struct g6v_shadow_status g6v_shadow_status;
void g6v_before_alternate_palette(uint64_t actor,void* schema);
/* Uses the last complete solved WH_R_Hand axis; a busy pose writer is not loss
 * of tracking. The caller still owns native spread and collision processing. */
int g6v_weapon_axis(uint64_t root,uint64_t actor,float axis[3],uint64_t* generation);
