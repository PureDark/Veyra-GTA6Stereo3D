#pragma once
#include "veyra/engine/SharpenSettings.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include <memory>
namespace veyra::pipeline {
class SharpenPass {
public:
    SharpenPass();
    ~SharpenPass();
    bool initialize(ID3D12Device*,ID3D12CommandQueue*,const engine::SharpenSettings&,uint32_t,uint32_t);
    void refresh(const engine::SharpenSettings&);
    void createViews(ID3D12Device*,DescriptorStager&,ID3D12Resource*,ID3D12Resource*);
    bool dispatch(ID3D12GraphicsCommandList*,StateTracker&,bool hdrWorking);
private:
    struct Runtime;
    std::unique_ptr<Runtime> runtime_;
    engine::SharpenSettings settings_{};
    uint32_t width_=0,height_=0;
    ComputePass prepare_,restore_;
    ComPtr<ID3D12Resource> encoded_,reference_;
    ID3D12Resource* input_=nullptr;
    ID3D12Resource* output_=nullptr;
};
}
