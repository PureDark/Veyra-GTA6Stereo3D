#pragma once
#include "OpenXrViews.h"
#include "GpuPassUtils.h"
#include "G6CameraFrames.h"
#include <memory>
struct PdFgPair;
namespace veyra::pipeline {
// A borrowed observation lives until the next AFW evaluation. The graph records a
// GPU copy into a host-owned slot before submitting that same command list.
struct PdAfwObservation {
    ID3D12Resource *original{},*reconstructed{},*hud{},*realDepth{},*realMotion{},*otherDepth{},*otherMotion{},*coverage{},*transportMask{};
    ID3D12Resource *sharedDepth{},*sharedMotion{},*sharedMask{},*sharedState{};
    unsigned coverageKind{},mode{},realEye{};
    bool mono{},dual{},borrowedCombinedRead{},cold{},unjittered{},clear{};
    ID3D12Resource* eyeDepth[2]{},*eyeMotion[2]{},*eyeReject[2]{};
    float nativeJitterPixels[2]{};
    float view[2][16]{},inverseView[2][16]{},projection[2][16]{},inverseProjection[2][16]{},jitter[2]{};
};
class PdStereoFg {
    struct Impl;std::unique_ptr<Impl> p_;
public:
    PdStereoFg();~PdStereoFg();
    bool initialize(ID3D12Device*,ID3D12CommandQueue*,ID3D12Resource* eye,ID3D12Resource* packed0,ID3D12Resource* packed1,unsigned backend,unsigned multiplier=2,const ComPtr<ID3D12Resource>* allPacked=nullptr,bool useHostNgx=false);
    void bypass(const wchar_t*);
    const PdFgPair* currentSnapshot() const; // borrowed until next observation/reset
    double baseRate()const;
    const wchar_t* status()const;
    bool snapshot(ID3D12GraphicsCommandList*,StateTracker&,ID3D12Fence*,uint64_t completion,
                  const PdAfwObservation&,const g6a_frame&,uint64_t epoch,uint64_t revision,int64_t pts,unsigned colorSpace);
    bool snapshotNative(ID3D12GraphicsCommandList*,StateTracker&,ID3D12Fence*,uint64_t completion,
                        PdAfwObservation&,const std::array<uint32_t,16>& identity,const std::array<uint32_t,12>& info,
                        const g6a_frame*,bool reconstructed,bool reset,uint64_t epoch,uint64_t revision,int64_t pts,unsigned colorSpace);
    bool xrReference(ID3D12GraphicsCommandList*,StateTracker&,const XrCameraPair&);
    bool displayXrGenerated(ID3D12GraphicsCommandList*,StateTracker&,ID3D12Resource* fullSbs,unsigned phase);
    bool packXrReference(ID3D12GraphicsCommandList*,StateTracker&,ID3D12Resource* fullSbs);
    XrCameraPair xrGeneratedViews(unsigned phase=0)const;
    bool recorded(int64_t pts,uint64_t fence)const;
    bool generate(ID3D12Fence*,uint64_t,int64_t lastPublishedPts,int64_t& midpoint);
    int64_t phasePts(unsigned phase) const;
    void resolved(bool valid);
    void pack(ID3D12GraphicsCommandList*,StateTracker&,unsigned slot,unsigned layout,bool swap,ID3D12Resource* validityReadback=nullptr);
};
}
