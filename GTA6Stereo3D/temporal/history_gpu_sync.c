#include "history_gpu_sync.h"

static uint32_t* begin(void* context,uint64_t fence,uint32_t ticket,
                       g6sync_reserve_fn reserve,uint32_t words){
    uintptr_t address=(uintptr_t)context;
    if(!address||address>UINTPTR_MAX-G6SYNC_DRAW_BUFFER||!fence||(fence&7)||!ticket||!reserve)return 0;
    return reserve((unsigned char*)context+G6SYNC_DRAW_BUFFER,words);
}
static void wait_acquire(uint32_t* p,uint64_t fence,uint32_t ticket){
    /* Native taa-contract/commands.json dwords 12 and 22. Only function[2:0]
       changes from equal(3) to unsigned >=(5), verified in AMD PAL's gfx9 ME
       WAIT_REG_MEM definition. A newer signal must not strand an older wait.
       Keep the captured engine, memory-space, poll and full-range cache bits. */
    p[0]=0xc0053c00;p[1]=0x15;p[2]=(uint32_t)fence;p[3]=(uint32_t)(fence>>32);
    p[4]=ticket;p[5]=0xffffffff;p[6]=0x19;
    p[7]=0xc0065800;p[8]=0x80000000;p[9]=p[10]=p[11]=p[12]=0;p[13]=0x19;p[14]=0x20380;
}
unsigned g6sync_wait_commands(uint32_t* p,unsigned capacity,uint64_t fence,uint32_t ticket){
    if(!p||capacity<G6SYNC_WAIT_WORDS||!fence||(fence&7)||!ticket)return 0;
    wait_acquire(p,fence,ticket);return G6SYNC_WAIT_WORDS;
}
unsigned g6sync_barrier_commands(uint32_t* p,unsigned capacity,uint64_t fence,uint32_t ticket){
    if(!p||capacity<G6SYNC_BARRIER_WORDS||!fence||(fence&7)||!ticket)return 0;
    /* Native RELEASE_MEM from the same capture at dword 0. Keep the actual
       0x528 event payload; this is not the CB-specific 0x52d path. */
    p[0]=0xc0064900;p[1]=0x528;p[2]=0x20010000;p[3]=(uint32_t)fence;p[4]=(uint32_t)(fence>>32);
    p[5]=ticket;p[6]=p[7]=0;wait_acquire(p+8,fence,ticket);return G6SYNC_BARRIER_WORDS;
}
int g6sync_barrier(void* context,uint64_t fence,uint32_t ticket,g6sync_reserve_fn reserve){
    uint32_t* p=begin(context,fence,ticket,reserve,G6SYNC_BARRIER_WORDS);if(!p)return 0;
    return g6sync_barrier_commands(p,G6SYNC_BARRIER_WORDS,fence,ticket)!=0;
}
int g6sync_wait(void* context,uint64_t fence,uint32_t ticket,g6sync_reserve_fn reserve){
    uint32_t* p=begin(context,fence,ticket,reserve,G6SYNC_WAIT_WORDS);if(!p)return 0;
    return g6sync_wait_commands(p,G6SYNC_WAIT_WORDS,fence,ticket)!=0;
}
