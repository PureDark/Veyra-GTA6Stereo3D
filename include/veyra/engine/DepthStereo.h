#pragma once
#include <d3d12.h>
#include <filesystem>
#include <memory>
#include "veyra/engine/DepthStereoSettings.h"

namespace veyra::engine {

// All three stages run in order on the same direct queue. The owner submits
// recordInput before evaluate, then submits recordPair before Present.
class DepthStereo {
public:
    struct HeadSample {std::array<float,6> eyes{};uint64_t frame=0,time=0;bool valid=false;};
    static HeadSample trackedHead();
    DepthStereo();
    ~DepthStereo();
    void open(ID3D12Device*, ID3D12CommandQueue*, HWND, const std::filesystem::path& modelDir,
              unsigned width, unsigned height, DXGI_FORMAT, StereoSettings, bool graphPacking=false);
    void openWeaver(ID3D12Device*, HWND, unsigned width, unsigned height, DXGI_FORMAT);
    // The graph owns these stable guidance descriptors for the lifetime of the session.
    void preparePacked(ID3D12Device*, DXGI_FORMAT, ID3D12Resource* even, ID3D12Resource* odd, ID3D12Resource* monoMotion);
    ID3D12Resource* packedMotion() const;
    void recordPacked(ID3D12GraphicsCommandList*, ID3D12Resource* destination, unsigned parity, const StereoSettings&, bool reset, bool useMotion);
    void resize(ID3D12Device*, unsigned width, unsigned height, DXGI_FORMAT);
    void recordInput(ID3D12GraphicsCommandList*, ID3D12Resource* mono, unsigned transfer, bool reset);
    void evaluate();
    void prepareTransportColor(ID3D12Device*, ID3D12Resource*, ID3D12Resource*);
    // Raw R16_UNORM or P010 luma, before transfer conversion; resources enter/leave COMMON.
    void recordTransport(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned slice=0, unsigned pairId=0, bool paired=false, unsigned uploadPitch=0, ID3D12Resource* mixed=nullptr, unsigned mixedPitch=0, bool rgbSingle=false);
    void recordTransportColor(ID3D12GraphicsCommandList*, ID3D12Resource*, unsigned index);
    ID3D12Resource* transportDepth() const;
    ID3D12Resource* transportMotion() const;
    // Paired 1080p binary UI coverage; no extra transport bytes.
    ID3D12Resource* transportUiMask() const;
    ID3D12Resource* transportStatus() const;
    // The target already contains the displayed original. Duplicate it for the active weaver.
    void recordFlatPair(ID3D12GraphicsCommandList*, ID3D12Resource* target, D3D12_CPU_DESCRIPTOR_HANDLE, bool packed=false);
    void recordPair(ID3D12GraphicsCommandList*, ID3D12Resource* target, D3D12_CPU_DESCRIPTOR_HANDLE,
                    const StereoSettings&, bool reset);
private:
    void recordProjection(ID3D12GraphicsCommandList*,ID3D12Resource*,D3D12_CPU_DESCRIPTOR_HANDLE,
                          const StereoSettings&,bool reset,unsigned descriptorBase);
    struct Impl;
    std::unique_ptr<Impl> p_;
};
}
