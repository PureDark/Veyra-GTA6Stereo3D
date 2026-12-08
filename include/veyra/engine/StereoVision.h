#pragma once
#include "DepthStereoSettings.h"
#include <d3d12.h>
#include <memory>
#include <string>
namespace veyra::engine {
// PBZ scanout owns its own display window/queue; preview presentation keeps its queue.
class StereoVision {
public:
    StereoVision();~StereoVision();
    void configure(ID3D12Device*,HWND,const StereoSettings&,bool hdr);
    bool record(ID3D12GraphicsCommandList*,ID3D12Resource*,bool hdr,bool hdr10,uint64_t id);
    void submitted(ID3D12CommandQueue*,ID3D12GraphicsCommandList*);
    void reset(ID3D12GraphicsCommandList*);
    std::wstring status()const;
    void close();
private:struct Impl;std::unique_ptr<Impl> p_;
};
}
