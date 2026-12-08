#pragma once
#include <stdint.h>
#include <stddef.h>
/* Shared x86-64 little-endian wire ABI. No pointers, compiler-sized enums,
 * network allocation or graphics API types cross this boundary. */
#define G6A_MAGIC 0x46413647u
#define G6A_VERSION 1u
#define G6A_PORT 51826u
#define G6A_MAX_PACKET 1200u
#define G6A_TAG_WORDS 32u
#define G6A_CAMERA_WORDS 256u
#define G6A_FRAME_SLOTS 4u
#define G6D_CAPABILITY 8192u
#define G6_PRO_RT_CAPABILITY 16384u
enum g6a_type { G6A_HELLO=1,G6A_WELCOME=2,G6A_CONTROL=3,G6A_FRAME=4,G6A_PING=5,G6A_PONG=6,G6A_BODY=7,G6A_SURFACE_CONTROL=8,G6A_SURFACE_FACES=9,G6A_SURFACE_HINTS=10,G6A_PAD=11,G6A_DATA_MODE=12,G6A_DATA_STATUS=13,G6A_PRO_RT_SET=14,G6A_PRO_RT_STATUS=15 };
enum g6a_capability { G6A_CAP_FRAMES=1,G6A_CAP_NATIVE_COLOR=2,G6A_CAP_CAMERA=4,G6A_CAP_COLLISION=8,G6A_CAP_RGB_SINGLE=16,G6A_CAP_MOTION_MODES=32,G6A_CAP_OPENXR=64,G6A_CAP_OPENXR_FOV=128,G6A_CAP_OPENXR_MONO=256 };
enum g6a_eye { G6A_LEFT=0,G6A_RIGHT=1,G6A_MONO=2 };
enum { G6A_WARP_MASK=3u, G6A_MOTION_MODE_SHIFT=8u, G6A_MOTION_MODE_MASK=0x100u };
enum g6a_motion_history { G6A_MOTION_ADJACENT=0, G6A_MOTION_SAME_EYE_CAMERA=1, G6A_MOTION_SAME_EYE_COMPOSED=2 };
enum { G6A_MOTION_HISTORY=242 };
/* camera[2]: native adjacent flow already contains raster/lens displacement. */
enum { G6A_RASTER_MOTION=128u };
enum g6a_mode { G6A_MANUAL=0,G6A_WINDOW=1,G6A_SANDBOX=4,G6A_KEEP_FOV=5,G6A_OPENXR=6,G6A_OPENXR_FOV=7,G6A_OPENXR_MONO=8 };
static inline int g6a_xr_mode(unsigned mode){return mode==G6A_OPENXR||mode==G6A_OPENXR_FOV||mode==G6A_OPENXR_MONO;}
static inline int g6a_xr_fov(unsigned mode){return mode==G6A_OPENXR_FOV||mode==G6A_OPENXR_MONO;}
enum g6a_camera_word {
    G6A_SESSION=128,G6A_RENDER=130,G6A_APPLIED=132,G6A_SETTINGS=134,G6A_HISTORY=135,
    G6A_EYE=136,G6A_STATUS=137,G6A_PREVIOUS_EYE=138,G6A_PREVIOUS_RENDER=140,
    G6A_BASE_VIEW=144,G6A_BASE_PROJECTION=160,G6A_LEFT_VIEW=176,G6A_LEFT_PROJECTION=192,
    G6A_RIGHT_VIEW=208,G6A_RIGHT_PROJECTION=224,G6A_JITTER_INDEX=240,G6A_MOTION=241,
    G6A_COLOR=243,G6A_SENSOR_AGE_US=244,G6A_PROJECTION_MODE=245,G6A_APPLIED_TIME=248,G6A_CRC=255
};
#pragma pack(push,1)
struct g6a_header { uint32_t magic;uint16_t version,type,bytes,flags;uint64_t sequence;uint32_t crc; };
struct g6a_hello { uint64_t client_nonce; };
struct g6a_welcome { uint64_t client_nonce,session,render;uint32_t capabilities,history; };
struct g6a_ping { uint64_t client_send,server_receive,server_send; };
struct g6d_request { uint64_t session,client,command;uint32_t mode,reserved; };
struct g6d_status { uint64_t session,client,command,encoded;uint32_t mode,ready,error,reserved; };
/* These preferences belong to the loader, including while its game session is zero. */
struct g6a_pro_rt_request { uint64_t client,command;uint32_t enabled,reserved; };
struct g6a_pro_rt_status { uint64_t client,command;uint32_t desired,active,status,reserved; };
/* In OPENXR mode this replaces the 21 display-calibration floats in CONTROL.
 * The sender supplies an enclosing 16:9 lens for each asymmetric XR view. */
