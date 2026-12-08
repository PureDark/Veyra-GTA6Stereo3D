#pragma once
#include <Windows.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <memory>
#include "NvidiaExposureTiming.h"
#include "EmitterControlProtocol.h"

namespace pbz::stereo::vision {
struct CustomEmitterTransport;
// Original NvStUSB pipes remain supported. ABI3/4 dual-protocol firmware shares
// one WinUSB connection with the background physical-control reader.
class Emitter {
public:
    // Match the 240 Hz exposure window used by the optically verified bridge.
    // NVIDIA alternates at 120 Hz, XPAND at 240 Hz; this is not the sync period.
    static constexpr float OpenDurationMicroseconds=1000000.f/240.f;
    ~Emitter(){Close();}
    static std::vector<std::wstring> Devices();
    static bool ReadControls(EmitterControlState&,DWORD& error);
    static bool SetControlEnabled(bool enabled,DWORD& error);
    static bool SetControlProtocol(unsigned protocol,DWORD& error);
    static std::vector<std::vector<uint8_t>> Configuration(float hz=120.f);
    bool Open(unsigned protocol=0,unsigned syncHz=0);
    bool SetSyncRate(unsigned syncHz);
    bool SyncEnabled(); // Refresh firmware's enabled/protocol gate before warm-up.
    bool Eye(unsigned eye);
    static std::array<uint8_t,8> Waveforms(bool blank);
    static std::array<uint8_t,8> ExposurePacket(float durationUs);
    static std::array<uint8_t,8> ConfirmedPacket(unsigned eye,double remainingUs,int protocolTag=-1);
    bool SetBlanked(bool blank);
    bool SupportsConfirmedExposure();
    // Qualified PID 0007 firmware: one confirmed exposure per authorization.
    bool ConfigureConfirmedExposure();
    HRESULT ConfirmedEye(unsigned eye,int64_t displayedQpc,float offsetUs,float durationUs=ConfirmedDurationMicroseconds);
    static constexpr double ConfirmedDurationMicroseconds=ExposureTiming::DefaultDuration;
    void Close();
    DWORD Error() const{return error_;}
    uint64_t Writes() const{return writes_;}
    // Host-side transport timestamps only, not firmware/optical acknowledgement.
    struct CommandTiming {int64_t begin{},packet{},end{};double remainingUs{};};
    const CommandTiming& LastCommandTiming()const{return commandTiming_;}
private:
    std::shared_ptr<CustomEmitterTransport> custom_;
    CommandTiming commandTiming_;
    HANDLE control_=INVALID_HANDLE_VALUE,sync_=INVALID_HANDLE_VALUE;
    DWORD error_{};
    uint64_t writes_{};
    bool pid0007_{};
    int protocolTag_=-1;
    float confirmedDuration_=ConfirmedDurationMicroseconds;
    bool Write(HANDLE,const void*,DWORD);
};
}
