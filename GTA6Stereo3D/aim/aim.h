#ifndef G6W_AIM_H
#define G6W_AIM_H
#include <stdint.h>
#include <stddef.h>

#if defined(__clang__) || defined(__GNUC__)
#define G6W_ABI __attribute__((sysv_abi))
#define G6W_CODE __attribute__((section(".g6_aim_code"), visibility("hidden")))
#define G6W_DATA __attribute__((section(".g6_aim_data"), visibility("hidden")))
#else
#error This module requires Clang or GCC with x86-64 SysV ABI support.
#endif

/* Exactly matches aim_entry.S; YMM slots are deliberately not 32-byte aligned. */
struct g6w_frame {
    uint8_t ymm[16][32];
    uint32_t mxcsr, reserved0;
    uint64_t entry_rsp, reserved1, reserved2;
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rdi, rsi, rbp, rbx, rdx, rcx, rax, rflags;
};
_Static_assert(sizeof(struct g6w_frame) == 672, "assembly frame size");
_Static_assert(offsetof(struct g6w_frame, mxcsr) == 512, "MXCSR offset");
_Static_assert(offsetof(struct g6w_frame, entry_rsp) == 520, "entry RSP offset");
_Static_assert(offsetof(struct g6w_frame, r15) == 544, "pushed GPR offset");
_Static_assert(offsetof(struct g6w_frame, rflags) == 664, "flags offset");

enum g6w_reason {
    G6W_DISABLED, G6W_SITE_STATE, G6W_BRANCH, G6W_REGISTRY,
    G6W_IDENTITY, G6W_NUMBER, G6W_AXIS_POLE, G6W_SUCCESS,
    G6W_REASON_COUNT
};
struct g6w_control_block {
    uint32_t version, enabled;
    uint64_t registry_global; /* Address of the native registry pointer. */
};
struct g6w_status_block {
    uint32_t version, bytes;
    uint64_t total;
    uint64_t reasons[G6W_REASON_COUNT];
};
extern struct g6w_control_block g6w_control;
extern struct g6w_status_block g6w_status;
extern uint64_t g6w_resume;

/* Root owns this function. Return 1 only for the current FP VRIK player + gun,
 * fresh coherent WH_R_Hand world +X, and a nonzero completed pose generation.
 * Return 0 for stale/disabled/identity mismatch. No game calls from this module.
 * The provider must be bounded/nonblocking and preserve SysV callee state. */
int G6W_ABI g6v_weapon_axis(uint64_t root, uint64_t actor,
                          float axis[3], uint64_t *pose_generation);

/* Pure target calculation + commit after a valid saved frame is supplied.
 * Does not call the provider or change counters. Failure writes nothing. */
enum g6w_reason G6W_ABI g6w_rewrite(struct g6w_frame *frame,
                                  const float axis[3], uint64_t generation);
void G6W_ABI g6w_on_entry(struct g6w_frame *frame);
/* Jump-only entry. Installer MUST push original RAX before using RAX to jump.
 * Entry pops that saved RAX first. Never call/jump here without that prefix. */
void g6w_aim_entry(void);
#endif
