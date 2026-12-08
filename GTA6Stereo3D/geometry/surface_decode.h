#pragma once
#include "query_abi.h"
#include "surface_wire.h"
#include <string.h>
/* Decode only the private completed hit, never dereference the live BLAS again. */
static inline int g6s_finite(float x){uint32_t u;memcpy(&u,&x,4);return (u&0x7f800000u)!=0x7f800000u;}
static inline uint64_t g6s_hash(const void* p,unsigned n,uint64_t h){
    const unsigned char* b=(const unsigned char*)p;while(n--){h^=*b++;h*=1099511628211ull;}return h;
}
static inline int g6s_decode(const struct g6bq_hit* hit,const float origin[3],struct g6s_face* out){
    static const unsigned char slots[4][3]={{0,1,2},{1,3,2},{2,3,4},{2,4,0}};
    unsigned kind=hit->physical_node&7;
    if(hit->status!=G6BQ_HIT||kind>3)return 0;
    unsigned flags=(hit->leaf[15]>>(kind*8))&255;
    unsigned i=flags&3,j=(flags>>2)&3;if(i>2||j>2||i==j)return 0;
    unsigned order[3]={3-i-j,i,j};float local[15];memcpy(local,hit->leaf,60);
    memset(out,0,sizeof(*out));
    for(unsigned v=0;v<3;++v)for(unsigned axis=0;axis<3;++axis){
        const float* p=local+slots[kind][order[v]]*3;
        const float* m=hit->local_to_world+axis*4;
        float value=m[0]*p[0]+m[1]*p[1]+m[2]*p[2]+m[3]+origin[axis];
        if(!g6s_finite(value)||value < -1000000.f||value>1000000.f)return 0;
        out->vertices[v*3+axis]=value;
    }
    float a[3],b[3],cross[3];for(unsigned k=0;k<3;++k){a[k]=out->vertices[3+k]-out->vertices[k];b[k]=out->vertices[6+k]-out->vertices[k];}
    for(unsigned k=0;k<3;++k)cross[k]=a[(k+1)%3]*b[(k+2)%3]-a[(k+2)%3]*b[(k+1)%3];
    float area=cross[0]*cross[0]+cross[1]*cross[1]+cross[2]*cross[2];if(!g6s_finite(area)||area<1e-14f)return 0;
    /* Local primitive content prevents merging nearby but different sheets.
       Quantized world positions stabilize camera-relative float cancellation;
       full float positions remain in the payload and are checked by the PC. */
    int32_t quantized[9];for(unsigned k=0;k<9;++k){float q=out->vertices[k]*500.f;quantized[k]=(int32_t)(q+(q>=0?.5f:-.5f));}
    uint64_t h=g6s_hash(hit->leaf,64,14695981039346656037ull);
    h=g6s_hash(&kind,4,h);h=g6s_hash(&hit->geometry,4,h);
    out->key[0]=g6s_hash(quantized,sizeof(quantized),h);
    out->key[1]=g6s_hash(quantized,sizeof(quantized),h^0x9e3779b97f4a7c15ull);
    if(!(out->key[0]|out->key[1]))out->key[1]=1;
    return 1;
}
