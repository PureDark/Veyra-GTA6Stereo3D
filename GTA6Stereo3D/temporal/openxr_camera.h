#pragma once
#include "camera_control.h"
/* Local camera axes are right, up, back in metres, as in OpenXR LOCAL.
 * All matrices here use the game's row-vector convention. */
static inline void g6xr_mul(float out[16],const float a[16],const float b[16]){
    float tmp[16];
    for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j){
        float v=0;for(unsigned k=0;k<4;++k)v+=a[4*i+k]*b[4*k+j];tmp[4*i+j]=v;
    }
    for(unsigned i=0;i<16;++i)out[i]=tmp[i];
}
static inline void g6xr_rigid_inverse(float out[16],const float in[16]){
    for(unsigned i=0;i<3;++i){
        for(unsigned j=0;j<3;++j)out[4*i+j]=in[4*j+i];
        out[4*i+3]=0;
    }
    for(unsigned i=0;i<3;++i)out[12+i]=-(in[12]*out[i]+in[13]*out[4+i]+in[14]*out[8+i]);
    out[15]=1;
}
static inline void g6xr_local(float m[16],const struct g6a_vr_pose* vr,unsigned e){
    const float* q=vr->rotation[e];float x=q[0],y=q[1],z=q[2],w=q[3];
    m[0]=1-2*(y*y+z*z);m[1]=2*(x*y+z*w);m[2]=2*(x*z-y*w);m[3]=0;
    m[4]=2*(x*y-z*w);m[5]=1-2*(x*x+z*z);m[6]=2*(y*z+x*w);m[7]=0;
    m[8]=2*(x*z+y*w);m[9]=2*(y*z-x*w);m[10]=1-2*(x*x+y*y);m[11]=0;
    for(unsigned j=0;j<3;++j)m[12+j]=vr->position[e][j];m[15]=1;
}
