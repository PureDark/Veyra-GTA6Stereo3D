#include "wire.h"
#include "camera_control.h"
static uint32_t crc32(const void* ptr,unsigned size){
    const unsigned char* b=ptr;uint32_t c=~0u;
    while(size--){c^=*b++;for(unsigned j=0;j<8;++j)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}
    return ~c;
}
void g6t_tag(uint32_t out[32],unsigned kind,uint32_t pair){
    for(unsigned i=0;i<32;++i)out[i]=0;
    out[0]=0x37443647;out[1]=7|(kind<<8);out[2]=pair;out[8]=1920|(1080u<<16);out[14]=1;out[31]=crc32(out,124);
}
void g6t_headers(struct g6t_root* r,uint32_t pair,unsigned profile,uint64_t taa,uint64_t stamp){
    uint32_t* h=r->header;
    h[0]=0x37443647;h[1]=0x207;h[2]=pair;h[3]=r->dims[0];h[4]=r->dims[1];h[5]=G6T_WIDTH;h[6]=G6T_HEIGHT;
    h[7]=r->dims[2];h[8]=r->dims[3];h[9]=G6T_PAYLOAD;h[10]=G6T_PAYLOAD;h[11]=256;h[12]=G6T_BLOCKS;
    // Bit 23 is unused for positive device depth in [0,1]. Format 0x...21
    // carries UI coverage there, preserving every representable valid depth.
    // Old receivers reject the new format rather than decode flagged depth.
    const unsigned single=r->reserved[0]==1;
    if(single){h[0]=0x38443647;h[1]=0x308;}
    unsigned ui=r->snapshot&&r->ui[0]&&r->camera[G6A_COLOR]==2;
    unsigned ped=single&&r->ped_pixels&&taa&&r->ped_render==taa&&g6a_u64(r->camera+G6A_RENDER)==taa&&
        r->ped_eye<=G6A_MONO&&r->ped_eye==r->camera[G6A_EYE];
    h[13]=0x00071820u|ui|(ped?6u:0u);h[14]=profile;h[15]=crc32(h,60);
    g6t_tag(r->data_tag,2,pair);g6t_tag(r->color_tag,1,pair);
    for(unsigned kind=0;kind<2;++kind){uint32_t* t=kind?r->color_tag:r->data_tag;
        t[3]=r->camera[2];t[4]=(uint32_t)taa;t[5]=(uint32_t)(taa>>32);t[6]=(uint32_t)stamp;t[7]=(uint32_t)(stamp>>32);
        for(unsigned i=0;i<4;++i)t[9+i]=r->camera[112+i]; // Native projection NDC jitter, not guessed pixel offsets.
        t[13]=r->camera[G6A_MOTION]; // Zero until the native vector convention is verified.
        t[14]=profile;t[15]=ui;
        g6a_put64(t+16,g6a_u64(r->camera+G6A_SESSION));g6a_put64(t+18,g6a_u64(r->camera+G6A_RENDER));
        g6a_put64(t+20,g6a_u64(r->camera+G6A_APPLIED));t[22]=r->camera[G6A_HISTORY];t[23]=r->camera[G6A_CRC];
        t[24]=r->camera[G6A_EYE];g6a_put64(t+25,g6a_u64(r->camera+G6A_PREVIOUS_EYE));t[27]=r->camera[G6A_SETTINGS];
        t[28]=r->camera[G6A_STATUS];t[29]=r->camera[G6A_COLOR];if(single){t[0]=0x38443647;t[1]=0x308;}t[31]=crc32(t,124);
    }
    h=r->metadata;for(unsigned i=0;i<16;++i)h[i]=0;
    h[0]=0x374d3647;h[1]=pair;h[2]=(uint32_t)taa;h[3]=(uint32_t)(taa>>32);
    h[4]=(uint32_t)stamp;h[5]=(uint32_t)(stamp>>32);h[6]=G6T_META_USED;
    h[7]=G6T_CAMERA_BYTES;h[8]=64;h[9]=G6T_CAMERA_COPIES;h[15]=crc32(h,60);
}
