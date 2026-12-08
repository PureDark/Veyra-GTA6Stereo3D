#pragma once
#include "scheduler.h"
#include "wire.h"
#include "commands.h"
#include "../mod/input.h"
struct g6t_submit { uint64_t cmd;uint32_t words;uint8_t flags,pad[3]; };
struct g6t_api {
    int (*compute)(uint32_t,const struct g6t_submit*);
    int (*flip)(int,int,int,int64_t);
    int (*status)(int,void*);
    int (*rate)(int,int);
};
struct g6t_memory {
    struct g6t_root* root[2];uint32_t* commands[2];
    volatile uint32_t* done[2];
    uint64_t root_va[2],commands_va[2],producer_va[2],done_va[2],encode_va,marker_va;
};
// Compute completion at +0, interpass fences at +8..+24, graphics acknowledgement
// in the next cache line. The slot stays owned until BOTH queues have retired.
#define G6T_GRAPHICS_ACK_OFFSET 64u
struct g6t_runtime {
    struct g6t_scheduler schedule;struct g6_input input;
    struct g6t_api api;struct g6t_memory memory;
    int handle,original_rate,rate_active;
    uint32_t ticket,off_tags;
    uint8_t transport,requested_transport,camera_only; // Existing alignment gap: preserve all following ABI offsets.
    uint64_t taa_deadline_us;
    int32_t native_slot;
    uint32_t native_color;
    uint64_t native_taa;
};
// Called only after two data buffers have been registered at VideoOut index 2/3,
// descriptor formats validated, and mapped root/command/fence memory is ready.
void g6t_open(struct g6t_runtime*,struct g6t_api,struct g6t_memory,int handle,int original_rate);
int g6t_set_mode(struct g6t_runtime*,unsigned mode);
unsigned g6t_buttons(struct g6t_runtime*,unsigned buttons,int valid);
// Returns slot or -1. On success append signal[8] before wait[7] to the native
// final DCB BEFORE its original SetFlip. Native final color/scene shaders stay intact.
int g6t_prepare(struct g6t_runtime*,unsigned color_index,uint64_t flip_arg,const struct g6t_root* source,
                uint64_t taa,uint64_t stamp,uint32_t signal[8],uint32_t wait[7]);
void g6t_tick(struct g6t_runtime*);
void g6t_transport(struct g6t_runtime*,unsigned mode);
// Delay requested only by the TAA entry hook, not the VideoOut pacing owner.
uint32_t g6t_taa_delay(struct g6t_runtime*,uint64_t now_us);
// Reserve the scanout-owned staging region BEFORE TAA records its native-color
// store. A reservation is never reclaimed by a CPU timeout or mode toggle.
int g6t_reserve_color(struct g6t_runtime*,uint64_t taa);
int g6t_reserve_color_mask(struct g6t_runtime*,uint64_t taa,unsigned writable_slots);
// Fullscreen/UI remapping is only valid for a captured native scene in this
// submission. Menu frames and exhausted slots must retain stock 4K sampling.
int g6t_native_pending(const struct g6t_runtime*,uint64_t taa);
