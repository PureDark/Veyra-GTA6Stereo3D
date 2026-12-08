#include "history_camera.h"
static void copy(void* d,const void* p,unsigned n){unsigned char* a=d;const unsigned char* b=p;while(n--)*a++=*b++;}
static int finite(float f){union {float f;uint32_t u;} v={f};return (v.u&0x7f800000u)!=0x7f800000u;}
static float scalar(uint32_t bits){union {uint32_t u;float f;} v={bits};return v.f;}
static int camera_ok(const struct g6hc_camera* c){
    if(!c||!c->generation||!c->owner||c->eye>1||!c->width||!c->height)return 0;
    for(unsigned i=0;i<16;++i)if(!finite(c->view[i])||!finite(c->projection[i]))return 0;
    for(unsigned i=0;i<3;++i)if(!finite(scalar(c->origin[i])))return 0;
    return finite(c->jitter[0])&&finite(c->jitter[1]);
}
int g6hc_capture(struct g6hc_camera* out,const void* pointer,uint64_t generation,uint64_t owner,unsigned eye,uint32_t history,uint32_t settings){
    if(!out||!pointer)return 0;
    const unsigned char* v=pointer;struct g6hc_camera c={0};
    copy(c.view,v+0x280,64);copy(c.projection,v+0x2c0,64);copy(c.origin,v+0x400,16);copy(c.jitter,v+0x708,8);
    float size[2];copy(size,v+0x720,8);
    if(!finite(size[0])||!finite(size[1])||size[0]<1||size[1]<1||size[0]>16384||size[1]>16384)return 0;
    c.width=(uint32_t)size[0];c.height=(uint32_t)size[1];c.generation=generation;c.owner=owner;c.eye=eye;c.history=history;c.settings=settings;
    if(!camera_ok(&c))return 0;copy(out,&c,sizeof(c));return 1;
}
static void multiply(float out[16],const float a[16],const float b[16]){
    for(unsigned row=0;row<4;++row)for(unsigned col=0;col<4;++col){
        float s=0;for(unsigned k=0;k<4;++k)s+=a[row*4+k]*b[k*4+col];out[row*4+col]=s;
    }
}
int g6hc_build(unsigned char output[480],const unsigned char current_cb[480],const struct g6hc_camera* c,const struct g6hc_camera* p){
    if(!output||!current_cb||!camera_ok(c))return 0;
    int warm=camera_ok(p)&&p->generation<c->generation&&p->owner==c->owner&&p->eye==c->eye&&
        p->history==c->history&&p->settings==c->settings&&p->width==c->width&&p->height==c->height;
    float view[16],projection[16],product[16];
    copy(view,warm?p->view:c->view,64);copy(projection,warm?p->projection:c->projection,64);
    if(warm){
        float delta[3];
        for(unsigned j=0;j<3;++j)delta[j]=scalar(c->origin[j])-scalar(p->origin[j]);
        // Match native VPSUBW before signed conversion, including cell wrap.
        // e7a080..c3: X/Y cell scale=32; Z is an ordinary float component.
        for(unsigned j=0;j<2;++j){
            uint16_t bits=(uint16_t)((uint16_t)(c->origin[3]>>(j*16))-(uint16_t)(p->origin[3]>>(j*16)));
            int cell=bits>=0x8000?(int)bits-0x10000:bits;delta[j]+=(float)cell*32.f;
        }
        for(unsigned col=0;col<3;++col)for(unsigned row=0;row<3;++row)view[12+col]+=delta[row]*p->view[row*4+col];
        // Native previous projection uses the current raster's normalized
        // jitter with the previous lens; preserve that convention privately.
        projection[8]+=c->jitter[0]-p->jitter[0];projection[9]+=c->jitter[1]-p->jitter[1];
    }
    multiply(product,view,projection);
    for(unsigned i=0;i<16;++i)if(!finite(view[i])||!finite(projection[i])||!finite(product[i]))return 0;
    copy(output,current_cb,480);copy(output+0xe0,view,64);copy(output+0x120,projection,64);copy(output+0x1a0,product,64);
    return warm?1:2;
}
static int previous_clip(float result[16],const struct g6hc_camera* c,const struct g6hc_camera* p,int previous_raster){
    /* Reuse the reviewed native origin rebase. Eye equality is only a CB
       history policy; this transform intentionally targets the adjacent eye. */
    struct g6hc_camera adjacent=*p;adjacent.eye=c->eye;
    unsigned char cb[480]={0},previous[480];
    if(g6hc_build(previous,cb,c,&adjacent)!=1)return 0;
    float vp[16],old[16],aug[4][8],inverse[16];
    multiply(vp,c->view,c->projection);
    if(previous_raster){float view[16];copy(view,previous+0xe0,64);multiply(old,view,p->projection);}
    else copy(old,previous+0x1a0,64);
    for(unsigned r=0;r<4;++r)for(unsigned j=0;j<8;++j)aug[r][j]=j<4?vp[r*4+j]:(j-4==r?1.f:0.f);
    for(unsigned col=0;col<4;++col){
        unsigned pivot=col;float best=aug[col][col];if(best<0)best=-best;
        for(unsigned r=col+1;r<4;++r){float v=aug[r][col];if(v<0)v=-v;if(v>best){best=v;pivot=r;}}
        if(!finite(best)||best<1e-10f)return 0;
        if(pivot!=col)for(unsigned j=0;j<8;++j){float v=aug[col][j];aug[col][j]=aug[pivot][j];aug[pivot][j]=v;}
        float reciprocal=1.f/aug[col][col];for(unsigned j=0;j<8;++j)aug[col][j]*=reciprocal;
        for(unsigned r=0;r<4;++r)if(r!=col){float factor=aug[r][col];for(unsigned j=0;j<8;++j)aug[r][j]-=factor*aug[col][j];}
    }
    for(unsigned r=0;r<4;++r)for(unsigned col=0;col<4;++col)inverse[r*4+col]=aug[r][col+4];
    multiply(result,inverse,old);
    for(unsigned i=0;i<16;++i)if(!finite(result[i]))return 0;
    return 1;
}
int g6hc_previous_zw(float out[8],const struct g6hc_camera* c,const struct g6hc_camera* p){
    if(!out||!camera_ok(c)||!camera_ok(p)||c->owner!=p->owner||c->history!=p->history||c->settings!=p->settings||c->width!=p->width||c->height!=p->height||c->generation!=p->generation+1)return 0;
    float result[16];if(!previous_clip(result,c,p,0))return 0;
    for(unsigned col=0;col<2;++col)for(unsigned row=0;row<4;++row){float v=result[row*4+col+2];if(!finite(v))return 0;out[col*4+row]=v;}
    return 1;
}
int g6hc_same_eye_xyw(float out[12],const struct g6hc_camera* c,const struct g6hc_camera* p){
    if(!out||!camera_ok(c)||!camera_ok(p)||c->eye!=p->eye||c->generation!=p->generation+2)return 0;
    float result[16];if(!previous_clip(result,c,p,0))return 0;
    for(unsigned col=0;col<3;++col)for(unsigned row=0;row<4;++row)
        out[col*4+row]=result[row*4+(col==2?3:col)];
    return 1;
}
int g6hc_adjacent_xyw(float out[12],const struct g6hc_camera* c,const struct g6hc_camera* p){
    if(!out||!camera_ok(c)||!camera_ok(p)||c->generation!=p->generation+1)return 0;
    float result[16];if(!previous_clip(result,c,p,1))return 0;
    for(unsigned col=0;col<3;++col)for(unsigned row=0;row<4;++row)
        out[col*4+row]=result[row*4+(col==2?3:col)];
    return 1;
}
