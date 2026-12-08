#pragma once
#include "SimulatedHmd.h"
#include "G6CameraFrames.h"
#include <memory>
#include <string>
#include <functional>
#include <vector>
#include "surface_wire.h"
namespace veyra::pipeline::g6 {
class CameraChannel {
    struct Impl;std::shared_ptr<Impl> impl_;bool standby_=false;
public:
    struct Status {uint64_t session=0,received=0,rejected=0;uint32_t capabilities=0,vrikReason=0,vrikApplied=0;bool xrApplied=false;int dataMode=-1;bool dataReady=false,dataPending=false;uint32_t dataError=0;uint64_t dataEncoded=0;bool connected=false;int presetAck=-1,presetActive=2;};
    CameraChannel();~CameraChannel();
    CameraChannel(const CameraChannel&)=delete;
    CameraChannel& operator=(const CameraChannel&)=delete;
    bool start(const std::string& ipv4,unsigned port=G6A_PORT,bool standby=false);
    void requestProPreset(bool enabled);
    void stop();
    struct HeadSample {std::array<float,6> eyes{};uint64_t frame=0,time=0;bool valid=false;};
    void xrProvider(std::function<std::optional<XrCameraPair>()>);
    std::optional<XrCameraPair> appliedXr(const g6a_frame&) const;
    void headProvider(std::function<HeadSample()>);
    void control(const g6a_control& state,bool trackHead=false,const SimulatedHmdSettings& simulation={},bool xrVrik=false,const std::array<int,6>& gripPosition={},const std::array<int,6>& gripRotation={});
    void dataMode(uint64_t command,bool enabled);
    Status status() const;
    void surfaceHints(const g6s_hints&);
    std::vector<g6s_packet> surfaces(const g6a_frame&,bool enabled,const std::array<float,2>& eyeOffsets,float convergence);
    std::optional<g6a_frame> find(uint32_t pair,const std::array<uint32_t,12>& info,
                                const std::array<uint32_t,16>& identity) const;
};
}
