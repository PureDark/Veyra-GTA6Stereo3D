#pragma once
#include <stdint.h>
/* Little-endian, bounded datagrams. Every packet is independently usable:
   no fragmented mesh, pointer, texture, or GPU address crosses this boundary. */
#define G6S_CAPABILITY 1024u
#define G6S_HINT_CAPABILITY 2048u
#define G6S_CONTROL_TYPE 8u
#define G6S_FACES_TYPE 9u
#define G6S_HINTS_TYPE 10u
#define G6S_MAX_HINTS 64u
#define G6S_PACKET_FACES 16u
#define G6S_MAX_FACES 4096u
#define G6S_DYNAMIC 1u
#define G6S_EDGE 2u
#pragma pack(push,1)
struct g6s_control {
    uint64_t session,client_nonce,sequence;
    uint32_t enabled,rays;
    float eye_offsets[2],convergence,tmax;
};
struct g6s_face {
    uint64_t key[2];
    float vertices[9];
    uint32_t flags;
    uint64_t revision;
};
struct g6s_hint {uint32_t pixel,eye;float tmin;uint32_t reserved;};
struct g6s_hints {
    uint64_t session,client_nonce,sequence,render;
    uint32_t history,count;
    struct g6s_hint items[G6S_MAX_HINTS];
};
struct g6s_packet {
    uint64_t session,render,batch;
    uint32_t history,count;
    struct g6s_face faces[G6S_PACKET_FACES];
};
#pragma pack(pop)
#ifdef __cplusplus
static_assert(sizeof(g6s_face)==64);
static_assert(sizeof(g6s_control)==48);
static_assert(sizeof(g6s_packet)+24<=1200);
static_assert(sizeof(g6s_hints)+24<=1200);
#else
_Static_assert(sizeof(struct g6s_face)==64,"surface face wire ABI");
_Static_assert(sizeof(struct g6s_control)==48,"surface control wire ABI");
_Static_assert(sizeof(struct g6s_packet)+24<=1200,"surface datagram budget");
_Static_assert(sizeof(struct g6s_hints)+24<=1200,"surface hint datagram budget");
#endif
