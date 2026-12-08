#include "veyra/pipeline/NativeDlssPass.h"
#include <bit>
#include <cmath>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include "NativeDlssCapture.h"
namespace veyra::pipeline {
NativeDlssPass::NativeDlssPass()=default;
NativeDlssPass::~NativeDlssPass(){release();}
bool NativeDlssPass::createEye(ID3D12GraphicsCommandList* list,unsigned eye){
    if(backend_[eye].created())return true;
    Status status=Status::Ok;
    if(!params_[eye])params_[eye]=core_->allocateParameters(status);
    return params_[eye]&&backend_[eye].create(*core_,list,params_[eye],createDesc_,status)&&backend_[eye].created();
}
void NativeDlssPass::captureSubmitted(ID3D12Fence* fence,uint64_t value){if(capture_)capture_->submitted(fence,value);}
bool NativeDlssPass::release(){
    capture_.reset();
    bool ok=true;for(unsigned i=0;i<3;++i){ok=backend_[i].release()&&ok;if(core_&&params_[i])core_->destroyParameters(params_[i]);params_[i]=nullptr;}
    core_=nullptr;return ok;
}
bool NativeDlssPass::initialize(ID3D12Device* device,ID3D12GraphicsCommandList* list,ngx::NgxCoreHost* core,unsigned model,
                               ID3D12Resource* color,ID3D12Resource* depth,ID3D12Resource* motion,ID3D12Resource* table,ID3D12Resource* uiMask){
    uiMask_=uiMask;
    core_=core;inputs_={color,depth,motion,table};
    if(core_)capture_=NativeDlssCapture::open();
    color_=makeTexture(device,1920,1080,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    uiColor_=makeTexture(device,1920,1080,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    depth_=makeTexture(device,1920,1080,DXGI_FORMAT_R32_FLOAT,true);
    motion_=makeTexture(device,1920,1080,DXGI_FORMAT_R32G32_FLOAT,true);
    mask_=makeTexture(device,1920,1080,DXGI_FORMAT_R8_UNORM,true);
    blocks_=makeTexture(device,240,135,DXGI_FORMAT_R32_UINT,true);
    for(auto& state:states_)state=makeTexture(device,1,1,DXGI_FORMAT_R32G32_UINT,true);
    if(core_)output_=makeTexture(device,3840,2160,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    if(core_)resolved_=makeTexture(device,3840,2160,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    rawCurrent_=makeTexture(device,1920,1080,DXGI_FORMAT_R32G32_FLOAT,true);
    previousRaw_=makeTexture(device,1920,1080,DXGI_FORMAT_R32G32_FLOAT,true);
    previousDepth_=makeTexture(device,1920,1080,DXGI_FORMAT_R32_FLOAT,false);
    if(!previousDepth_||!uiColor_||!rawCurrent_||!previousRaw_||!color_||!depth_||!motion_||!mask_||!blocks_||!states_[0]||!states_[1]||!states_[2]||(core_&&(!output_||!resolved_))||!stager_.initialize(device,32))return false;
    std::vector<uint8_t> cs;
    if(!prepare_.loadShader("NativeDlssPrepare.dxil",cs)||!prepare_.create(device,cs,14,7,7,48,0,true)||
       !validate_.loadShader("NativeDlssValidate.dxil",cs)||!validate_.create(device,cs,9,2,1,4)||
       !maskPass_.loadShader("NativeDlssMask.dxil",cs)||!maskPass_.create(device,cs,6,1,1,4)||
       (core_&&(!resolve_.loadShader("NativeDlssResolve.dxil",cs)||!resolve_.create(device,cs,12,3,1,4))))return false;
    if(!uiClear_.loadShader("G6UiClear.dxil",cs)||!uiClear_.create(device,cs,2,1,1,4))return false;
    auto srv=[&](ComputePass& p,unsigned slot,ID3D12Resource* r,DXGI_FORMAT fmt,unsigned count=0){
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=fmt;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.ViewDimension=count?D3D12_SRV_DIMENSION_BUFFER:D3D12_SRV_DIMENSION_TEXTURE2D;
        if(count)d.Buffer.NumElements=count;else d.Texture2D.MipLevels=1;
        stager_.stageSrv(r,&d,p.heap.Get(),slot);
    };
    auto uav=[&](ComputePass& p,unsigned slot,ID3D12Resource* r){
        auto h=p.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(slot)*p.increment;
        makeUav(device,r,r->GetDesc().Format,h);
    };
    srv(uiClear_,0,uiColor_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT);uav(uiClear_,1,color);
    srv(prepare_,0,color,DXGI_FORMAT_R16G16B16A16_FLOAT);
    srv(prepare_,1,depth,DXGI_FORMAT_R32_FLOAT,1920*1080);
    srv(prepare_,2,motion,DXGI_FORMAT_R32_FLOAT,1920*1080*2);
    srv(prepare_,3,table,DXGI_FORMAT_R32_FLOAT,4896);
    srv(prepare_,4,previousRaw_.Get(),DXGI_FORMAT_R32G32_FLOAT);
    srv(prepare_,5,uiMask_,DXGI_FORMAT_R32_FLOAT,1920*1080);
    srv(prepare_,6,previousDepth_.Get(),DXGI_FORMAT_R32_FLOAT);
    uav(prepare_,7,color_.Get());uav(prepare_,8,depth_.Get());uav(prepare_,9,motion_.Get());uav(prepare_,10,blocks_.Get());uav(prepare_,11,rawCurrent_.Get());uav(prepare_,12,mask_.Get());uav(prepare_,13,uiColor_.Get());
    for(unsigned eye=0;eye<3;++eye){
        srv(validate_,3*eye,blocks_.Get(),DXGI_FORMAT_R32_UINT);srv(validate_,3*eye+1,table,DXGI_FORMAT_R32_FLOAT,4896);uav(validate_,3*eye+2,states_[eye].Get());
        srv(maskPass_,2*eye,states_[eye].Get(),DXGI_FORMAT_R32G32_UINT);uav(maskPass_,2*eye+1,mask_.Get());
        if(!core_)continue;
        srv(resolve_,4*eye,output_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT);
        srv(resolve_,4*eye+1,color,DXGI_FORMAT_R16G16B16A16_FLOAT);srv(resolve_,4*eye+2,states_[eye].Get(),DXGI_FORMAT_R32G32_UINT);uav(resolve_,4*eye+3,resolved_.Get());
    }
    if(capture_)capture_->prepare({color_.Get(),resolved_.Get(),depth,motion,states_[2].Get(),table,uiMask_,motion_.Get(),mask_.Get()});
    auto& desc=createDesc_;
    desc.inputWidth=1920;desc.inputHeight=1080;desc.outputWidth=3840;desc.outputHeight=2160;
    desc.perfQuality=0;desc.model=model;desc.lowResolutionMotion=true;desc.depthInverted=true;
    // Ordinary mono DLSS does not allocate two unused stereo feature histories.
    // Each native eye gets its own NGX feature on its first accepted frame.
    char pre[8]{};GetEnvironmentVariableA("PDDIBR_PRE_DLSS",pre,sizeof(pre));
    return !core_||pre[0]!='0'||createEye(list,2);
}
bool NativeDlssPass::dispatch(ID3D12GraphicsCommandList* list,StateTracker& tracker,bool reset,bool paired,unsigned pair,const std::array<uint32_t,12>& info,const std::array<uint32_t,16>& identity,const g6a_frame* facts,bool prepareOnly,bool separateUi){
    if(separateUi_!=separateUi){invalidate();reset=true;separateUi_=separateUi;}
    if(prepareOnly!=lastPrepareOnly_){invalidate();reset=true;lastPrepareOnly_=prepareOnly;}
    reconstructed_=guidesReady_=false;
    const bool stereo=identity[9]<2&&identity[13]==1;
    const unsigned eye=stereo?identity[9]:2,convention=info[10];
    const uint64_t session=g6a_u64(identity.data()+1),frame=g6a_u64(identity.data()+3);
    const unsigned motionHistory=stereo&&facts?facts->camera[G6A_MOTION_HISTORY]:G6A_MOTION_ADJACENT;
    if(session_!=session||history_!=identity[7]||motionHistory_!=motionHistory){invalidate();session_=session;history_=identity[7];motionHistory_=motionHistory;reset=true;}
    // Unknown MV units cannot join alternating-eye histories. Preserve the
    // native source until the game's vector convention is measured.
    if(stereo&&(!facts||convention<1||convention>2)){invalidate();return true;}
    // A capture may present the same source frame repeatedly. Do not accumulate
    // a mono DLSS history twice or replace its first reconstructed observation.
    if(!stereo&&paired&&!reset&&previous_[2]&&frame&&frame==previousFrame_[2]){
        guidesReady_=true;
        if(!core_||prepareOnly)return true;
        tracker.transition(list,resolved_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        tracker.transition(list,inputs_[0],D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(inputs_[0],resolved_.Get());
        tracker.transition(list,resolved_.Get(),D3D12_RESOURCE_STATE_COMMON);
        tracker.transition(list,inputs_[0],D3D12_RESOURCE_STATE_COMMON);
        activeEye_=2;reconstructed_=true;return clearUi(list,tracker);
    }
    if(core_&&!prepareOnly&&!createEye(list,eye))return false;
    const uint64_t predecessor=stereo?g6a_u64(identity.data()+10):(frame?frame-1:uint64_t(pair-1));
    const bool flowContinuous=stereo&&facts&&rawFrame_==g6a_u64(facts->camera+G6A_PREVIOUS_RENDER)&&rawFrame_!=0;
    reset|=!previous_[eye]||!paired||previousFrame_[eye]!=predecessor||(stereo&&((motionHistory==G6A_MOTION_ADJACENT&&!flowContinuous)||!(facts->camera[2]&2u)));
    activeEye_=eye;auto* state=states_[eye].Get();
    auto& backend=backend_[eye];auto* params=params_[eye];
    // Transport carries the RH row-vector projection's P20/P21 terms,
    // not its post-divide NDC displacement. clip.w = -view.z, so the
    // raster shift is (-P20*width/2, +P21*height/2), in DLSS pixel axes.
    const float jx=-std::bit_cast<float>(info[6])*960.f,jy=std::bit_cast<float>(info[7])*540.f;
    paired=paired&&(info[0]&37)==37&&(info[5]&65535)==1920&&(info[5]>>16)==1080&&
        std::isfinite(jx)&&std::isfinite(jy)&&std::abs(jx)<=.501f&&std::abs(jy)<=.501f;
    uint32_t args[48]={uint32_t(reset),uint32_t(paired),pair,identity[8],convention,uint32_t(stereo),uint32_t(flowContinuous),0};
    args[44]=separateUi;
    args[42]=motionHistory;args[43]=facts&&(facts->camera[2]&G6A_RASTER_MOTION);
    if(stereo&&motionHistory==G6A_MOTION_ADJACENT&&facts&&previous_[eye]&&flowContinuous&&(facts->camera[2]&2u)){
        const auto* c=reinterpret_cast<const float*>(facts->camera);
        const auto clipToWorld=glm::make_mat4(c+48)*glm::inverse(glm::make_mat4(c+32));
        const auto toPrevious=glm::make_mat4(c+80)*glm::make_mat4(c+64)*clipToWorld;
        const auto& old=previousCamera_[eye];
        const auto toSameEye=glm::make_mat4(old.data()+16)*glm::make_mat4(old.data())*clipToWorld;
        bool finite=true;for(unsigned i=0;i<16;++i)finite&=std::isfinite(glm::value_ptr(toPrevious)[i])&&std::isfinite(glm::value_ptr(toSameEye)[i]);
        if(finite){
            args[7]=1;std::memcpy(args+8,glm::value_ptr(toPrevious),64);std::memcpy(args+24,glm::value_ptr(toSameEye),64);
            args[40]=std::bit_cast<uint32_t>(-old[32]*960.f);args[41]=std::bit_cast<uint32_t>(old[33]*540.f);
        }else args[6]=0;
    }
    if(uiMask_)tracker.transition(list,uiMask_,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker.transition(list,uiColor_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    for(auto* r:inputs_)tracker.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker.transition(list,previousRaw_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker.transition(list,previousDepth_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker.transition(list,rawCurrent_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    tracker.transition(list,mask_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    for(auto* r:{color_.Get(),depth_.Get(),motion_.Get(),blocks_.Get()})tracker.transition(list,r,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    prepare_.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(prepare_,0).ptr,gpuHandleOf(prepare_,7).ptr);list->Dispatch(240,135,1);
    for(auto* r:{color_.Get(),depth_.Get(),motion_.Get(),blocks_.Get()}){tracker.uavBarrier(list,r);tracker.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);}
    tracker.uavBarrier(list,uiColor_.Get());tracker.transition(list,uiColor_.Get(),D3D12_RESOURCE_STATE_COMMON);
    if(uiMask_)tracker.transition(list,uiMask_,D3D12_RESOURCE_STATE_COMMON);
    if(motionHistory==G6A_MOTION_ADJACENT){
    tracker.uavBarrier(list,rawCurrent_.Get());tracker.transition(list,rawCurrent_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
    tracker.transition(list,previousRaw_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(previousRaw_.Get(),rawCurrent_.Get());
    tracker.transition(list,depth_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
    tracker.transition(list,previousDepth_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(previousDepth_.Get(),depth_.Get());
    tracker.transition(list,depth_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    rawFrame_=paired?frame:0;
    }else rawFrame_=0;
    tracker.transition(list,state,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    validate_.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(validate_,3*eye).ptr,gpuHandleOf(validate_,3*eye+2).ptr);list->Dispatch(1,1,1);
    tracker.uavBarrier(list,state);tracker.transition(list,state,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker.uavBarrier(list,mask_.Get());
    maskPass_.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(maskPass_,2*eye).ptr,gpuHandleOf(maskPass_,2*eye+1).ptr);list->Dispatch(240,135,1);
    tracker.uavBarrier(list,mask_.Get());tracker.transition(list,mask_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    if(core_&&!prepareOnly){
        tracker.transition(list,output_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        ngx::DlssSrBackend::EvalDesc e{};e.color=color_.Get();e.depth=depth_.Get();e.motionVectors=motion_.Get();e.output=output_.Get();
        e.reset=reset;e.jitterOffsetX=paired?jx:0;e.jitterOffsetY=paired?jy:0;e.biasCurrentColorMask=nullptr;
        Status status=Status::Ok;if(!backend.evaluate(list,params,e,status))return false;
        tracker.uavBarrier(list,output_.Get());tracker.transition(list,output_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker.transition(list,resolved_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        resolve_.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(resolve_,4*eye).ptr,gpuHandleOf(resolve_,4*eye+3).ptr);list->Dispatch(480,270,1);
        tracker.uavBarrier(list,resolved_.Get());tracker.transition(list,resolved_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        tracker.transition(list,inputs_[0],D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(inputs_[0],resolved_.Get());
        tracker.transition(list,inputs_[0],D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }
    for(unsigned i=1;i<4;++i)tracker.transition(list,inputs_[i],D3D12_RESOURCE_STATE_COMMON);
    if(capture_)capture_->record(list,tracker,{color_.Get(),resolved_.Get(),inputs_[1],inputs_[2],state,inputs_[3],uiMask_,motion_.Get(),mask_.Get()},
                                  pair,jx,jy,reset,info);
    previous_[eye]=paired;previousFrame_[eye]=frame?frame:pair;guidesReady_=paired;reconstructed_=paired&&core_&&!prepareOnly;
    if(paired&&facts){
        std::memcpy(previousCamera_[eye].data(),facts->camera+16,128);
        std::memcpy(previousCamera_[eye].data()+32,facts->camera+112,8);
    }
    if(core_&&!prepareOnly&&(backend.evaluateCount()==1||backend.evaluateCount()%300==0))
        log::info("native-dlss",std::format("evaluate={} pair={} input=1920x1080 output=3840x2160 jitter=({:.5f},{:.5f}) reset={} paired={}",backend.evaluateCount(),pair,jx,jy,reset,paired));
    return clearUi(list,tracker);
}
bool NativeDlssPass::clearUi(ID3D12GraphicsCommandList* list,StateTracker& tracker){
    if(!separateUi_)return true;
    // Also clear fallback/prepare-only color. Extraction happened before SR,
    // so neither temporal reconstruction nor subsequent warps receive HUD RGB.
    const auto desc=inputs_[0]->GetDesc();const uint32_t args[]={uint32_t(desc.Width),desc.Height,0,0};
    tracker.transition(list,uiColor_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker.transition(list,inputs_[0],D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    uiClear_.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(uiClear_,0).ptr,gpuHandleOf(uiClear_,1).ptr);
    list->Dispatch((args[0]+7)/8,(args[1]+7)/8,1);tracker.uavBarrier(list,inputs_[0]);
    tracker.transition(list,inputs_[0],D3D12_RESOURCE_STATE_COMMON);
    tracker.transition(list,uiColor_.Get(),D3D12_RESOURCE_STATE_COMMON);return true;
}
}
