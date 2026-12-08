#pragma once
#include "veyra/pipeline/GpuPassUtils.h"
#include <bit>
#include <span>

namespace veyra::engine {
// One bounded presentation-owned surface. All dispatch, display and recording
// reads use the same queue; graph/history resources are never modified.
class NativePreviewComposite {
    pipeline::ComputePass pass_;
    pipeline::DescriptorStager stager_;
    Microsoft::WRL::ComPtr<ID3D12Resource> output_;
    std::vector<ID3D12Resource*> inputs_;
    uint32_t width_=0,height_=0;
public:
    ID3D12Resource* output()const{return output_.Get();}
    bool initialize(ID3D12Device* device,std::span<ID3D12Resource* const> inputs,
                    uint32_t width,uint32_t height,DXGI_FORMAT format){
        width_=width;height_=height;inputs_.assign(inputs.begin(),inputs.end());
        std::vector<uint8_t> shader;
        if(!pass_.loadShader("NativePreviewComposite.dxil",shader)||
           !pass_.create(device,shader,UINT(inputs_.size()+1),1,1)||
           !stager_.initialize(device,UINT(inputs_.size())))return false;
        output_=pipeline::makeTexture(device,width,height,format,true);if(!output_)return false;
        for(unsigned i=0;i<inputs_.size();++i){
            D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=inputs_[i]?inputs_[i]->GetDesc().Format:format;
            d.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;d.Texture2D.MipLevels=1;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            stager_.stageSrv(inputs_[i],&d,pass_.heap.Get(),i);
        }
        pipeline::makeUav(device,output_.Get(),format,pipeline::cpuHandleOf(pass_,UINT(inputs_.size())));
        return true;
    }
    void record(ID3D12GraphicsCommandList* list,unsigned input,unsigned badge,unsigned hdrMode,bool original,bool videoHdr=false,bool fullSbs=false){
        pipeline::StateTracker states;auto* source=inputs_.at(input);
        states.transition(list,source,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        states.transition(list,output_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const uint32_t args[8]={width_,height_,badge,hdrMode,unsigned(original),unsigned(videoHdr),unsigned(fullSbs),0};
        pass_.bind(list,reinterpret_cast<const float*>(args),pipeline::gpuHandleOf(pass_,input).ptr,pipeline::gpuHandleOf(pass_,UINT(inputs_.size())).ptr);
        list->Dispatch((width_+15)/16,(height_+15)/16,1);
        states.uavBarrier(list,output_.Get());states.transition(list,source,D3D12_RESOURCE_STATE_COMMON);states.transition(list,output_.Get(),D3D12_RESOURCE_STATE_COMMON);
    }
};
}
