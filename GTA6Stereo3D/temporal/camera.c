#include "camera.h"
static float absf(float f){return f<0?-f:f;}
static float value(const uint32_t* p){union {uint32_t u;float f;} x={*p};return x.f;}
static void copy(uint32_t* d,const void* source,unsigned words){const uint32_t* p=source;while(words--)*d++=*p++;}
static int finite(uint32_t v){return (v&0x7f800000u)!=0x7f800000u;}
int g6t_camera_capture(uint32_t out[256],const unsigned char* v,const uint32_t previous[256],const uint32_t dims[4],uint64_t taa,int reset){
    for(unsigned i=0;i<256;++i)out[i]=0;
    if(!v)return 0;
    copy(out+16,v+0x40,48);copy(out+112,v+0x708,2);copy(out+116,v+0x6d0,4);
    const uint32_t* extent=(const uint32_t*)(v+0x720);
    if(!finite(extent[0])||!finite(extent[1])||!dims[0]||!dims[1])goto invalid;
    if(absf(value(extent)-(float)dims[0])>.5f||absf(value(extent+1)-(float)dims[1])>.5f)goto invalid;
    for(unsigned i=16;i<64;++i)if(!finite(out[i]))goto invalid;
    for(unsigned i=112;i<120;++i)if(!finite(out[i]))goto invalid;
    const uint32_t* p=out+32;
    if(value(p)<.05f||value(p)>100||value(p+5)<.05f||value(p+5)>100||value(p+11)!=-1||value(p+15)!=0||value(p+14)<=0)goto invalid;
    for(unsigned i=0;i<16;++i)if(i!=0&&i!=5&&i!=8&&i!=9&&i!=10&&i!=11&&i!=14&&p[i]!=0)goto invalid;
    // The native perspective aspect is a lens parameter (+0x6dc), independent
    // of the pixel extent. HMD frusta are intentionally packed anamorphically.
    const uint32_t* aspect=(const uint32_t*)(v+0x6dc);
    if(value(out+116)<=0||value(out+117)<=value(out+116)||!finite(*aspect)||
       value(aspect)<.05f||value(aspect)>20.f||absf(value(p+5)/value(p)-value(aspect))>.02f)goto invalid;
    /* Verify an affine inverse pair; a shadow/minimap or torn camera is rejected. */
    for(unsigned row=0;row<4;++row)for(unsigned col=0;col<4;++col){
        float sum=0;for(unsigned k=0;k<4;++k)sum+=value(out+16+row*4+k)*value(out+48+k*4+col);
        if(absf(sum-(row==col?1.f:0.f))>.01f)goto invalid;
    }
    out[0]=0x324d4143;out[1]=2;out[2]=1|4|8|16;out[3]=1024;out[5]=(uint32_t)taa;out[6]=(uint32_t)(taa>>32);
    out[9]=dims[0];out[10]=dims[1];out[124]=reset?1:0;
    if(!reset&&(previous[2]&1)&&previous[5]==(uint32_t)(taa-1)&&previous[6]==(uint32_t)((taa-1)>>32)&&previous[9]==dims[0]&&previous[10]==dims[1]){
        out[2]|=2;out[7]=previous[5];out[8]=previous[6];copy(out+64,previous+16,48);copy(out+114,previous+112,2);
    }
    copy(out+G6A_BASE_VIEW,out+16,32);copy(out+G6A_LEFT_VIEW,out+16,32);copy(out+G6A_RIGHT_VIEW,out+16,32);
    g6a_put64(out+G6A_RENDER,taa);out[G6A_EYE]=G6A_MONO;
    if(out[2]&2)g6a_put64(out+G6A_PREVIOUS_RENDER,taa-1);
    return 1;
invalid:
    for(unsigned i=0;i<256;++i)out[i]=0;return 0;
}
void g6t_camera_seal(uint32_t c[256],uint32_t pair,uint64_t taa,uint64_t stamp){
    if(c[0]!=0x324d4143||c[5]!=(uint32_t)taa||c[6]!=(uint32_t)(taa>>32))for(unsigned i=0;i<256;++i)c[i]=0;
    c[4]=pair;c[12]=(uint32_t)stamp;c[13]=(uint32_t)(stamp>>32);
    const unsigned char* bytes=(const unsigned char*)c;uint32_t crc=~0u;
    for(unsigned i=0;i<508;++i){crc^=bytes[i];for(unsigned j=0;j<8;++j)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1)));}
    c[127]=~crc;
    c[G6A_CRC]=g6a_crc(c,1020);
}
