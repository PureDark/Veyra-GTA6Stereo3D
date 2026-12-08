#ifndef G6_GI_EYE_HISTORY_H
#define G6_GI_EYE_HISTORY_H
#include <stddef.h>
#include <stdint.h>

/* Reviewed PS5 binary only; native constructors/destructors are SysV, also
   when the standalone tests are compiled with the Windows host ABI. */
#if defined(__clang__) || defined(__GNUC__)
#define G6G_NATIVE __attribute__((sysv_abi))
#else
#error GI native calls require a compiler supporting sysv_abi
#endif
enum { G6G_GROUPS=13, G6G_HANDLES=68 };
enum g6g_result {
    G6G_OK=1, G6G_ARGUMENT=-1, G6G_PLAN=-2, G6G_CONTEXT=-3,
    G6G_ALLOCATION=-4, G6G_ALIAS=-5, G6G_BUSY=-6, G6G_TOKEN=-7,
    G6G_NOT_READY=-8, G6G_SEED=-9
};
enum g6g_guard {
    G6G_ALLOCATOR_THREAD=1, G6G_RESOURCES_IDLE=2,
    G6G_SERIAL_SCOPE=4, G6G_SAME_EYE_INPUTS=8, G6G_SEED_HOOK=16
};
enum { G6G_RESET_LIFECYCLE=1, G6G_RESET_FORCED=2 };
struct g6g_initial_data { const void *source; uint64_t bytes; void *external; };
typedef void *(G6G_NATIVE *g6g_create_buffer_fn)(uint32_t,uint32_t,uint32_t,
    const struct g6g_initial_data*,uint32_t,uint32_t,uint32_t,uint32_t,void*);
typedef void *(G6G_NATIVE *g6g_create_texture_fn)(uint32_t,uintptr_t,void*,
    const void*,const void*,const struct g6g_initial_data*,uint32_t,const uint32_t*);
typedef void *(G6G_NATIVE *g6g_create_view_fn)(void*,const void*,void*);
typedef void *(G6G_NATIVE *g6g_create_buffer_view_fn)(void*,uint32_t*,void*);
typedef uint32_t (G6G_NATIVE *g6g_linear_bytes_fn)(const void*,uint32_t,uint32_t);
typedef void (G6G_NATIVE *g6g_release_fn)(void*);
struct g6g_api {
    g6g_create_buffer_fn buffer;
    g6g_create_texture_fn texture;
    g6g_create_buffer_view_fn buffer_view;
    g6g_create_view_fn view,special_view;
    g6g_linear_bytes_fn linear_bytes;
    g6g_release_fn release_buffer,release_texture,release_d0;
    g6g_release_fn release_view,release_special_view;
    /* Templates: 9EB0C60, 9EADB60, 9EBCFB0, 9EAC1B0, 9EAA710. */
    const unsigned char *view_template[5];
    void *user;
    void *(*stage_alloc)(void*,size_t);
    void (*stage_free)(void*,void*);
    size_t max_stage_bytes;
};
struct g6g_recipe {
    uint32_t count;
    unsigned char desc[14],seen;
};
struct g6g_plan { uint64_t layout; struct g6g_recipe group[G6G_GROUPS]; };
struct g6g_cpu {
    int32_t index,sequence,published,warmup,countdown;
    unsigned char continuity,valid,reset;
    unsigned char vector[16],rows[48];
};
struct g6g_map {
    volatile uintptr_t *alias[G6G_HANDLES];
    volatile int32_t *index,*sequence,*published,*warmup,*countdown;
    volatile unsigned char *continuity,*valid,*reset,*vector,*rows;
    /* Eligibility and fixed configuration are deliberately not banked. */
};
struct g6g_eye {
    uintptr_t handle[G6G_HANDLES];
    struct g6g_cpu cpu;
    unsigned seed_needed;
};
struct g6g_state {
    struct g6g_eye eye[2];
    struct g6g_map map;
    struct g6g_api api;
    uint64_t layout,token,last_token,last_reset;
    unsigned ready,busy,active,seeded;
};
struct g6g_retired {
    uintptr_t handle[G6G_HANDLES];
    struct g6g_api api;
    unsigned ready;
};

/* Address helpers do not dereference game memory. The host must validate the
   exact binary/function signatures before using the PS5 map/API. */
void g6g_ps5_map(struct g6g_map*);
void g6g_ps5_api(struct g6g_api*);
uintptr_t g6g_alias_address(unsigned index);
unsigned g6g_group_start(unsigned group);
unsigned g6g_group_roles(unsigned group);
void g6g_plan_init(struct g6g_plan*,uint64_t layout);
/* Capture actual native constructor inputs for BOTH ping-pong slots. owner_va
   is the destination global's address, not the allocated owner. Optional
   EFFB0 may be completely absent; partial/mismatched captures fail closed. */
int g6g_plan_texture(struct g6g_plan*,uintptr_t owner_va,const void *desc14);
int g6g_plan_buffer(struct g6g_plan*,uintptr_t owner_va,uint32_t count,
                    uint32_t stride,uint32_t kind,uint32_t flags,uint32_t mode,
                    uint32_t format_a,uint32_t format_b);
/* Zero-initialize state once. create borrows original eye0 and independently
   creates eye1. Failure publishes nothing and releases only owned objects.
   stage_alloc/free must provide CPU memory valid during synchronous native
   initialization; no GPU handles/default views may be freed by these callbacks. */
int g6g_create(struct g6g_state*,const struct g6g_map*,const struct g6g_api*,
               const struct g6g_plan*,unsigned guards);
/* Host-serialized scope starts BEFORE native advance and ends AFTER every
   GI/SR CPU consumer/worker has finished recording. Aliases remain installed
   between scopes. Same-eye CB+MV overrides and the seed hook are host work.
   token is the confirmed unique source generation, NOT a TAA/display counter.
   Successful end(submitted=1) records submission, not GPU completion. */
int g6g_begin(struct g6g_state*,unsigned eye,uint64_t token,uint64_t layout,unsigned guards);
int g6g_seed_previous(struct g6g_state*,uint64_t token,void *native_local_rows48);
int g6g_end(struct g6g_state*,uint64_t token,unsigned submitted);
/* Global events must reach both eyes. Monotonic event ids deduplicate repeats.
   FORCED invalid preserves countdown; LIFECYCLE sets the native init value 4.
   A reset during a scope invalidates current globals too. */
int g6g_reset(struct g6g_state*,uint64_t event,unsigned kind);
/* Joined CPU boundary, no live recording scope. Restore borrowed eye0 without
   freeing either bank; this does not assert GPU completion. */
int g6g_suspend(struct g6g_state*,uint64_t event);
/* Native lifecycle at a joined CPU boundary but without a GPU-idle proof:
   transfer owned eye1 into a zero-initialized retirement node, restore eye0,
   clear state. Retired nodes must remain alive until explicit collection.
   No constructors, destructors or GPU-memory accesses occur in retire. */
int g6g_retire(struct g6g_state*,struct g6g_retired*);
int g6g_collect_retired(struct g6g_retired*,unsigned guards);
/* Before native resize/release: wait for all referencing workers AND GPU work,
   detach (restores eye0), then let the native allocator own its original graph.
   Re-capture the new layout and create again. Foreign aliases reject detach. */
int g6g_detach(struct g6g_state*,unsigned guards);
#endif
