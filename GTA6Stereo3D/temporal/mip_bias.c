#include "mip_bias.h"
unsigned g6t_mip_begin(struct g6t_mip_scope* s,void* context,int enabled,uint32_t target){
    s->context=0;
    if(!enabled)return 0;
    if(!context||(target&0x80000000u)==0||(target&0x7fffffffu)>0x40000000u)return 2;
    volatile uint32_t* p=context;
    // Both native TAA extents are 1080p in the verified bypass path. The 4K
    // reconstruction target belongs to Veyra, not this native output field.
    if(p[0x44/4]!=1920||p[0x48/4]!=1080||p[0x4c/4]!=1920||p[0x50/4]!=1080||p[0xa8/4]>3)return 2;
    s->context=context;s->mode=p[0xa8/4];s->effective=p[0xac/4];s->manual=p[0xb0/4];s->target=target;
    s->restricted=((volatile unsigned char*)context)[0xb4];
    // Let the original TAA2U implementation rebuild its declared samplers.
    // The unrestricted native setting includes material samplers 0x4b0/0x520;
    // the restricted setting affects only the separate flagged sampler group.
    p[0xa8/4]=2;p[0xb0/4]=target;((volatile unsigned char*)context)[0xb4]=0;
    return 1;
}
uint32_t g6t_mip_end(struct g6t_mip_scope* s){
    if(!s->context)return 0;
    volatile uint32_t* p=s->context;uint32_t effective=p[0xac/4];
    // Preserve a setting changed by another participant during the call.
    if(p[0xa8/4]==2&&p[0xb0/4]==s->target&&!((volatile unsigned char*)s->context)[0xb4]){
        p[0xa8/4]=s->mode;p[0xac/4]=s->effective;p[0xb0/4]=s->manual;
        ((volatile unsigned char*)s->context)[0xb4]=s->restricted;
    }
    s->context=0;return effective;
}
