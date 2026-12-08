#pragma once
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/ngx/DlssSrBackend.h"
#include "veyra/ngx/NgxCoreHost.h"
#include <array>
#include "G6CameraProtocol.h"
#include <memory>
namespace veyra::pipeline {
// Render-resolution reconstruction is independent of the video SR stage.
// The graph supplies its process/device NGX host; this pass never Init/Shutdowns NGX.
class NativeDlssCapture;
class NativeDlssPass {
public:
    NativeDlssPass();
    ~NativeDlssPass();
    void captureSubmitted(ID3D12Fence*,uint64_t);
    bool initialize(ID3D12Device*,ID3D12GraphicsCommandList*,ngx::NgxCoreHost*,unsigned model,
                    ID3D12Resource* color,ID3D12Resource* depth,ID3D12Resource* motion,ID3D12Resource* table,ID3D12Resource* uiMask=nullptr);
    bool dispatch(ID3D12GraphicsCommandList*,StateTracker&,bool reset,bool paired,unsigned pair,
                  const std::array<uint32_t,12>& info,const std::array<uint32_t,16>& identity={},const g6a_frame* facts=nullptr,bool prepareOnly=false,bool separateUi=false);
    ID3D12Resource* nativeColor()const{return color_.Get();}
    bool release();
    void invalidate() { previous_={};rawFrame_=0;guidesReady_=false;reconstructed_=false; }
    ID3D12Resource* uiColor() const { return uiColor_.Get(); }
    bool guidesReady() const { return guidesReady_; }
    ID3D12Resource* depth() const { return depth_.Get(); }
    ID3D12Resource* motion() const { return motion_.Get(); }
    ID3D12Resource* historyMask() const { return mask_.Get(); }
    bool reconstructed() const { return reconstructed_; }
    std::array<uint32_t,4> extents() const { return reconstructed_ ? std::array<uint32_t,4>{createDesc_.inputWidth,createDesc_.inputHeight,createDesc_.outputWidth,createDesc_.outputHeight} : std::array<uint32_t,4>{}; }
    ID3D12Resource* diagnosticState() const { return states_[activeEye_].Get(); }
    uint64_t evaluations() const { return backend_[0].evaluateCount()+backend_[1].evaluateCount()+backend_[2].evaluateCount(); }
private:
    bool clearUi(ID3D12GraphicsCommandList*,StateTracker&);
    bool createEye(ID3D12GraphicsCommandList*,unsigned eye);
    std::unique_ptr<NativeDlssCapture> capture_;
    ngx::NgxCoreHost* core_=nullptr;
    std::array<NVSDK_NGX_Parameter*,3> params_{};
    std::array<ngx::DlssSrBackend,3> backend_;
    ngx::DlssSrBackend::CreateDesc createDesc_{};
    DescriptorStager stager_;
    ComputePass prepare_,validate_,maskPass_,resolve_,uiClear_;
    ComPtr<ID3D12Resource> color_,depth_,motion_,mask_,blocks_,output_,resolved_,uiColor_;
    ID3D12Resource* uiMask_=nullptr;
    std::array<ID3D12Resource*,4> inputs_{};
    std::array<ComPtr<ID3D12Resource>,3> states_;
    unsigned activeEye_=2;
    ComPtr<ID3D12Resource> rawCurrent_,previousRaw_,previousDepth_;
    std::array<std::array<float,34>,3> previousCamera_{};
    std::array<bool,3> previous_{};
    std::array<uint64_t,3> previousFrame_{};
    uint64_t session_=0,rawFrame_=0;uint32_t history_=0,motionHistory_=0;
    bool separateUi_=false;
    bool guidesReady_=false,reconstructed_=false,lastPrepareOnly_=false;
};
}
