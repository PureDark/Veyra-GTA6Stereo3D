#pragma once
#include "GpuPassUtils.h"
#include "G6CameraFrames.h"
#include "OpenXrViews.h"
#include "veyra/engine/DepthStereoSettings.h"
namespace veyra::gfx { class CommandSlotRing; }
namespace veyra::diagnostics {class GpuTimer;}
namespace veyra::ngx {class NgxCoreHost;}
namespace veyra::pipeline::g6 {class CameraChannel;}
namespace veyra::pipeline {
struct PdAfwObservation;
struct G6AfwOptions {
    bool clearBeforeWarp=false,debug=false;
    float ignoreMotionThreshold=2.5f;
    bool edgeSnap=false;
    bool highQuality=false;
};
class G6AfwPass {
    struct Impl;std::unique_ptr<Impl> p_;
    bool recordMono(ID3D12GraphicsCommandList*,StateTracker&,ID3D12Fence*,uint64_t,ID3D12Resource*,const g6a_frame&,unsigned,bool,bool,bool,const G6AfwOptions&,unsigned,const engine::StereoSettings&,const XrCameraPair*,PdAfwObservation*);
public:
    G6AfwPass();~G6AfwPass();
    bool initialize(ID3D12Device*,ID3D12CommandQueue*,ID3D12Resource* target,ID3D12Resource* depth,ID3D12Resource* motion,ID3D12Resource* uiMask=nullptr,ID3D12Resource* fullPair0=nullptr,ID3D12Resource* fullPair1=nullptr,bool monoModule=false,ngx::NgxCoreHost* srCore=nullptr,unsigned srModel=0,ID3D12Resource* nativeColor=nullptr);
    bool preDlss() const;
    bool record(ID3D12GraphicsCommandList*,StateTracker&,ID3D12Fence*,uint64_t completion,
                ID3D12Resource* target,const g6a_frame&,unsigned mode,unsigned output,bool swap,bool reconstructed,bool reset,const G6AfwOptions& options={},unsigned slot=0,const engine::StereoSettings* settings=nullptr,PdAfwObservation* observation=nullptr,gfx::CommandSlotRing* captureRing=nullptr,const XrCameraPair* monoXr=nullptr);
    // Native AER alternates received source pictures without camera metadata.
    bool recordNative(ID3D12GraphicsCommandList*,StateTracker&,ID3D12Resource*,uint64_t source,
                      unsigned output,bool swap,bool reset,unsigned slot=0);
    void setGpuTimer(diagnostics::GpuTimer*);
    void setSurfaceSource(g6::CameraChannel*);
    bool mono() const;
    bool failed() const;
    void submitted();
    void cancel(); // Only after the host discarded the unsubmitted native list.
};
}
