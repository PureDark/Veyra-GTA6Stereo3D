#pragma once
#include "G6CameraProtocol.h"
/* Optional body input on the existing camera socket/lease. It never claims a
 * second camera client. Tracking space: OpenXR right/up/back, metres, xyzw. */
#define G6V_CAPABILITY 512u
#define G6V_PACKET 7u
#pragma pack(push,1)
struct g6v_tracking_pose { float position[3],rotation[4]; };
struct g6v_tracking {
    uint64_t session,client_nonce,sequence,sensor_frame;
    uint32_t settings,enabled,valid,reserved;
    struct g6v_tracking_pose pose[3]; /* head centre, left grip, right grip */
};
#pragma pack(pop)
struct g6v_mailbox { uint64_t guard,received_us;struct g6v_tracking input; };
static inline int g6v_tracking_valid(const struct g6v_tracking* t){
    if(t->enabled>1||t->reserved)return 0;
    if(!t->enabled)return 1;
    if(t->valid!=7||!t->sensor_frame)return 0;
    for(unsigned i=0;i<3;++i){
        for(unsigned j=0;j<3;++j)if(!(t->pose[i].position[j]>=-32&&t->pose[i].position[j]<=32))return 0;
        float n=0;for(unsigned j=0;j<4;++j)n+=t->pose[i].rotation[j]*t->pose[i].rotation[j];
        if(!(n>.999f&&n<1.001f))return 0;
        if(i){float d=0;for(unsigned j=0;j<3;++j){float x=t->pose[i].position[j]-t->pose[0].position[j];d+=x*x;}if(!(d<4))return 0;}
    }
    return 1;
}
