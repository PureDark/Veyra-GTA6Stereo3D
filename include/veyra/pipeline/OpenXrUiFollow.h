#pragma once
#include "OpenXrViews.h"
namespace veyra::pipeline {
// A world-space panel follows the predicted head continuously, independently
// of video cadence. Half-life is 80 ms; no angular dead zone or Euler wrapping.
struct XrUiFollow {
    XrEyeCamera head{};
    uint64_t space=0;
    int64_t time=0;
    void reset(){space=0;time=0;}
    XrEyeCamera update(const XrCameraPair& views){
        auto goal=views.eye[0];
        for(unsigned j=0;j<3;++j)goal.position[j]=(views.eye[0].position[j]+views.eye[1].position[j])*.5f;
        // Eyes may be canted. Use the shortest-arc midpoint orientation.
        float sign=0;for(unsigned j=0;j<4;++j)sign+=goal.orientation[j]*views.eye[1].orientation[j];
        float norm=0;for(unsigned j=0;j<4;++j){goal.orientation[j]+=views.eye[1].orientation[j]*(sign<0?-1.f:1.f);norm+=goal.orientation[j]*goal.orientation[j];}
        for(float& v:goal.orientation)v/=std::sqrt(norm);
        if(space!=views.space||!time||views.time<=time||views.time-time>500000000)head=goal;
        else{
            const float a=1.f-std::exp2(-float(views.time-time)*1e-9f/.080f);
            float dot=0;for(unsigned j=0;j<4;++j)dot+=head.orientation[j]*goal.orientation[j];
            if(dot<0){for(float& v:goal.orientation)v=-v;dot=-dot;}
            float from=1-a,to=a;
            if(dot<.9995f){const float angle=std::acos(std::clamp(dot,0.f,1.f));from=std::sin((1-a)*angle)/std::sin(angle);to=std::sin(a*angle)/std::sin(angle);}
            norm=0;
            for(unsigned j=0;j<4;++j){head.orientation[j]=from*head.orientation[j]+to*goal.orientation[j];norm+=head.orientation[j]*head.orientation[j];}
            for(float& v:head.orientation)v/=std::sqrt(norm);
            for(unsigned j=0;j<3;++j)head.position[j]+=a*(goal.position[j]-head.position[j]);
        }
        space=views.space;time=views.time;
        auto panel=head;const auto& q=head.orientation;
        // Local -Z is one metre in front; the quad's +Z normal faces the user.
        panel.position[0]-=2*(q[0]*q[2]+q[3]*q[1]);
        panel.position[1]-=2*(q[1]*q[2]-q[3]*q[0]);
        panel.position[2]-=1-2*(q[0]*q[0]+q[1]*q[1]);
        return panel;
    }
};
}
