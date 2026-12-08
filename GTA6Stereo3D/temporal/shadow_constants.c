#include "shadow_constants.h"
#include "gi_history_camera.h"

static void copy(void* d,const void* s,unsigned n){
    unsigned char* a=d;const unsigned char* b=s;while(n--)*a++=*b++;
}
static int finite(float f){
    union {float f;uint32_t u;} v={f};return (v.u&0x7f800000u)!=0x7f800000u;
}
static int perspective(const struct g6hc_camera* c){
    const float* p=c->projection;
    for(unsigned i=0;i<16;++i)if(!finite(p[i]))return 0;
    return p[0]>0.f&&p[5]>0.f&&p[1]==0.f&&p[2]==0.f&&p[3]==0.f&&
        p[4]==0.f&&p[6]==0.f&&p[7]==0.f&&p[11]==-1.f&&
        p[12]==0.f&&p[13]==0.f&&p[15]==0.f;
}
int g6sh_constants_build(unsigned char output[0xf0],
                         const unsigned char current_cb[0xf0],
                         const struct g6hc_camera* c,const struct g6hc_camera* p){
#pragma clang fp contract(off)
    float delta[4],rays[12];
    if(!output||!current_cb)return 0;
    int result=g6gc_displacement(delta,c,p);
    if(!result||!perspective(c))return 0;
    const struct g6hc_camera* reference=result==1?p:c;
    if(!perspective(reference))return 0;
    float sx=1.f/reference->projection[0],sy=1.f/reference->projection[5];
    if(!finite(sx)||!finite(sy))return 0;
    /* 661BFA4 / 661BFE1 / 661C026: rows [right*sx, up*sy,
       right*sx*lensJitterX + up*sy*lensJitterY - forward, right*sx].
       1D6A0C7..D7 supplies the transposed pose in relative view +280;
       1D6C556..59A supplies inverse scales and combined lens+jitter. */
    for(unsigned j=0;j<3;++j){
        float x=reference->view[j*4]*sx;
        float y=reference->view[j*4+1]*sy;
        float z=(x*reference->projection[8]+y*reference->projection[9])-
            reference->view[j*4+2];
        if(!finite(x)||!finite(y)||!finite(z))return 0;
        rays[j*4]=x;rays[j*4+1]=y;rays[j*4+2]=z;rays[j*4+3]=x;
    }
    copy(output,current_cb,0xf0);
    copy(output,rays,sizeof(rays));copy(output+0x30,delta,12);
    return result;
}
