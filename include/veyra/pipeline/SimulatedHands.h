#pragma once
#include "G6VrikProtocol.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
namespace veyra::pipeline {
// UI and the existing camera worker share targets only. Mouse movement never
// reconfigures the render graph, changes camera settings or opens a socket.
class SimulatedHands {
public:
    struct State { std::array<g6v_tracking_pose,2> pose{};unsigned selected=0;bool manual=false; };
    static g6v_tracking_pose neutral(unsigned hand){
        g6v_tracking_pose p{};p.position[0]=hand?.24f:-.24f;p.position[1]=p.position[2]=-.34f;p.rotation[3]=1;return p;
    }
    SimulatedHands(){state_.pose={neutral(0),neutral(1)};}
    State state()const{std::lock_guard lock(mutex_);return state_;}
    std::array<g6v_tracking_pose,2> sample(const std::array<g6v_tracking_pose,2>& automatic){
        std::lock_guard lock(mutex_);if(!state_.manual)state_.pose=automatic;return state_.pose;
    }
    void toggle(){std::lock_guard lock(mutex_);state_.selected^=1;}
    void reset(){std::lock_guard lock(mutex_);state_.manual=true;state_.pose[state_.selected]=neutral(state_.selected);}
    void automatic(){std::lock_guard lock(mutex_);state_.manual=false;}
    void drag(bool horizontalPlane,double dx,double dy,bool fine){
        if(!std::isfinite(dx)||!std::isfinite(dy))return;
        std::lock_guard lock(mutex_);state_.manual=true;
        auto& p=state_.pose[state_.selected].position;const float speed=fine?.0002f:.001f;
        // Tracking axes: +X right, +Y up, -Z forward. Qt drag pixels are logical.
        p[0]=std::clamp(p[0]+float(dx)*speed,-.85f,.85f);
        if(horizontalPlane)p[2]=std::clamp(p[2]+float(dy)*speed,-.95f,.45f);
        else p[1]=std::clamp(p[1]-float(dy)*speed,-.85f,.35f);
    }
private:
    mutable std::mutex mutex_;
    State state_{};
};
inline SimulatedHands& simulatedHands(){static SimulatedHands value;return value;}
}
