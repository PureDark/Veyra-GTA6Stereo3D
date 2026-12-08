#pragma once
#include "G6CameraProtocol.h"
#include <array>
#include <bit>
#include <cmath>
#include <optional>
#include <algorithm>

namespace veyra::pipeline::g6 {
// CPU transport metadata only. No graphics resource mapping or GPU waits.
inline bool validCameraFrame(const g6a_frame& f) {
    const auto* t=f.tag;const auto* c=f.camera;
    if(!((t[0]==0x37443647&&t[1]==0x107)||(t[0]==0x38443647&&t[1]==0x308))||t[31]!=g6a_crc(t,124)||
       c[0]!=0x324d4143||c[1]!=2||c[3]!=1024||c[255]!=g6a_crc(c,1020)||
       c[127]!=g6a_crc(c,508)||(c[2]&29)!=29||!g6a_u64(c+G6A_SESSION)||
       t[2]!=c[4]||t[3]!=c[2]||g6a_u64(t+6)!=g6a_u64(c+12)||t[13]!=c[G6A_MOTION]||g6a_u64(t+4)!=g6a_u64(c+5)||t[23]!=c[255]||
       g6a_u64(t+16)!=g6a_u64(c+G6A_SESSION)||g6a_u64(t+18)!=g6a_u64(c+G6A_RENDER)||
       g6a_u64(t+20)!=g6a_u64(c+G6A_APPLIED)||t[22]!=c[G6A_HISTORY]||
       t[24]!=c[G6A_EYE]||t[24]>G6A_MONO||g6a_u64(t+25)!=g6a_u64(c+G6A_PREVIOUS_EYE)||
       t[27]!=c[G6A_SETTINGS]||t[28]!=c[G6A_STATUS]||t[29]!=c[G6A_COLOR]||c[G6A_MOTION_HISTORY]>G6A_MOTION_SAME_EYE_COMPOSED)return false;
    for(unsigned i=16;i<64;++i)if(!std::isfinite(std::bit_cast<float>(c[i])))return false;
    for(unsigned i=G6A_BASE_VIEW;i<240;++i)if(!std::isfinite(std::bit_cast<float>(c[i])))return false;
    return c[9]==1920&&c[10]==1080;
}
// STATUS describes the legacy AFW eye-application check, not the native
// camera capture above. With game camera control disabled, scene copies may
// report MISMATCH while CAM2 still contains their exact mono view/projection.
// Admit only known inactive states with no applied-eye ownership; keep every
// packet, frame-identity and captured-camera check.
inline bool validTrackedMonoCameraFrame(const g6a_frame& f){
    return validCameraFrame(f)&&f.camera[G6A_EYE]==G6A_MONO&&f.camera[G6A_STATUS]==1&&
        f.camera[G6A_PROJECTION_MODE]==G6A_OPENXR_MONO&&g6a_u64(f.camera+G6A_APPLIED)&&g6a_u64(f.camera+142);
}
inline bool validMonoCameraFrame(const g6a_frame& f) {
    if(validTrackedMonoCameraFrame(f))return true;
    if(!validCameraFrame(f)||f.camera[G6A_EYE]!=G6A_MONO||g6a_u64(f.camera+G6A_APPLIED))return false;
    const unsigned status=f.camera[G6A_STATUS];
    return status==0||status==2||status==3||status==4;
}
class CameraFrames {
    struct Entry {g6a_frame frame{};uint64_t received=0;bool used=false;};
    std::array<Entry,64> entries_{};
    uint64_t session_=0,newest_=0;
public:
    void reset(uint64_t session=0){entries_={};session_=session;newest_=0;}
    bool insert(const g6a_frame& frame,uint64_t now) {
        if(!validCameraFrame(frame)||g6a_u64(frame.tag+16)!=session_)return false;
        const uint64_t render=g6a_u64(frame.tag+18);
        if(newest_>render&&newest_-render>=entries_.size())return false;
        auto& e=entries_[render%entries_.size()];
        // Retry duplicates cannot refresh the lifetime or replace conflicting facts.
        if(e.used&&g6a_u64(e.frame.tag+18)==render)return std::equal(std::begin(frame.tag),std::end(frame.tag),std::begin(e.frame.tag));
        e={frame,now,true};newest_=std::max(newest_,render);return true;
    }
    std::optional<g6a_frame> find(uint32_t pair,const std::array<uint32_t,12>& info,
                                const std::array<uint32_t,16>& identity,uint64_t now) const {
        if(g6a_u64(identity.data()+1)!=session_)return {};
        const uint64_t render=g6a_u64(identity.data()+3);
        const auto& e=entries_[render%entries_.size()];
        if(!e.used||now<e.received||now-e.received>250000||pair!=e.frame.tag[2]||
           !std::equal(info.begin(),info.end(),e.frame.tag+3)||
           !std::equal(identity.begin(),identity.end(),e.frame.tag+15))return {};
        return e.frame;
    }
};
}
