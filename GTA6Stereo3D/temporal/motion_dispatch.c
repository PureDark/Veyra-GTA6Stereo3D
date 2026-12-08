#include "motion_dispatch.h"

unsigned g6md_commands(uint32_t* p,unsigned capacity,uint64_t shader,
                       uint64_t root,uint32_t x,uint32_t y){
    if(!p||capacity<G6MD_WORDS||!shader||(shader&255)||!root||(root&15)||!x||!y)return 0;
    unsigned n=0;
    /* AGC 80058E8D0 emits shader_type=0 for SH registers in this DCB.
       Match the established standalone Wave64 encoder's resource settings. */
    p[n++]=0xc0027600;p[n++]=0x20c;p[n++]=(uint32_t)(shader>>8);p[n++]=(uint32_t)(shader>>40);
    p[n++]=0xc0027600;p[n++]=0x212;p[n++]=0xc02c01cf;p[n++]=0x984;
    p[n++]=0xc0017600;p[n++]=0x228;p[n++]=0;
    p[n++]=0xc0037600;p[n++]=0x207;p[n++]=8;p[n++]=8;p[n++]=1;
    p[n++]=0xc0027600;p[n++]=0x240;p[n++]=(uint32_t)root;p[n++]=(uint32_t)(root>>32);
    /* Native DCB helper 80058E370 emits 1500, not MEC's 1502. Initiator 5
       enables compute and forces start=0, with Wave32 disabled. Native's
       additional ORDER_MODE bit6 is ignored by the graphics pipe (AMD PAL). */
    p[n++]=0xc0031500;p[n++]=x;p[n++]=y;p[n++]=1;p[n++]=5;
    return n;
}
void g6md_invalidate(void* context){
    if(!context)return;
    unsigned char* p=context;
    *(uint32_t*)(p+G6MD_USER_DIRTY)=0;
    *(uint64_t*)(p+G6MD_COMPUTE_DIRTY)|=0x700002f0ffull;
    *(uint64_t*)(p+G6MD_LAST_PROGRAM)=0;
}
