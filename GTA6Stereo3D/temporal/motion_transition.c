#include "motion_transition.h"

typedef void (__attribute__((sysv_abi))*use_fn)(void*,uint8_t,void*,uint64_t,uint16_t);
typedef void (__attribute__((sysv_abi))*sort_fn)(void*,void*,uint64_t);
typedef void (__attribute__((sysv_abi))*emit_fn)(void*,void*,uint32_t);

static int ptr(uint64_t a){return a>=0x100000000ull&&a<0x4000000000ull&&!(a&7);}
static int context_ok(void* context){
    return ptr((uint64_t)context)&&
        *(const uint32_t*)((const uint8_t*)context+G6MT_OPERATION_COUNT)<=G6MT_MAX_OPERATIONS;
}
static int view(uint64_t v,uint64_t* resource,uint64_t* range){
    if(!ptr(v))return 0;
    uint64_t r=*(const uint64_t*)(v+8);
    if(!ptr(r))return 0;
    uint32_t handle=*(const uint16_t*)(r+0x12);
    if(!handle||handle>*(const uint16_t*)0xebbbc50ull)return 0;
    *resource=r;
    *range=*(const uint32_t*)(v+0x12)|((uint64_t)*(const uint16_t*)(v+0x16)<<32);
    return 1;
}
int g6mt_flush(void* context){
    if(!context_ok(context))return 0;
    uint8_t* c=context;
    uint32_t count=*(uint32_t*)(c+G6MT_OPERATION_COUNT);
    if(!count)return 1;
    uint8_t* begin=c+G6MT_OPERATIONS;
    ((sort_fn)0x650b00ull)(begin,begin+(uint64_t)count*G6MT_OPERATION_BYTES,count);
    uint32_t first=0,kind=*(const uint32_t*)begin>>30;
    for(uint32_t i=1;i<count;++i){
        uint32_t next=*(const uint32_t*)(begin+(uint64_t)i*G6MT_OPERATION_BYTES)>>30;
        if(next!=kind){
            ((emit_fn)0x4227e0ull)(c+G6MT_DRAW_CB,begin+(uint64_t)first*G6MT_OPERATION_BYTES,i-first);
            first=i;kind=next;
        }
    }
    ((emit_fn)0x4227e0ull)(c+G6MT_DRAW_CB,begin+(uint64_t)first*G6MT_OPERATION_BYTES,count-first);
    *(uint32_t*)(c+G6MT_OPERATION_COUNT)=0;
    *(uint64_t*)(c+G6MT_OPERATION_AUX)=0;
    return 1;
}
static void use(void* context,uint64_t resource,uint64_t range,uint16_t flags){
    ((uint8_t*)context)[0x12124]=1;
    ((use_fn)0x63f890ull)(context,0,(void*)resource,range,flags);
}
int g6mt_begin(void* context,const void* depth_srv,const void* motion_uav){
    uint64_t depth,drange,motion,mrange;
    if(!context_ok(context)||!view((uint64_t)depth_srv,&depth,&drange)||!view((uint64_t)motion_uav,&motion,&mrange)||depth==motion)return 0;
    use(context,depth,drange,0x83);
    use(context,motion,mrange,0x85);
    return g6mt_flush(context);
}
int g6mt_end(void* context,const void* motion_srv){
    uint64_t motion,range;
    if(!context_ok(context)||!view((uint64_t)motion_srv,&motion,&range))return 0;
    use(context,motion,range,0x83);
    return g6mt_flush(context);
}
