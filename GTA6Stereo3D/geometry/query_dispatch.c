#include "query_dispatch.h"
#include "query_abi.h"
#include "query_shader_data.h"
unsigned g6bq_commands(uint32_t* p,unsigned capacity,uint64_t shader,uint64_t root,unsigned rays){
    if(!p||capacity<G6BQ_DISPATCH_WORDS||!shader||(shader&255)||!root||(root&15)||
       !rays||rays>G6BQ_MAX_RAYS)return 0;
    unsigned i=0;
    p[i++]=0xc0027600;p[i++]=0x20c;p[i++]=(uint32_t)(shader>>8);p[i++]=(uint32_t)(shader>>40);
    p[i++]=0xc0027600;p[i++]=0x212;p[i++]=G6BQ_RSRC1;p[i++]=G6BQ_RSRC2;
    p[i++]=0xc0017600;p[i++]=0x228;p[i++]=G6BQ_RSRC3;
    p[i++]=0xc0037600;p[i++]=0x207;p[i++]=64;p[i++]=1;p[i++]=1;
    /* Default HSA ABI reserves four unused private buffer SGPRs even with
       scratch disabled. Kernarg pointer MUST be s4:s5, unlike motion kernels. */
    p[i++]=0xc0067600;p[i++]=0x240;
    p[i++]=0;p[i++]=0;p[i++]=0;p[i++]=0;
    p[i++]=(uint32_t)root;p[i++]=(uint32_t)(root>>32);
    p[i++]=0xc0031500;p[i++]=(rays+63)/64;p[i++]=1;p[i++]=1;p[i++]=5;
    return i;
}
