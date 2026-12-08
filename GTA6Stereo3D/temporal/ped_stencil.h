#pragma once
#include <stdint.h>

// TAA params[2] is a view. Its own T# is at +0x18. Following its parent
// instead would sample the same D32_FLOAT resource as params[1].
static int ped_view(uint64_t depth,uint64_t view,uint32_t desc[8]){
    if(view<0x100000000ull||view>=0x4000000000ull||(view&7)||view==depth)return 0;
    if(*(const uint64_t*)(view+8)!=*(const uint64_t*)(depth+8))return 0;
    uint64_t address=*(const uint64_t*)(view+0x18);
    if(address<0x100000000ull||address>=0x4000000000ull||(address&3))return 0;
    for(unsigned i=0;i<8;++i)desc[i]=((const volatile uint32_t*)address)[i];
    unsigned width=(((desc[2]&4095u)<<2)|((desc[1]>>30)&3))+1;
    unsigned height=((desc[2]>>14)&16383u)+1;
    if(!desc[0]||width!=1920||height!=1080||((desc[1]>>20)&511u)!=5||(desc[3]>>28)!=9)return 0;
    if((desc[3]&7u)!=4&&((desc[3]>>3)&7u)!=4)return 0;
    // R8_UINT contains the physical stencil byte. Make the private R output
    // SRC_X even on a view exposing SRC_X through its Y selector.
    desc[3]=(desc[3]&~7u)|4u;
    return 1;
}
