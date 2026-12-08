#pragma once
#include "../Frame.h"
#include "../NativeScanoutApi.h"
#include <string>
#include "NvidiaExposureTiming.h"
#include "NvidiaColor.h"
#include "PairTimeline.h"
namespace pbz::stereo::vision {
struct Snapshot {
    bool active{},ready{},failed{};
    double gameFps{},pairFps{};
    std::string status;
    uint64_t published{},consumed{},outputUpdates{},repeatedOutputs{},selectedFrameId{},usbWrites{},displaySamples{},displayGaps{};
    uint64_t phaseMismatches{};
    uint64_t unguardedPhaseMismatches{};
    uint64_t recoveryEntries{},recoveryResumes{},cachedPresents{},gpuDraws{},guardedSyncs{};
    uint64_t displayedLeft{},displayedRight{};
    bool recovering{},emitterGuarded{};
    uint64_t confirmedArms{},confirmedExpired{};
};
struct Target{ID3D12Resource* resource{};D3D12_CPU_DESCRIPTOR_HANDLE rtv{};};
Snapshot ReadSnapshot();
void Unavailable(const char* reason);
double ReportedFGFps();
pd::NativeScanoutCallbacks Callbacks();
void Settings(bool blackFrames,float offsetMicroseconds,bool emitterSwap,float exposureMicroseconds=ExposureTiming::DefaultDuration,bool showRates=false,unsigned protocol=0,unsigned nvidiaSyncHz=120);
#ifdef PBZ_VISION_EXPOSURE_PROBE
void ConfirmedExposureTest(bool enabled);
void TestExposureWidth(float microseconds);
#endif
struct Targets {
    Target real;
    std::array<Target,pd::MaxGeneratedFrames> generated;
    unsigned count{};
};
bool Acquire(const Frame&,UINT width,UINT height,unsigned generated,Targets&,const PairContentTiming* timing=nullptr);
inline bool Acquire(const Frame& frame,UINT width,UINT height,bool generated,Target& real,Target& gen){
    Targets targets{};
    const bool ok=Acquire(frame,width,height,unsigned(generated),targets);
    real=targets.real;gen=targets.generated[0];return ok;
}
void Commit(ID3D12GraphicsCommandList*);
void Submitted(ID3D12CommandQueue*,ID3D12GraphicsCommandList*);
void Reset(ID3D12GraphicsCommandList*);
void Publish(ID3D12GraphicsCommandList*,ID3D12Fence*,uint64_t,bool generated);
void Suspend();
void Shutdown();
}