struct g6a_vr_pose {float position[2][3],rotation[2][4],focal_y[2],principal[2][2],reserved;};
/* OPENXR_FOV extends the pose across the legacy keep_fov_constraint/recenter
 * words. Raster size remains 1920x1080; focal_x and focal_y are independent. */
struct g6a_vr_fov { struct g6a_vr_pose pose;float focal_x[2]; };
/* OPENXR_MONO uses this same overlay with identical centre views in both
 * slots. It renders one camera and publishes MONO; PC keeps the eye poses. */
struct g6a_control {
    uint64_t session,client_nonce,sequence,client_time,sensor_frame,sensor_time,not_before_frame;
    uint32_t settings,enabled,projection,head_valid;
    float eyes[6]; // Screen-centred metres: right +X, up +Y, observer +Z.
    float eye_separation,convergence,reference_depth,reference_scale;
    float screen_width,screen_height,viewing_distance,physical_ipd;
    float world_scale,camera_distance,camera_scale,horizontal_fov_offset;
    float head_gain,head_limit,head_smoothing;
    uint32_t keep_fov_constraint,recenter,warp_mode,reserved; // reserved: 0 P010 dual, 1 RGB24 single; capability gated.
};
struct g6a_frame { uint32_t tag[G6A_TAG_WORDS],camera[G6A_CAMERA_WORDS]; };
#pragma pack(pop)
#if defined(__cplusplus)
static_assert(sizeof(g6a_vr_fov)==offsetof(g6a_control,warp_mode)-offsetof(g6a_control,eyes));
static_assert(sizeof(g6a_vr_pose)==offsetof(g6a_control,keep_fov_constraint)-offsetof(g6a_control,eyes));
static_assert(sizeof(g6a_header)==24 && sizeof(g6a_header)+sizeof(g6a_frame)==1176);
static_assert(sizeof(g6a_control)==172);
static_assert(sizeof(g6a_pro_rt_request)==24 && sizeof(g6a_pro_rt_status)==32);
#else
_Static_assert(sizeof(struct g6a_vr_fov)==offsetof(struct g6a_control,warp_mode)-offsetof(struct g6a_control,eyes),"XR FOV overlay");
_Static_assert(sizeof(struct g6a_header)==24 && sizeof(struct g6a_header)+sizeof(struct g6a_frame)==1176,"camera packet ABI");
_Static_assert(sizeof(struct g6a_control)==172,"control ABI");
_Static_assert(sizeof(struct g6a_pro_rt_request)==24 && sizeof(struct g6a_pro_rt_status)==32,"Pro RT preference ABI");
#endif
static inline uint32_t g6a_crc(const void* ptr,unsigned bytes){
    const unsigned char* p=(const unsigned char*)ptr;uint32_t c=~0u;
    for(unsigned i=0;i<bytes;++i){c^=p[i];for(unsigned j=0;j<8;++j)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}
    return ~c;
}
static inline uint32_t g6a_packet_crc(const void* ptr,unsigned bytes){
    const unsigned char* p=(const unsigned char*)ptr;uint32_t c=~0u;
    for(unsigned i=0;i<bytes;++i){c^=(i>=20&&i<24)?0:p[i];for(unsigned j=0;j<8;++j)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}
    return ~c;
}
static inline uint64_t g6a_u64(const uint32_t* p){return (uint64_t)p[0]|((uint64_t)p[1]<<32);}
static inline void g6a_put64(uint32_t* p,uint64_t v){p[0]=(uint32_t)v;p[1]=(uint32_t)(v>>32);}
static inline int g6a_packet_valid(const void* packet,unsigned size){
    if(size<24||size>G6A_MAX_PACKET)return 0;
    const struct g6a_header* h=(const struct g6a_header*)packet;
    return h->magic==G6A_MAGIC&&h->version==G6A_VERSION&&h->bytes==size&&h->type>=G6A_HELLO&&h->type<=G6A_PRO_RT_STATUS&&h->crc==g6a_packet_crc(packet,size);
}
static inline void g6a_packet_seal(void* packet,unsigned size,unsigned type,uint64_t sequence){
    struct g6a_header* h=(struct g6a_header*)packet;
    h->magic=G6A_MAGIC;h->version=G6A_VERSION;h->type=(uint16_t)type;h->bytes=(uint16_t)size;h->flags=0;h->sequence=sequence;h->crc=0;h->crc=g6a_packet_crc(packet,size);
}
/* One CPU writer, bounded lock-free snapshots. Cross-process readers verify
 * the sequence before/after copying. The render thread never spins for I/O. */
struct g6a_control_mailbox { uint64_t guard,received_us;struct g6a_control control; };
struct g6a_frame_slot { uint64_t guard;struct g6a_frame frame; };
struct g6a_exchange {
    uint64_t session,published,received_sequence;
    uint32_t capabilities,history;
    struct g6a_control_mailbox incoming;
    struct g6a_frame_slot frames[G6A_FRAME_SLOTS];
};
