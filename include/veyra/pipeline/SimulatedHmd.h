#pragma once
#include "OpenXrViews.h"
#include <optional>
namespace veyra::pipeline {
struct SimulatedHmdSettings {
    bool enabled=false;
    unsigned profile=0,motion=0,ipdMm=64,recenter=0;
    bool vrik=false;
    bool operator==(const SimulatedHmdSettings&)const=default;
};
// A pose source only: no sockets, OpenXR loader, runtime, or graphics resources.
// Sampled by the existing camera worker, using the same session/nonce/sequence.
class SimulatedHmd {
    SimulatedHmdSettings settings_{};
    uint64_t start_=0,space_=0,sample_=0;
public:
    std::optional<XrCameraPair> locate(const SimulatedHmdSettings& settings,uint64_t nowUs){
        if(!settings.enabled){settings_=settings;return {};}
        if(settings.profile>1||settings.motion>3||settings.ipdMm>100||!nowUs)return {};
        if(settings!=settings_||!space_){settings_=settings;start_=nowUs;++space_;}
        const double seconds=double(nowUs>=start_?nowUs-start_:0)*1e-6;
        constexpr double pi=3.14159265358979323846;
        const float wave=float(std::sin(seconds*2*pi/8));
        const bool translate=settings.motion==1||settings.motion==3;
        const float yaw=settings.motion>=2?wave*float(20*pi/180):0;
        const float c=std::cos(yaw),s=std::sin(yaw);
        const std::array<float,3> centre{translate?wave*.15f:0,translate?wave*.06f:0,translate?wave*-.08f:0};
        // Nominal symmetric mock frusta, not xrLocateViews calibration.
        // Quest 3 uses 110H/96V; Pico 4's single 105-degree spec is approximated as 105H/105V.
        const float tx=std::tan(float((settings.profile?105:110)*pi/360));
        const float ty=std::tan(float((settings.profile?105:96)*pi/360));
        XrCameraPair pair;pair.space=space_;pair.sample=++sample_;pair.time=int64_t(nowUs)*1000;
        for(unsigned e=0;e<2;++e){
            const float offset=(e?1.f:-1.f)*settings.ipdMm*.0005f;
            pair.eye[e].orientation={0,std::sin(yaw*.5f),0,std::cos(yaw*.5f)};
            pair.eye[e].position={centre[0]+offset*c,centre[1],centre[2]-offset*s};
            pair.eye[e].tangent={-tx,tx,-ty,ty};
        }
        return pair;
    }
};
}
