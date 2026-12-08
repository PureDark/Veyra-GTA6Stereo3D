#pragma once
#include "runtime.h"
#include "resolve.h"
#include "final_color.h"
#include "mip_bias.h"
#include "camera_control.h"
#include "eye_context.h"
#include "history_observe.h"
#include "context_observe.h"
#ifndef G6N_CONFIG_OFFSET
#define G6N_CONFIG_OFFSET 0x18000ull
#endif
#ifndef G6N_STATE_OFFSET
#define G6N_STATE_OFFSET 0x1c000ull
#endif
#ifndef G6N_HISTORY_OFFSET
#define G6N_HISTORY_OFFSET 0x2c000ull
#endif
#ifndef G6N_MODULE_BYTES
#define G6N_MODULE_BYTES 0x40000ull
#endif
#define G6N_MAGIC 0x3654533647544147ull
#define G6N_BYTES 0x02000000ull
#define G6N_SNAPSHOT_BYTES 0x01000000ull
#define G6N_HISTORY_GPU_BYTES 0x00200000ull
#define G6N_HISTORY_GPU_OFFSET (G6N_BYTES+G6N_SNAPSHOT_BYTES)
#define G6N_MOTION_GPU_OFFSET (G6N_HISTORY_GPU_OFFSET+G6N_HISTORY_GPU_BYTES)
#define G6N_EXTRA_GPU_OFFSET (G6N_MOTION_GPU_OFFSET+2*G6N_SNAPSHOT_BYTES)
#define G6N_PED_GPU_OFFSET (G6N_EXTRA_GPU_OFFSET+0x200000ull)
#ifndef G6N_BVH_GPU_OFFSET
#define G6N_BVH_GPU_OFFSET (G6N_PED_GPU_OFFSET+0x200000ull)
#endif
#define G6N_ALLOCATION_BYTES (G6N_BVH_GPU_OFFSET+0x200000ull)
#ifdef G6_ENABLE_BVH_QUERY
extern volatile unsigned g6n_bvh_extension_ready;
#endif
_Static_assert(G6T_COUNT<=0x200000&&G6T_PED_BASE-G6T_PAYLOAD+2*G6T_PED_BYTES+8<=0x200000,"Class masks exceed their slot");
#define G6N_TAIL 0x01fe0000ull
#define G6N_DIAGNOSTIC_TAA_INPUT 1u
#define G6N_DIAGNOSTIC_EXPOSURE_SHIFT 8u
#define G6N_DIAGNOSTIC_EXPOSURE_MASK (31u<<G6N_DIAGNOSTIC_EXPOSURE_SHIFT)
#define G6N_DIAGNOSTIC_MASK (G6N_DIAGNOSTIC_TAA_INPUT|G6N_DIAGNOSTIC_EXPOSURE_MASK)
_Static_assert(G6T_COUNT*8ull<=G6N_SNAPSHOT_BYTES,"TAA snapshot capacity");
struct g6n_config {
    uint64_t magic,code;uint32_t code_bytes,shader_bytes,marker_offset,armed;
    uint64_t reg,setflip,taa,pad,compute,flip,status,rate,alloc,map,size,time,sleep,thread,release,unmap;
    uint32_t mip_bias_enabled,mip_bias_bits;
    uint64_t session;
    uint64_t viewport_update;
    uint64_t link;
    uint64_t scene_global;
    uint64_t jitter,jitter_context,jitter_slots;
    uint32_t history_observe;
    uint32_t context_observe;
    uint32_t history_split,reserved; // bit 0: TAA input; bits 8..12: display attenuation in stops.
    uint64_t host_malloc,host_free;
    uint64_t history_reserve;
};
struct g6n_scene_fact {
    struct g6a_eye_camera base,eyes[2];
    uint64_t stamp,applied,client,received,sequence;
    uint32_t eye,settings,history,sensor_age;
};
struct g6n_scene {
    uint64_t owner,frame,calls,applied,rejected;
    uint32_t prepared,next;
    float original[16],written[16],offset[2][3];
    struct g6n_scene_fact facts[4];
    float original_lens[4],written_lens[4],original_fov[2],written_fov[2];
    uint64_t lens_owner;
};
struct g6n_jitter_source {
    uint64_t frame,stamp;
    uint32_t slot,eye,history,settings;
};
struct g6n_state {
    uint64_t magic;
    uint32_t lock,serial,ready,thread_started,pad_handle,profile;
    int32_t alloc_rc,map_rc,reg_rc,thread_rc;
    uint64_t physical[2],gpu[2],color[2],thread;
    uint64_t taa_count,flip_count,encoded,skipped,format_rejected,last_arg;
    uint32_t depth[8],motion[8],dims[4],attribute[20];
    char thread_name[8];
    uint32_t allocated,registration_attempted;
    struct g6t_runtime runtime;
    uint32_t camera[256];
    struct g6t_resolve resolve;
    uint32_t mip_bias_status,mip_bias_effective;
    uint64_t mip_bias_calls,mip_bias_rejected;
    struct g6a_exchange exchange;
    uint64_t main_viewport,main_viewport_time;
    uint32_t camera_lock,camera_verified;
    uint64_t camera_calls,camera_applied,camera_rejected;
    struct g6a_camera_state camera_control;
    struct g6f_state final_color;
    uint64_t final_seen[G6F_COUNT];
    uint32_t final_lock;
    uint64_t camera_family;
    struct g6a_camera_state camera_views[4];
    struct g6n_scene scene;
    struct g6e_context jitter;
    uint64_t jitter_calls,jitter_rejected;
    struct g6h_observer history_observer;
    // Generation identity follows the camera through native render copies;
    // it is distinct from the later TAA/transport frame number.
    uint64_t scene_jitter_frames[4],viewport_jitter_frames[4];
    uint64_t jitter_generation,scene_jitter_source;
    struct g6n_jitter_source jitter_source;
    struct g6e_completions jitter_completions;
    float scene_jitter_fields[4][4];
    struct g6x_observer context_observer;
    uint32_t scene_motion_modes[4];
    uint64_t camera_generation; // Paired with camera under lock; not the wire frame number.
};
_Static_assert(sizeof(struct g6n_state)<=G6N_MODULE_BYTES-G6N_STATE_OFFSET,"private state pages");
_Static_assert(sizeof(struct g6n_config)<=0x4000,"private configuration page");
int g6n_register(int,int,int,const void*,int,const void*,int,void*);
int g6n_setflip(uint32_t**,uint32_t,uint32_t,int,int,int,uint64_t);
void* g6n_taa(void*,void*,void*);
int g6n_pad(int,void*);
int g6n_rate(int,int);
void g6n_viewport(void*);
uint64_t g6n_camera_metadata(uint32_t camera[256],uint64_t viewport);
void g6n_frame_at(float*,uint64_t);
int g6n_scene_viewport(void*,uint64_t);
int g6n_viewport_member(uint64_t,uint64_t);
void g6n_jitter(void*);
void g6n_jitter_at(void*,uint64_t,unsigned);
void g6n_jitter_raster(const void*,float raster[2]);
void g6n_jitter_complete(void*,const uint32_t camera[256],const float raster[2],uint64_t source_frame);

int g6n_link(void*,uint32_t,uint64_t,uint32_t);
