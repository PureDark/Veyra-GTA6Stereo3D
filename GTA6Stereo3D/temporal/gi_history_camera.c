#include "gi_history_camera.h"
static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const unsigned char* b=p;while(n--)*a++=*b++;}
static int finite(float f){union {float f;uint32_t u;} v={f};return (v.u&0x7f800000u)!=0x7f800000u;}
static float scalar(uint32_t bits){union {uint32_t u;float f;} v={bits};return v.f;}
static int camera_ok(const struct g6hc_camera* c){
    if(!c||!c->generation||!c->owner||c->eye>1||!c->width||!c->height)return 0;
    for(unsigned i=0;i<16;++i)if(!finite(c->view[i]))return 0;
    for(unsigned i=0;i<3;++i)if(!finite(scalar(c->origin[i])))return 0;
    /* Native +400 is the packed camera position and +280 is its relative
       view. Do not silently interpret an unrelated translated viewport. */
    return c->view[3]==0.f&&c->view[7]==0.f&&c->view[11]==0.f&&
        c->view[12]==0.f&&c->view[13]==0.f&&c->view[14]==0.f&&c->view[15]==1.f;
}
int g6gc_displacement(float output[4],const struct g6hc_camera* c,const struct g6hc_camera* p){
#pragma clang fp contract(off)
    if(!output||!camera_ok(c))return 0;
    int warm=camera_ok(p)&&c->generation>=3&&p->generation==c->generation-2&&
        p->owner==c->owner&&p->eye==c->eye&&p->history==c->history&&
        p->settings==c->settings&&p->width==c->width&&p->height==c->height;
    float delta[3]={0,0,0},depth=0;
    if(warm){
        for(unsigned j=0;j<3;++j)delta[j]=scalar(c->origin[j])-scalar(p->origin[j]);
        /* 4B26BF5/BF9 and 4B26CF9..D13: native subtraction wraps each
           packed signed 16-bit cell before conversion, with 32-unit cells. */
        for(unsigned j=0;j<2;++j){
            uint16_t bits=(uint16_t)((uint16_t)(c->origin[3]>>(j*16))-(uint16_t)(p->origin[3]>>(j*16)));
            int cell=bits>=0x8000?(int)bits-0x10000:bits;delta[j]+=(float)cell*32.f;
        }
        /* 1D6A06D / 1D6A0C7..D7: viewport+E0 is column 2 of +280.
           6704B39..B4F multiplies and adds, without a projection or dt. */
        depth=(delta[0]*c->view[2]+delta[1]*c->view[6])+delta[2]*c->view[10];
        if(!finite(delta[0])||!finite(delta[1])||!finite(delta[2])||!finite(depth))return 0;
    }
    copy(output,delta,12);copy(output+3,&depth,4);
    return warm?1:2;
}
int g6gc_build(unsigned char output[544],const unsigned char current_cb[544],
               const struct g6hc_camera* c,const struct g6hc_camera* p){
    float displacement[4];
    if(!output||!current_cb)return 0;
    int result=g6gc_displacement(displacement,c,p);if(!result)return 0;
    copy(output,current_cb,544);copy(output+0x10c,displacement+3,4);copy(output+0x180,displacement,12);
    if(result==2){uint32_t invalid=0;copy(output+0x20,&invalid,4);}
    return result;
}
