#pragma once
#include "G6VrikProtocol.h"
#include <array>
#include <cmath>
namespace veyra::pipeline {
inline void xrCalibrateHands(g6v_tracking& body,const std::array<int,6>& mm,const std::array<int,6>& degrees){
    using Q=std::array<float,4>;
    auto mul=[](const Q& a,const Q& b){return Q{a[3]*b[0]+a[0]*b[3]+a[1]*b[2]-a[2]*b[1],
        a[3]*b[1]-a[0]*b[2]+a[1]*b[3]+a[2]*b[0],a[3]*b[2]+a[0]*b[1]-a[1]*b[0]+a[2]*b[3],
        a[3]*b[3]-a[0]*b[0]-a[1]*b[1]-a[2]*b[2]};};
    if(!body.enabled)return;
    for(unsigned e=0;e<2;++e){
        auto& hand=body.pose[e+1];Q raw{hand.rotation[0],hand.rotation[1],hand.rotation[2],hand.rotation[3]},adjust{0,0,0,1};
        Q offset{mm[e*3]*.001f,mm[e*3+1]*.001f,mm[e*3+2]*.001f,0};
        offset=mul(mul(raw,offset),Q{-raw[0],-raw[1],-raw[2],raw[3]});
        for(unsigned j=0;j<3;++j){
            hand.position[j]+=offset[j];
            const float half=degrees[e*3+j]*.00872664626f;Q axis{0,0,0,std::cos(half)};axis[j]=std::sin(half);adjust=mul(axis,adjust);
        }
        const auto q=mul(raw,adjust);for(unsigned j=0;j<4;++j)hand.rotation[j]=q[j];
    }
}
}
