#pragma once
#include "veyra/engine/DepthStereoSettings.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace veyra::pipeline {
// CPU-only display pose state. It never advances the source observation clock.
class MonoDibrHead {
    std::array<float,3> origin_{},smooth_{};
    uint64_t frame_=0,time_=0,received_=0,last_=0;
    unsigned recenter_=0;
    bool valid_=false;
public:
    template<class Sample>
    std::array<float,6> update(const engine::StereoSettings& s,const Sample& h,uint64_t now){
        const float ipd=s.physicalEyeSeparationMm*.001f;
        std::array<float,6> result{-ipd*.5f,0,0,ipd*.5f,0,0};
        if(!s.headFollow||s.output!=2){valid_=false;received_=last_=0;return result;}
        bool usable=h.valid&&std::all_of(h.eyes.begin(),h.eyes.end(),[](float v){return std::isfinite(v);});
        std::array<float,3> center{},half{};
        float length=0;
        if(usable){
            for(unsigned a=0;a<3;a++){center[a]=(h.eyes[a]+h.eyes[a+3])*.5f;half[a]=(h.eyes[a+3]-h.eyes[a])*.5f;length+=half[a]*half[a];}
            length=std::sqrt(length);
            usable=length>=.01f&&length<=.075f&&center[2]>=.1f&&center[2]<=2.5f;
        }
        if(usable&&(!received_||h.frame!=frame_||h.time!=time_)){
            frame_=h.frame;time_=h.time;received_=now;
        }
        if(!usable||!received_||now<received_||now-received_>250000){
            valid_=false;last_=0;return result;
        }
        if(!valid_||recenter_!=s.cameraRecenter){origin_=center;smooth_={};valid_=true;recenter_=s.cameraRecenter;last_=now;}
        const float dt=last_&&now>=last_?std::min(float(now-last_)*1e-6f,.25f):0;
        last_=now;
        const float tau=s.headSmoothingPercent*.0015f;
        const float alpha=tau>0?1-std::exp(-dt/tau):1;
        std::array<float,3> desired{};float distance=0;
        for(unsigned a=0;a<3;a++){desired[a]=(center[a]-origin_[a])*(s.headGainPercent*.01f);distance+=desired[a]*desired[a];}
        distance=std::sqrt(distance);const float limit=s.headLimitMm*.001f;
        const float clamp=distance>limit&&distance>0?limit/distance:1;
        for(unsigned a=0;a<3;a++){
            smooth_[a]+=(desired[a]*clamp-smooth_[a])*alpha;
            // Preserve calibrated IPD while retaining the measured eye-line tilt.
            const float tilt=std::min(s.headGainPercent*.01f,1.f);
            const float baseline=(a==0?ipd*.5f:0)*(1-tilt)+half[a]*(ipd*.5f/length)*tilt;
            result[a]=smooth_[a]-baseline;result[a+3]=smooth_[a]+baseline;
        }
        return result;
    }
};
}
