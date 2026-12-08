#pragma once
#include "SimulatedHmd.h"
#include "G6VrikProtocol.h"
#include "SimulatedHands.h"
namespace veyra::pipeline {
inline g6v_tracking simulatedBody(const g6a_control& c,const std::optional<XrCameraPair>& views,const SimulatedHmdSettings& settings){
    g6v_tracking t{};t.session=c.session;t.client_nonce=c.client_nonce;t.sequence=c.sequence;t.settings=c.settings;
    if(!settings.enabled||!settings.vrik||!c.enabled||!c.head_valid||!views)return t;
    t.enabled=1;t.valid=7;t.sensor_frame=views->sample;
    for(unsigned j=0;j<3;++j)t.pose[0].position[j]=(views->eye[0].position[j]+views->eye[1].position[j])*.5f;
    for(unsigned j=0;j<4;++j)t.pose[0].rotation[j]=views->eye[0].orientation[j];
    const double phase=std::fmod(double(c.client_time)*1e-6,8.0)*.7853981633974483;
    for(unsigned e=0;e<2;++e){
        const float wave=settings.motion?float(std::sin(phase+e*1.57079632679)):0;
        auto& hand=t.pose[e+1];hand.position[0]=(e?1.f:-1.f)*(.24f+wave*.06f);
        hand.position[1]=-.34f+wave*.08f;hand.position[2]=-.34f-wave*.06f;
        hand.rotation[0]=std::sin(wave*.12f);hand.rotation[3]=std::cos(wave*.12f);
    }
    const auto hands=simulatedHands().sample({t.pose[1],t.pose[2]});
    t.pose[1]=hands[0];t.pose[2]=hands[1];
    if(!g6v_tracking_valid(&t))t.enabled=0;
    return t;
}
}
