// SPDX-License-Identifier: GPL-3.0-only
// Register setup / MEC release template adapted from src/fg_runtime.c,
// HSgod/ps5-fpsunlocker-gta6 @ ec646b1a22a1738fcdc319aa2df30934c78770d4.
#include "commands.h"
static unsigned release(uint32_t* p,uint64_t a,uint32_t n,uint32_t event){
    p[0]=0xc0064900;p[1]=event;p[2]=0x20010000;p[3]=(uint32_t)a;p[4]=(uint32_t)(a>>32);p[5]=n;p[6]=p[7]=0;return 8;
}
unsigned g6t_graphics_signal(uint32_t p[8],uint64_t a,uint32_t n){return release(p,a,n,0x06200504);}
unsigned g6t_graphics_wait(uint32_t p[7],uint64_t a,uint32_t n){
    p[0]=0xc0053c00;p[1]=0x13;p[2]=(uint32_t)a;p[3]=(uint32_t)(a>>32);p[4]=n;p[5]=~0u;p[6]=10;return 7;
}
static unsigned dispatch(uint32_t* p,uint64_t shader,uint64_t root,unsigned x,unsigned y){
    unsigned n=0;
    p[n++]=0xc0027602;p[n++]=0x20c;p[n++]=(uint32_t)(shader>>8);p[n++]=(uint32_t)(shader>>40);
    p[n++]=0xc0027602;p[n++]=0x212;p[n++]=0xc02c01cf;p[n++]=0x984; // 64 VGPRs, Wave64.
    p[n++]=0xc0017602;p[n++]=0x228;p[n++]=0;
    p[n++]=0xc0037602;p[n++]=0x207;p[n++]=8;p[n++]=8;p[n++]=1;
    p[n++]=0xc0037602;p[n++]=0x215;p[n++]=0;p[n++]=~0u;p[n++]=~0u;
    p[n++]=0xc0027602;p[n++]=0x219;p[n++]=~0u;p[n++]=~0u;
    p[n++]=0xc0027602;p[n++]=0x240;p[n++]=(uint32_t)root;p[n++]=(uint32_t)(root>>32);
    p[n++]=0xc0031502;p[n++]=x;p[n++]=y;p[n++]=1;p[n++]=5;return n;
}
unsigned g6t_commands(uint32_t p[512],uint64_t root,uint64_t encode,uint64_t marker,uint64_t producer,uint64_t done,uint32_t ticket,int marker_only){
    const unsigned single=(unsigned)marker_only&4;marker_only&=3;
    unsigned n=g6t_graphics_wait(p,producer,ticket);p[0]|=2; // shader_type=compute
    if(marker_only!=1){
        // Distinct interpass fences: a prior pass's ticket cannot satisfy the
        // next wait early. Temporary color staging uses the unpresented data
        // slot, then completes before the final data encoder overwrites it.
        const unsigned offset[3]={0x2000,0x2800,0x2c00};
        for(unsigned pass=0;pass<3;++pass){
            if(marker_only>=2&&pass==1)continue; // Native TAA already staged exact pixels.
            if(marker_only==3&&pass==2)continue; // Final native pass owns Color TL; never overwrite it with TAA input.
            n+=dispatch(p+n,encode+offset[pass],root,pass?241:127,pass?136:1);
            uint64_t fence=done+8+pass*8;
            n+=release(p+n,fence,ticket,0x06000528);
            unsigned at=n;n+=g6t_graphics_wait(p+n,fence,ticket);p[at]|=2;
        }
        n+=dispatch(p+n,encode+(single?0x3400:0),root,single?480:960,270);
    }else n+=dispatch(p+n,marker,root,384,1);
    n+=release(p+n,done,ticket,0x06000528);
    return n;
}
