#pragma once
#include "sr_eye_history.h"
#include "gi_eye_history.h"

enum { G6R_SR_ALLOC=1,G6R_GI_ALLOC=2,G6R_TEXTURE=3,G6R_BUFFER=4,G6R_SR_RELEASE=5,G6R_GI_RELEASE=6,G6R_AFTER=0x100 };
enum { G6R_CAPTURE_COUNT=128,G6R_MISSING_RECIPE=-101,G6R_CAPTURE_OVERFLOW=-102,G6R_UNSAFE_LIFECYCLE=-103,G6R_BAD_RECIPE=-104 };
/* Stack image produced by history_resource_hooks.s; all GPR/flags plus YMM and
 * MXCSR are preserved around the callback. original_rsp is the unmodified
 * caller frame, not the wrapper's copied-argument frame. */
struct g6r_registers {
    uint64_t r15,r14,r13,r12,rbp,rbx,r11,r10,r9,r8,rdi,rsi,rdx,rcx,rax,flags;
    uint64_t helper_return,kind,original_rsp;
};
struct g6r_recipe {
    uint64_t call_rsp,caller,owner,args[9];
    uint8_t desc[14],clear[16];
    uint16_t reserved;
    uint32_t extra,kind,complete;
};
struct g6r_retired;
struct g6r_hooks {
    struct g6sr_context *sr;
    struct g6g_state *gi;
    const struct g6g_map *gi_map;
    const struct g6g_api *gi_api;
    void *user;
    /* Returns existing host proof, never inferred from allocator entry/return.
     * G6G_ALLOCATOR_THREAD|G6G_RESOURCES_IDLE permit freeing old allocations.
     * Without proof resize/release unpublishes and retires, without freeing.
     * Host sets hooks->unsafe before returning to forbid any bank mutation
     * when CPU exclusion itself is unproven; this is distinct from GPU idle.
     * Newly created resources have no prior GPU references and can be created
     * in the actual native allocator thread regardless of this old-work proof. */
    unsigned (*lifecycle_guards)(void *user,unsigned kind);
    int (*sr_original_defined)(void *user);
    void (*on_ready)(void *user,unsigned kind,struct g6sr_context *,struct g6g_state *);
    /* Small CPU retirement nodes; distinct from GPU resources. Required before
     * enable_create so an unproven resize/exit can retire without freeing. */
    void *(*node_alloc)(void *user,size_t);
    void (*node_free)(void *user,void *);
    struct g6r_retired *retired;
    /* Null uses native FS:[0]. Test callback avoids touching native TLS. */
    uintptr_t (*tls)(void *user);
    uint32_t enable_create,lock,kind,suppress,count,overflow,guards,unsafe;
    uint64_t scope_tls,scope_rsp,layout,dropped,completed,retired_count,untracked_retired;
    int32_t sr_result,gi_result;
    struct g6g_plan plan;
    struct g6r_recipe captures[G6R_CAPTURE_COUNT];
    /* Append-only: the caller RBP before the wrapped native prologue. Valid
     * with scope_rsp while lifecycle_guards runs; never the wrapper's frame. */
    uint64_t scope_rbp;
};

/* Configure before publishing hooks; never rebind while a callback is active.
 * Caller zero-initializes hooks and both bank modules, supplies their native
 * maps/APIs, CPU staging alloc/free callbacks, and verified lifecycle proof.
 * enable_create=0 captures recipes without creating resources. */
void g6r_configure(struct g6r_hooks *);
void g6r_event(unsigned,const struct g6r_registers *);
int g6r_build_gi_plan(struct g6r_hooks *);
/* Only a host-proven GPU idle boundary may collect; no implicit polling. */
int g6r_collect(struct g6r_hooks *,unsigned guards);

/* All six displaced prologues are identical whole instructions, with no
 * RIP-relative operands. Root installer must signature-check each range and
 * include every range in suspend/RIP protection before publishing patches. */
#define G6R_RESOURCE_ENTRIES(X) \
 X(1,"sr-allocator",g6r_sr_alloc,0x67263f0ull,0x67263fcull,"\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54") \
 X(2,"gi-allocator",g6r_gi_alloc,0x66fedb0ull,0x66fedbcull,"\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54") \
 X(3,"texture-constructor",g6r_texture,0x1fc6540ull,0x1fc654cull,"\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54") \
 X(4,"buffer-constructor",g6r_buffer,0x29d58d0ull,0x29d58dcull,"\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54") \
 X(5,"sr-release",g6r_sr_release,0x67296c0ull,0x67296ccull,"\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54") \
 X(6,"gi-release",g6r_gi_release,0x6701de0ull,0x6701decull,"\x55\x48\x89\xe5\x41\x57\x41\x56\x41\x55\x41\x54")
#define G6R_DECLARE(kind,tag,symbol,entry,resume,bytes) void symbol(void);
G6R_RESOURCE_ENTRIES(G6R_DECLARE)
#undef G6R_DECLARE

_Static_assert(offsetof(struct g6r_registers,kind)==136,"resource entry kind offset");
_Static_assert(offsetof(struct g6r_registers,original_rsp)==144,"resource entry original stack");
