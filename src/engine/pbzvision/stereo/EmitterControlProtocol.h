#pragma once
#include <array>
#include <cstdint>
#include <span>

namespace pbz::stereo::vision {
// Custom 0955:0007 firmware ABI3/4. All fields are byte-packed; the device's
// EP2 ISR copies the state while its main-loop writer is stopped.
struct EmitterControlState {
    uint8_t abi{},requestedProtocol{},activeProtocol{},actionRevision{},sequence{};
    bool enabled{},buttonDown{},longFired{},modePending{};
    uint16_t wheel{},usbFrame{};
    uint8_t ledTest{};
};
inline constexpr std::array<uint8_t,4> EmitterControlRead{2,0x91,0x20,0};
inline bool ParseEmitterControlState(std::span<const uint8_t> packet,EmitterControlState& state){
    if(packet.size()!=36||packet[0]!=0x91||packet[1]!=0x20)return false;
    const auto p=packet.subspan(4);
    if(p[0]!='P'||p[1]!='B'||p[2]!='Z'||(p[3]!=3&&p[3]!=4)||(p[31]&1)||p[4]>1||p[5]>1||p[6]>1||p[14]>1)return false;
    state.abi=p[3];
    state.requestedProtocol=p[4];state.enabled=p[5]!=0;state.activeProtocol=p[6];state.actionRevision=p[7];
    state.wheel=uint16_t(p[8]|unsigned(p[9])<<8);state.buttonDown=p[10]!=0;state.longFired=p[11]!=0;
    state.usbFrame=uint16_t(p[12]|unsigned(p[13])<<8);state.modePending=p[14]!=0;state.ledTest=p[15];state.sequence=p[31];
    return true;
}
inline int EmitterWheelDelta(uint16_t previous,uint16_t current){
    const auto difference=uint16_t(current-previous);
    return difference<0x8000?int(difference):int(difference)-0x10000;
}
}
