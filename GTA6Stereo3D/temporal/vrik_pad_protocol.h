#pragma once
#include <stdint.h>
#define G6P_CAPABILITY 4096u
#define G6P_PACKET 11u
#define G6P_TIMEOUT_US 200000ull
enum {G6P_L3=2u,G6P_R3=4u,G6P_UP=16u,G6P_RIGHT=32u,G6P_DOWN=64u,G6P_LEFT=128u,
      G6P_L2=256u,G6P_R2=512u,G6P_L1=1024u,G6P_R1=2048u,
      G6P_TRIANGLE=4096u,G6P_CIRCLE=8192u,G6P_CROSS=16384u,G6P_SQUARE=32768u};
#define G6P_BUTTONS (G6P_L3|G6P_R3|G6P_UP|G6P_RIGHT|G6P_DOWN|G6P_LEFT|G6P_L2|G6P_R2|G6P_L1|G6P_R1|G6P_TRIANGLE|G6P_CIRCLE|G6P_CROSS|G6P_SQUARE)
#pragma pack(push,1)
struct g6p_input {
    uint64_t session,client_nonce,sequence,sensor_frame;
    uint32_t settings,enabled,buttons;
    uint8_t sticks[4],triggers[2];uint16_t reserved;
};
#pragma pack(pop)
struct g6p_mailbox {uint64_t guard,received_us;struct g6p_input input;};
static inline int g6p_valid(const struct g6p_input* p){
    return p->enabled<=1&&!p->reserved&&!(p->buttons&~G6P_BUTTONS)&&(!p->enabled||p->sensor_frame);
}
/* ScePadData prefix: u32 buttons, lx/ly/rx/ry, L2/R2. Preserve native input;
 * VR contributes only while fresh and never alters touch, IMU or connection. */
static inline void g6p_merge(void* data,const struct g6p_input* p){
    unsigned char* d=(unsigned char*)data;uint32_t* buttons=(uint32_t*)data;*buttons|=p->buttons;
    for(unsigned i=0;i<4;++i){int v=(int)d[4+i]-128+(int)p->sticks[i]-128;d[4+i]=(unsigned char)(v<-128?0:v>127?255:v+128);}
    for(unsigned i=0;i<2;++i)if(d[8+i]<p->triggers[i])d[8+i]=p->triggers[i];
}
