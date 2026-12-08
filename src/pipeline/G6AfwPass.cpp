// PDAFWPlugin's CPU-matrix API is consumed unchanged in this isolated adapter.
#include "veyra/pipeline/G6AfwPass.h"
#include <glm/gtc/quaternion.hpp>
#include "veyra/pipeline/AfwRenderDoc.h"
#include "veyra/diagnostics/GpuTimer.h"
#include <PDAFWPlugin.h>
#include "veyra/pipeline/PdStereoFg.h"
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <filesystem>
#include <chrono>
#include <cmath>
#include "veyra/engine/DepthStereo.h"
#include "veyra/pipeline/MonoDibrHead.h"
#include "veyra/pipeline/G6CameraChannel.h"
#include "veyra/pipeline/EnvironmentPreview.h"
#include "veyra/ngx/DlssSrBackend.h"
#include "veyra/ngx/NgxCoreHost.h"
namespace veyra::pipeline {
struct G6AfwPass::Impl {
    ngx::NgxCoreHost* srCore=nullptr;unsigned srModel=0,srDebug=0,srPendingDebug=0;uint64_t srFrame=0,srPendingFrame=0;
    ID3D12Resource* nativeColor=nullptr;
    ngx::DlssSrBackend sr[2];NVSDK_NGX_Parameter* srParams[2]{};ComPtr<ID3D12Resource> srOutput[2];
    decltype(&pd::GetMonoDibrTemporalMask) temporalMask=nullptr;
    HMODULE module=nullptr;pd::RendererAPI* api=nullptr;
    decltype(&pd::InitDevice) init=nullptr;decltype(&pd::InitFrameWarp) create=nullptr;
    decltype(&pd::EvaluateFrameWarp) evaluate=nullptr;decltype(&pd::EvaluatePreDlssFrameWarp) evaluatePreDlss=nullptr;decltype(&pd::ResetFrameWarpHistory) resetHistory=nullptr;
    pd::FrameBufferDesc input;pd::EyeFrameBuffers eyes;pd::CommandContext command{};pd::TextureDesc ui;
    ComPtr<ID3D12Resource> color,depth,motion,packed,uiMask;
    ID3D12Resource* rawDepth=nullptr;ID3D12Resource* rawMotion=nullptr;ID3D12Resource* rawUi=nullptr;
    ID3D12Resource* fullPair[2]{};
    ComputePass rawMeshPreview,prepare,pack,nativePack,afwTemporal,afwSeed,afwNearest,afwFill;
    ComPtr<ID3D12Resource> afwSeeds[2],afwFilledColor,afwFilledDepth,afwFilledMotion;
    ComPtr<ID3D12Resource> afwMotion[2],afwReject[2],afwPreviousDepth[2],afwFilledCoverage;
    glm::mat4 afwPreviousActualVP[2]{glm::mat4(1),glm::mat4(1)},afwPreviousOutputVP[2]{glm::mat4(1),glm::mat4(1)};
    glm::vec2 afwPreviousJitter{0},afwRealJitter[2]{};uint64_t afwRealFrame[2]{},afwRealTime[2]{},afwOutputTime=0;bool afwGuideValid=false;
    bool upscaleAlternating(ID3D12GraphicsCommandList*,StateTracker&,unsigned,unsigned,const pd::CameraData&,pd::FrameBufferDesc&,bool,bool,glm::vec2,uint64_t,uint64_t);
    ComPtr<ID3D12Resource> nativeEyes[2];
    bool nativeActive=false;unsigned nativeValid=0,nativeNextEye=0;
    uint64_t nativeSource=0;
    ComPtr<ID3D12PipelineState> qualityPrepare;
    decltype(&pd::EvaluateVeyraFrameWarp) qualityEvaluate=nullptr;
    decltype(&pd::GetAfwPairCoverage) pairCoverage=nullptr;
    bool lastQuality=false;unsigned lastMode=~0u;
    bool monoModule=false;
    MonoDibrHead monoHead;
    struct Measurement {ComPtr<ID3D12Resource> data;ComPtr<ID3D12Fence> fence;uint64_t completion=0,source=0;};
    Measurement measurements[3];int recordingMeasurement=-1;
    uint64_t lastMeasurement=0;
    struct HoleFeedback {ComPtr<ID3D12Resource> data;ComPtr<ID3D12Fence> fence;uint64_t completion=0;g6s_hints packet{};};
    HoleFeedback holeFeedback[3];int recordingHints=-1;uint64_t hintsReported=0;
    HoleFeedback surfaceFeedback[3];int recordingState=-1;uint64_t stateReadRender=0;
    void collectSurfaceState(){
        for(auto& h:surfaceFeedback)if(h.completion&&h.fence){
            auto done=h.fence->GetCompletedValue();if(done==UINT64_MAX||done<h.completion)continue;
            void* data=nullptr;D3D12_RANGE range{0,163840};
            if(SUCCEEDED(h.data->Map(0,&range,&data))){
                pd::TextureDesc texture;uint64_t stats[6]{};
                const auto result=monoState?monoState(monoHandle,static_cast<const uint32_t*>(data),40960,texture,stats):0;
                if(result)log::info("mono-dibr-cache",std::format("resident={} capacity=40960 gpuCandidates={} accepted={} duplicates={} evicted={} dynamicRemoved={} dynamicRejected={} render={}",stats[0],result-1,stats[1],stats[2],stats[3],stats[4],stats[5],h.packet.render));
                D3D12_RANGE empty{0,0};h.data->Unmap(0,&empty);
            }
            h.completion=0;h.fence.Reset();
        }
    }
    void recordSurfaceState(ID3D12GraphicsCommandList* list,StateTracker& states,ID3D12Fence* fence,uint64_t completion,const pd::MonoDibrEvaluateParams& e){
        pd::TextureDesc texture;
        if(!monoState||(e.renderId>=stateReadRender&&e.renderId<stateReadRender+15)||!monoState(monoHandle,nullptr,0,texture,nullptr)||!texture.native.resource)return;
        for(unsigned i=0;i<3;i++)if(!surfaceFeedback[i].completion){
            auto& h=surfaceFeedback[i];
            if(!h.data){
                ComPtr<ID3D12Device> device;if(FAILED(list->GetDevice(IID_PPV_ARGS(&device))))return;
                D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;
                D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=163840;
                desc.Height=desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&h.data))))return;
            }
            auto* source=reinterpret_cast<ID3D12Resource*>(texture.native.resource.value);
            states.set(source,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);states.transition(list,source,D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION src{},dst{};src.pResource=source;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.pResource=h.data.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint.Footprint={DXGI_FORMAT_R32_UINT,256,160,1,1024};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            states.transition(list,source,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            h.fence=fence;h.completion=completion;h.packet.render=e.renderId;
            recordingState=int(i);stateReadRender=e.renderId;return;
        }
    }
    void collectSurfaceHints(){
        for(auto& h:holeFeedback)if(h.completion&&h.fence){
            const auto completed=h.fence->GetCompletedValue();if(completed==UINT64_MAX||completed<h.completion)continue;
            void* data=nullptr;D3D12_RANGE range{0,1024};
            if(SUCCEEDED(h.data->Map(0,&range,&data))){
                const auto* records=static_cast<const g6s_hint*>(data);h.packet.count=0;
                for(unsigned i=0;i<64;i++)if(records[i].pixel<1920*1080&&records[i].eye<2&&
                    std::isfinite(records[i].tmin)&&records[i].tmin>=0&&records[i].tmin<150&&!records[i].reserved)
                    h.packet.items[h.packet.count++]=records[i];
                D3D12_RANGE written{0,0};h.data->Unmap(0,&written);
                if(surfaceSource)surfaceSource->surfaceHints(h.packet);
                if(h.packet.render>=hintsReported+60){
                    log::info("mono-dibr-hints",std::format("render={} count={} asynchronous=true",h.packet.render,h.packet.count));hintsReported=h.packet.render;
                }
            }
            h.completion=0;h.fence.Reset();
        }
    }
    void recordSurfaceHints(ID3D12GraphicsCommandList* list,StateTracker& states,ID3D12Fence* fence,uint64_t completion,const pd::MonoDibrEvaluateParams& e){
        pd::TextureDesc texture;if(!monoHints||!surfaceSource||!monoHints(monoHandle,texture)||!texture.native.resource)return;
        for(unsigned i=0;i<3;i++)if(!holeFeedback[i].completion){
            auto& h=holeFeedback[i];
            if(!h.data){
                ComPtr<ID3D12Device> device;if(FAILED(list->GetDevice(IID_PPV_ARGS(&device))))return;
                D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;
                D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=1024;
                desc.Height=desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&h.data))))return;
            }
            auto* source=reinterpret_cast<ID3D12Resource*>(texture.native.resource.value);
            states.set(source,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);states.transition(list,source,D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION src{},dst{};src.pResource=source;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.pResource=h.data.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint.Footprint={DXGI_FORMAT_R32_UINT,256,1,1,1024};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            states.transition(list,source,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            h.fence=fence;h.completion=completion;h.packet={};h.packet.session=e.streamId;h.packet.history=uint32_t(e.historyEpoch);h.packet.render=e.renderId;
            recordingHints=int(i);return;
        }
    }

    void collectMeasurements(){
        for(auto& m:measurements)if(m.completion&&m.fence&&m.fence->GetCompletedValue()>=m.completion&&m.fence->GetCompletedValue()!=UINT64_MAX){
            void* data=nullptr;D3D12_RANGE read{0,768};
            if(SUCCEEDED(m.data->Map(0,&read,&data))){
                for(unsigned eye=0;eye<2;eye++){
                    const auto* v=reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(data)+eye*512);
                    std::string histogram;
                    for(unsigned k=8;k<40;k++)histogram+=std::format("{}{}",k==8?"":",",v[k]);
                    log::info("mono-dibr-measure",std::format("render={} eye={} pixels={} live={} rawHoles={} remaining={} L0={} L1={} vehicle={} openBoundary={} meshReal={} meshTemporary={} widthPixelBins=[{}]",
                        m.source,eye,v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[40],v[41],histogram));
                    log::info("mono-dibr-cache",std::format("render={} eye={} patches={} allocationAttempts={} allocationRejected={} displayedCoverage={} provisional={} staticEligible={} validDepth={} farPixels={} texturePages={}",
                        m.source,eye,v[42],v[43],v[44],v[45],v[46],v[47],v[48],v[49],v[50]));
                }
                D3D12_RANGE written{0,0};m.data->Unmap(0,&written);
            }
            m.completion=0;m.fence.Reset();
        }
    }
    void recordMeasurements(ID3D12GraphicsCommandList* list,StateTracker& states,ID3D12Fence* fence,uint64_t completion,const pd::MonoDibrEvaluateParams& e,uint64_t now){
        if(!e.measurements[0].native.resource||!e.measurements[1].native.resource||now-lastMeasurement<500000)return;
        for(unsigned i=0;i<3;i++)if(!measurements[i].completion){
            auto& m=measurements[i];
            if(!m.data){
                ComPtr<ID3D12Device> device;if(FAILED(list->GetDevice(IID_PPV_ARGS(&device))))return;
                D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;
                D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=1024;
                desc.Height=desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&m.data))))return;
            }
            for(unsigned eye=0;eye<2;eye++){
                auto* source=reinterpret_cast<ID3D12Resource*>(e.measurements[eye].native.resource.value);
                states.set(source,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);states.transition(list,source,D3D12_RESOURCE_STATE_COPY_SOURCE);
                D3D12_TEXTURE_COPY_LOCATION src{},dst{};src.pResource=source;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                dst.pResource=m.data.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                dst.PlacedFootprint.Offset=eye*512;dst.PlacedFootprint.Footprint={DXGI_FORMAT_R32_UINT,64,1,1,256};
                list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);states.transition(list,source,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            }
            m.fence=fence;m.completion=completion;m.source=e.renderId;recordingMeasurement=int(i);lastMeasurement=now;return;
        }
    }
    decltype(&pd::GetMonoDibrApiVersion) monoVersion=nullptr;
    decltype(&pd::CreateMonoDibr) monoCreate=nullptr;
    decltype(&pd::EvaluateMonoDibr) monoEvaluate=nullptr;
    decltype(&pd::CompleteMonoDibr) monoComplete=nullptr;
    decltype(&pd::DestroyMonoDibr) monoDestroy=nullptr;
    pd::MonoDibrHandle monoHandle=0;uint64_t monoTicket=0;
    decltype(&pd::SupplyMonoDibrSurfaces) monoSurfaces=nullptr;
    decltype(&pd::GetMonoDibrSurfaceHints) monoHints=nullptr;
    decltype(&pd::SyncMonoDibrSurfaceState) monoState=nullptr;
    g6::CameraChannel* surfaceSource=nullptr;
    ComPtr<ID3D12Resource> semantics;pd::TextureDesc semanticDesc;
    bool loadQuality(ID3D12GraphicsCommandList* list){
        if(qualityPrepare)return true;
        qualityEvaluate=reinterpret_cast<decltype(qualityEvaluate)>(GetProcAddress(module,"EvaluateVeyraFrameWarp"));
        if(!qualityEvaluate){log::error("g6-afw","PDAFWPlugin.dll lacks the Veyra background-history entry point");return false;}
        std::vector<uint8_t> bytes;ComPtr<ID3D12Device> device;
        if(!prepare.loadShader("G6AfwPrepareHQ.dxil",bytes)||FAILED(list->GetDevice(IID_PPV_ARGS(&device))))return false;
        D3D12_COMPUTE_PIPELINE_STATE_DESC desc{};desc.pRootSignature=prepare.rootSig.Get();
        desc.CS={bytes.data(),bytes.size()};
        return SUCCEEDED(device->CreateComputePipelineState(&desc,IID_PPV_ARGS(&qualityPrepare)));
    }
    unsigned width=0,height=0;
    bool hasPedStorage=false;diagnostics::GpuTimer* timer=nullptr;
    uint64_t session=0,render=0;uint32_t history=0,lastEye=2;
    uint64_t evaluations=0,resets=0;
    ~Impl(){for(unsigned eye=0;eye<2;eye++){sr[eye].release();if(srCore&&srParams[eye])srCore->destroyParameters(srParams[eye]);}if(api){if(monoHandle){monoComplete(monoHandle,monoTicket,0);monoDestroy(monoHandle);}api->ReleaseTexture(semanticDesc);api->ReleaseTexture(ui);api->ReleaseTexture(input.color);api->ReleaseTexture(input.depth);api->ReleaseTexture(input.motionVectors);api->Shutdown();}if(module)FreeLibrary(module);}
    static pd::TextureDesc texture(ID3D12Resource* r){
        pd::TextureDesc d;const auto t=r->GetDesc();d.native.resource={pd::GraphicsAPI::D3D12,uint64_t(r)};
        d.info.Width=unsigned(t.Width);d.info.Height=t.Height;d.info.Format=pd::TextureFormat(t.Format);
        d.info.usage=pd::Sampled|pd::Transfer;d.initialState=pd::ResourceAccess::Common;return d;
    }
};
G6AfwPass::G6AfwPass()=default;G6AfwPass::~G6AfwPass()=default;
#include "G6AfwTemporal.inc"
bool G6AfwPass::initialize(ID3D12Device* device,ID3D12CommandQueue* queue,ID3D12Resource* target,ID3D12Resource* rawDepth,ID3D12Resource* rawMotion,ID3D12Resource* rawUi,ID3D12Resource* fullPair0,ID3D12Resource* fullPair1,bool monoModule,ngx::NgxCoreHost* srCore,unsigned srModel,ID3D12Resource* nativeColor){
    auto p=std::make_unique<Impl>();p->monoModule=monoModule;wchar_t exe[32768];const DWORD len=GetModuleFileNameW(nullptr,exe,32768);if(!len||len>=32768)return false;
    const auto path=std::filesystem::path(exe).parent_path()/L"PDAFWPlugin.dll";
    p->module=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);if(!p->module)return false;
    p->init=reinterpret_cast<decltype(p->init)>(GetProcAddress(p->module,"InitDevice"));
    p->pairCoverage=reinterpret_cast<decltype(p->pairCoverage)>(GetProcAddress(p->module,"GetAfwPairCoverage"));
    p->create=reinterpret_cast<decltype(p->create)>(GetProcAddress(p->module,"InitFrameWarp"));
    p->evaluate=reinterpret_cast<decltype(p->evaluate)>(GetProcAddress(p->module,"EvaluateFrameWarp"));
    p->evaluatePreDlss=reinterpret_cast<decltype(p->evaluatePreDlss)>(GetProcAddress(p->module,"EvaluatePreDlssFrameWarp"));
    p->resetHistory=reinterpret_cast<decltype(p->resetHistory)>(GetProcAddress(p->module,"ResetFrameWarpHistory"));
    if(!p->init||(!monoModule&&(!p->create||!p->evaluate||!p->resetHistory)))return false;
    if(monoModule){
        p->monoVersion=reinterpret_cast<decltype(p->monoVersion)>(GetProcAddress(p->module,"GetMonoDibrApiVersion"));
        p->monoCreate=reinterpret_cast<decltype(p->monoCreate)>(GetProcAddress(p->module,"CreateMonoDibr"));
        p->monoEvaluate=reinterpret_cast<decltype(p->monoEvaluate)>(GetProcAddress(p->module,"EvaluateMonoDibr"));
        p->monoComplete=reinterpret_cast<decltype(p->monoComplete)>(GetProcAddress(p->module,"CompleteMonoDibr"));
        p->monoDestroy=reinterpret_cast<decltype(p->monoDestroy)>(GetProcAddress(p->module,"DestroyMonoDibr"));
        p->monoSurfaces=reinterpret_cast<decltype(p->monoSurfaces)>(GetProcAddress(p->module,"SupplyMonoDibrSurfaces"));
        p->monoHints=reinterpret_cast<decltype(p->monoHints)>(GetProcAddress(p->module,"GetMonoDibrSurfaceHints"));
        p->monoState=reinterpret_cast<decltype(p->monoState)>(GetProcAddress(p->module,"SyncMonoDibrSurfaceState"));
        if(!p->monoVersion||!p->monoCreate||!p->monoEvaluate||!p->monoComplete||!p->monoDestroy)return false;
    }
    pd::DeviceParams dev;dev.api=pd::GraphicsAPI::D3D12;dev.d3d12Device=device;dev.d3d12Queue=queue;p->api=p->init(dev);if(!p->api)return false;
    const auto desc=target->GetDesc();p->width=unsigned(desc.Width);p->height=desc.Height;p->rawDepth=rawDepth;p->rawMotion=rawMotion;p->rawUi=rawUi;
    p->srCore=srCore;p->srModel=srModel;p->nativeColor=nativeColor;
    if(p->srCore&&!nativeColor)return false;
    const unsigned renderWidth=p->srCore?1920:p->width,renderHeight=p->srCore?1080:p->height;
    const auto renderFormat=p->srCore?DXGI_FORMAT_R16G16B16A16_FLOAT:desc.Format;
    p->color=makeTexture(device,renderWidth,renderHeight,renderFormat,false);
    if(monoModule)p->temporalMask=reinterpret_cast<decltype(p->temporalMask)>(GetProcAddress(p->module,"GetMonoDibrTemporalMask"));
    if(p->srCore){
        if(monoModule){p->temporalMask=reinterpret_cast<decltype(p->temporalMask)>(GetProcAddress(p->module,"GetMonoDibrTemporalMask"));if(!p->temporalMask)return false;}
        else if(!p->evaluatePreDlss||!p->pairCoverage)return false;
        for(auto& out:p->srOutput){out=makeTexture(device,p->width,p->height,DXGI_FORMAT_R16G16B16A16_FLOAT,true);if(!out)return false;}
    }
    p->fullPair[0]=fullPair0;p->fullPair[1]=fullPair1;
    if(!fullPair0)p->packed=makeTexture(device,p->width,p->height,desc.Format,true);
    p->depth=makeTexture(device,(monoModule||p->srCore)?1920:p->width,(monoModule||p->srCore)?1080:p->height,DXGI_FORMAT_R32_FLOAT,true);
    p->motion=makeTexture(device,(monoModule||p->srCore)?1920:p->width,(monoModule||p->srCore)?1080:p->height,DXGI_FORMAT_R32G32_FLOAT,true);
    p->uiMask=makeTexture(device,monoModule?1:p->width,monoModule?1:p->height,DXGI_FORMAT_R8G8B8A8_UNORM,true);
    if(monoModule){p->semantics=makeTexture(device,1920,1080,DXGI_FORMAT_R32_UINT,true);if(!p->semantics)return false;p->semanticDesc=Impl::texture(p->semantics.Get());}
    if(!p->color||(!p->packed&&(!fullPair0||!fullPair1))||!p->depth||!p->motion||!p->uiMask)return false;
    p->ui=Impl::texture(p->uiMask.Get());
    p->input={Impl::texture(p->color.Get()),Impl::texture(p->depth.Get()),Impl::texture(p->motion.Get())};p->input.depth.type=pd::Depth;
    pd::FrameWarpInitParams init{};init.hmdWidth=int(renderWidth);init.hmdHeight=int(renderHeight);init.eyeFormat=init.backbufferFormat=pd::TextureFormat(renderFormat);
    if(monoModule){
        if(p->monoVersion()!=2)return false;
        pd::MonoDibrInitParams monoInit;monoInit.width=renderWidth;monoInit.height=renderHeight;monoInit.colorFormat=pd::TextureFormat(renderFormat);
        p->monoHandle=p->monoCreate(monoInit,p->eyes);if(!p->monoHandle)return false;
    }else p->eyes=p->create(init);
    if(!p->eyes.eyeFrameBuffers[0].color.native.resource||!p->eyes.eyeFrameBuffers[1].color.native.resource)return false;
    std::vector<uint8_t> bytes;if(!p->prepare.loadShader(monoModule?"G6MonoDibrPrepare.dxil":"G6AfwPrepare.dxil",bytes)||!p->prepare.create(device,bytes,7,4,3,12)||
       !p->pack.loadShader("G6AfwPack.dxil",bytes)||!p->pack.create(device,bytes,6,4,1,8,0,true))return false;
    if(p->srCore&&!monoModule){
        if(!p->afwTemporal.loadShader("G6AfwTemporal.dxil",bytes)||!p->afwTemporal.create(device,bytes,24,4,2,60))return false;
        if(!p->afwSeed.loadShader("G6AfwHoleSeed.dxil",bytes)||!p->afwSeed.create(device,bytes,6,2,1,4)||
           !p->afwNearest.loadShader("G6AfwHoleNearest.dxil",bytes)||!p->afwNearest.create(device,bytes,4,1,1,4)||
           !p->afwFill.loadShader("G6AfwHoleFill.dxil",bytes)||!p->afwFill.create(device,bytes,18,5,4,4))return false;
        for(auto& seed:p->afwSeeds)seed=makeTexture(device,120,68,DXGI_FORMAT_R32G32_UINT,true);
        p->afwFilledColor=makeTexture(device,1920,1080,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
        p->afwFilledDepth=makeTexture(device,1920,1080,DXGI_FORMAT_R32_FLOAT,true);
        p->afwFilledMotion=makeTexture(device,1920,1080,DXGI_FORMAT_R32G32_FLOAT,true);
        p->afwFilledCoverage=makeTexture(device,1920,1080,DXGI_FORMAT_R32G32B32A32_FLOAT,true);
        if(!p->afwFilledCoverage)return false;
        for(auto& image:p->afwPreviousDepth)image=makeTexture(device,1920,1080,DXGI_FORMAT_R32_FLOAT,true);
        for(unsigned eye=0;eye<2;eye++){
            p->afwMotion[eye]=makeTexture(device,1920,1080,DXGI_FORMAT_R32G32_FLOAT,true);
            p->afwReject[eye]=makeTexture(device,1920,1080,DXGI_FORMAT_R8_UNORM,true);
        }
        if(!p->afwPreviousDepth[0]||!p->afwPreviousDepth[1]||!p->afwMotion[0]||!p->afwMotion[1]||!p->afwReject[0]||!p->afwReject[1])return false;
    }
    auto srv=[&](ComputePass& pass,unsigned slot,ID3D12Resource* r,DXGI_FORMAT format,unsigned elements=0){
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=format;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.ViewDimension=elements?D3D12_SRV_DIMENSION_BUFFER:D3D12_SRV_DIMENSION_TEXTURE2D;
        if(elements)d.Buffer.NumElements=elements;else d.Texture2D.MipLevels=1;
        auto h=pass.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(slot)*pass.increment;device->CreateShaderResourceView(r,&d,h);
    };
    auto uav=[&](ComputePass& pass,unsigned slot,ID3D12Resource* r){auto h=pass.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(slot)*pass.increment;makeUav(device,r,r->GetDesc().Format,h);};
    srv(p->prepare,0,rawDepth,DXGI_FORMAT_R32_FLOAT,1920*1080);srv(p->prepare,1,rawMotion,DXGI_FORMAT_R32_FLOAT,1920*1080*2);
    constexpr unsigned nativePixels=1920*1080;
    constexpr unsigned maskElements=nativePixels+nativePixels/8+2;
    p->hasPedStorage=rawUi && rawUi->GetDesc().Width>=sizeof(float)*maskElements;
    srv(p->prepare,2,rawUi,DXGI_FORMAT_R32_FLOAT,p->hasPedStorage?maskElements:nativePixels);
    srv(p->prepare,3,p->color.Get(),renderFormat);
    uav(p->prepare,4,p->depth.Get());uav(p->prepare,5,p->motion.Get());uav(p->prepare,6,monoModule?p->semantics.Get():p->uiMask.Get());
    srv(p->pack,0,p->color.Get(),renderFormat);
    for(unsigned eye=0;eye<2;++eye)srv(p->pack,eye+1,p->srCore?p->srOutput[eye].Get():reinterpret_cast<ID3D12Resource*>(p->eyes.eyeFrameBuffers[eye].color.native.resource.value),renderFormat);
    srv(p->pack,3,p->uiMask.Get(),DXGI_FORMAT_R8G8B8A8_UNORM);
    for(unsigned i=0;i<2;++i)uav(p->pack,4+i,p->fullPair[i]?p->fullPair[i]:p->packed.Get());
    if(monoModule&&p->srCore){
        auto& preview=p->rawMeshPreview;
        if(!preview.loadShader("G6AfwPack.dxil",bytes)||!preview.create(device,bytes,6,4,1,8,0,true))return false;
        srv(preview,0,p->color.Get(),renderFormat);
        for(unsigned eye=0;eye<2;++eye)
            srv(preview,eye+1,reinterpret_cast<ID3D12Resource*>(p->eyes.eyeFrameBuffers[eye].color.native.resource.value),renderFormat);
        srv(preview,3,p->uiMask.Get(),DXGI_FORMAT_R8G8B8A8_UNORM);
        for(unsigned i=0;i<2;i++)uav(preview,4+i,p->fullPair[i]?p->fullPair[i]:p->packed.Get());
    }
    p_=std::move(p);return true;
}
bool G6AfwPass::record(ID3D12GraphicsCommandList* list,StateTracker& states,ID3D12Fence* fence,uint64_t completion,
                     ID3D12Resource* target,const g6a_frame& f,unsigned mode,unsigned output,bool swap,bool reconstructed,bool reset,const G6AfwOptions& options,unsigned slot,const engine::StereoSettings* settings,PdAfwObservation* observation,gfx::CommandSlotRing* captureRing,const XrCameraPair* monoXr){
    if(observation)*observation={};
    if(p_&&p_->monoModule)return settings&&recordMono(list,states,fence,completion,target,f,output,swap,reconstructed,reset,options,slot,*settings,monoXr,observation);
    if(!p_||!g6::validCameraFrame(f)||f.camera[G6A_STATUS]!=1||f.camera[G6A_EYE]>1)return false;
    auto& p=*p_;const auto* c=f.camera;const unsigned eye=c[G6A_EYE],other=1-eye;
    const uint64_t session=g6a_u64(c+G6A_SESSION),render=g6a_u64(c+G6A_RENDER);
    reset|=p.nativeActive||p.lastMode!=mode;p.nativeActive=false;p.lastMode=mode;
    reset|=p.session!=session||p.history!=c[G6A_HISTORY]||p.render+1!=render||p.lastEye==eye||((p.srCore||c[G6A_MOTION_HISTORY]!=G6A_MOTION_ADJACENT)&&!(c[2]&2u));
    if(reset){p.resetHistory();++p.resets;}
    // Combined motion compensation is enabled only for a verified native MV ABI.
    const unsigned convention=c[G6A_MOTION];if(convention==0 && (mode==pd::CombinedWarping || mode==pd::EnhancedCombinedWarping || mode==engine::AlternateEyeFirstMode))mode=1;
    const bool alternateFirst=mode==engine::AlternateEyeFirstMode;
    if(alternateFirst&&!p.evaluatePreDlss)return false;
    const bool quality=!p.srCore&&options.highQuality && mode==pd::EnhancedCombinedWarping;
    if(p.srCore)reconstructed=false;
    if(quality && !p.loadQuality(list))return false;
    auto* inputColor=p.srCore?p.nativeColor:target;
    states.transition(list,inputColor,D3D12_RESOURCE_STATE_COPY_SOURCE);states.transition(list,p.color.Get(),D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(p.color.Get(),inputColor);
    states.transition(list,p.color.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    for(auto* r:{p.rawDepth,p.rawMotion})states.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    if(p.rawUi)states.transition(list,p.rawUi,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    for(auto* r:{p.depth.Get(),p.motion.Get(),p.uiMask.Get()})states.transition(list,r,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const float jx=std::bit_cast<float>(c[112]),jy=std::bit_cast<float>(c[113]);
    // Native velocity omits the off-axis lens centre. Supply the same N -> N-1
    // camera displacement used by AFW, in native pixels before rescaling.
    float lensMotion[2]{};
    const bool sameEyeMotion=c[G6A_MOTION_HISTORY]!=G6A_MOTION_ADJACENT;
    if(!sameEyeMotion&&(c[2]&2u)&&!(c[2]&G6A_RASTER_MOTION))for(unsigned j=0;j<2;++j){
        float delta=std::bit_cast<float>(c[40+j])-std::bit_cast<float>(c[88+j]);
        if(reconstructed)delta-=std::bit_cast<float>(c[112+j])-std::bit_cast<float>(c[114+j]);
        lensMotion[j]=delta*(j?-540.f:960.f);
    }
    // Composed N -> N-2 native flow explicitly excludes raster jitter.
    // AFW consumes jittered pixel coordinates, so restore only that delta.
    if(p.srCore&&sameEyeMotion&&p.afwGuideValid&&!reset&&p.afwRealFrame[eye]+2==render){
        lensMotion[0]=p.afwRealJitter[eye].x+jx*960.f;
        lensMotion[1]=p.afwRealJitter[eye].y-jy*540.f;
    }
    if(!sameEyeMotion&&reconstructed&&(c[2]&G6A_RASTER_MOTION)){
        lensMotion[0]=(std::bit_cast<float>(c[114])-jx)*960.f;
        lensMotion[1]=(jy-std::bit_cast<float>(c[115]))*540.f;
    }
    const unsigned renderWidth=p.srCore?1920:p.width,renderHeight=p.srCore?1080:p.height;
    uint32_t args[12]={renderWidth,renderHeight,convention,uint32_t(reconstructed),std::bit_cast<uint32_t>(-jx*960.f),std::bit_cast<uint32_t>(jy*540.f),p.rawUi?1u:0u,(!p.srCore&&options.edgeSnap)?1u:0u,
        std::bit_cast<uint32_t>(lensMotion[0]),std::bit_cast<uint32_t>(lensMotion[1]),uint32_t(p.hasPedStorage),c[G6A_CRC]};
    p.prepare.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(p.prepare,0).ptr,gpuHandleOf(p.prepare,4).ptr);
    if(quality)list->SetPipelineState(p.qualityPrepare.Get());
    list->Dispatch((renderWidth+7)/8,(renderHeight+7)/8,1);
    states.transition(list,p.color.Get(),D3D12_RESOURCE_STATE_COMMON);
    for(auto* r:{p.depth.Get(),p.motion.Get(),p.uiMask.Get()}){states.uavBarrier(list,r);states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);}
    pd::CameraData cam{};
    // Native row-vector storage is exactly the column-major storage of its
    // transpose, which is the GLM/AFW column-vector transform.
    cam.srcWorldToViewMatrix=glm::make_mat4(reinterpret_cast<const float*>(c+16));
    cam.srcViewToWorldMatrix=glm::make_mat4(reinterpret_cast<const float*>(c+48));
    cam.srcViewToClipMatrix=glm::make_mat4(reinterpret_cast<const float*>(c+32));
    const unsigned dest=other?G6A_RIGHT_VIEW:G6A_LEFT_VIEW;
    cam.destWorldToViewMatrix=glm::make_mat4(reinterpret_cast<const float*>(c+dest));cam.destViewToWorldMatrix=glm::inverse(cam.destWorldToViewMatrix);
    cam.destViewToClipMatrix=glm::make_mat4(reinterpret_cast<const float*>(c+dest+16));
    if(reconstructed){
        cam.srcViewToClipMatrix[2][0]-=jx;cam.srcViewToClipMatrix[2][1]-=jy;
        cam.destViewToClipMatrix[2][0]-=jx;cam.destViewToClipMatrix[2][1]-=jy;
    }
    cam.srcClipToViewMatrix=glm::inverse(cam.srcViewToClipMatrix);cam.destClipToViewMatrix=glm::inverse(cam.destViewToClipMatrix);
    p.command={};p.command.api=pd::GraphicsAPI::D3D12;p.command.native=list;p.command.completion={uint64_t(fence),completion};
    pd::FrameWarpEvaluateParams e{};e.InCmdList=&p.command;e.InEyeFrameBuffer=&p.input;e.CameraData=&cam;e.EyeIndex=pd::EyeIndex(eye);
    e.Mode=alternateFirst?pd::EnhancedCombinedWarping:pd::FrameWarpMode(mode);e.MotionVectorsType=sameEyeMotion?pd::Normal:pd::FromOtherEye;e.InMotionScale[0]=e.InMotionScale[1]=1;e.ClearBeforeWarping=reset||options.clearBeforeWarp;
    e.Debug=p.srCore?false:options.debug;e.IgnoreMotionThreshold=options.ignoreMotionThreshold;
    e.InUIColorAlpha=&p.ui;e.IsHudlessColor=false;
    e.UseVeyraPersonMask=(alternateFirst||mode==pd::EnhancedCombinedWarping) && p.hasPedStorage;
    e.GenerateDepthAndMotionVectors=p.srCore||(observation && p.pairCoverage && !e.Debug && mode>0 && (mode<=4||alternateFirst));
    p.api->ClearLastError();
    auto evaluate=[&]{if(alternateFirst)p.evaluatePreDlss(e);else if(quality)p.qualityEvaluate(e,render,reset||!p.lastQuality);else p.evaluate(e);};
    if(captureRing && afwdoc::takeRequest()){
        if(!afwdoc::capture(*captureRing,list,evaluate)){p.command.failed=true;return false;}
    }else evaluate();
    p.lastQuality=quality;
    if(p.command.failed||!e.OutEyeFrameBuffer){p.command.failed=true;log::error("g6-afw",p.api->GetLastError().message);return false;}
    states.transition(list,p.color.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.uiMask.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    if(e.GenerateDepthAndMotionVectors&&observation&&!p.srCore){
        auto& o=*observation;uint64_t coverage=0;o.coverageKind=p.pairCoverage(quality,&coverage);
        o.coverage=reinterpret_cast<ID3D12Resource*>(coverage);o.mode=static_cast<unsigned>(e.Mode);o.realEye=eye;o.cold=reset;o.clear=e.ClearBeforeWarping;
        auto native=[](const pd::TextureDesc& t){return reinterpret_cast<ID3D12Resource*>(t.native.resource.value);};
        o.transportMask=p.hasPedStorage?p.rawUi:nullptr;
        if(reconstructed){o.nativeJitterPixels[0]=-jx*960.f;o.nativeJitterPixels[1]=jy*540.f;}
        o.original=p.color.Get();o.hud=p.uiMask.Get();o.realDepth=p.depth.Get();o.realMotion=p.motion.Get();o.reconstructed=native(e.OutEyeFrameBuffer->color);
        o.otherDepth=native(e.OutEyeFrameBuffer->depth);o.otherMotion=native(e.OutEyeFrameBuffer->motionVectors);
        if(!reconstructed){o.jitter[0]=-jx*.5f;o.jitter[1]=jy*.5f;}
        for(unsigned id=0;id<2;++id){
            const bool real=id==eye;
            memcpy(o.view[id],glm::value_ptr(real?cam.srcWorldToViewMatrix:cam.destWorldToViewMatrix),64);
            memcpy(o.inverseView[id],glm::value_ptr(real?cam.srcViewToWorldMatrix:cam.destViewToWorldMatrix),64);
            memcpy(o.projection[id],glm::value_ptr(real?cam.srcViewToClipMatrix:cam.destViewToClipMatrix),64);
            memcpy(o.inverseProjection[id],glm::value_ptr(real?cam.srcClipToViewMatrix:cam.destClipToViewMatrix),64);
        }
    }
    if(p.srCore&&!p.upscaleAlternating(list,states,slot,eye,cam,*e.OutEyeFrameBuffer,reset,!sameEyeMotion,glm::vec2(-jx*960.f,jy*540.f),render,g6a_u64(c+12)))return false;
    // Plugin-owned outputs remain in their declared ShaderRead state (pixel + compute).
    slot%=2;auto* packed=p.fullPair[slot]?p.fullPair[slot]:p.packed.Get();
    states.transition(list,packed,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    args[0]=p.width;args[1]=p.height;args[2]=p.srCore?2u:eye;args[3]=output;args[4]=swap?1u:0u;args[5]=0;args[6]=p.srCore?(target->GetDesc().Format==DXGI_FORMAT_R8G8B8A8_UNORM?1u:2u):0u;args[7]=0;
    p.pack.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(p.pack,0).ptr,gpuHandleOf(p.pack,4+slot).ptr);
    const auto packedDesc=packed->GetDesc();list->Dispatch((unsigned(packedDesc.Width)+7)/8,(packedDesc.Height+7)/8,1);
    states.uavBarrier(list,packed);
    if(!p.fullPair[slot]){states.transition(list,packed,D3D12_RESOURCE_STATE_COPY_SOURCE);states.transition(list,target,D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(target,packed);}

    for(auto* r:{target,p.color.Get(),packed,p.rawDepth,p.rawMotion,p.uiMask.Get(),p.depth.Get(),p.motion.Get()})states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);
    if(p.rawUi)states.transition(list,p.rawUi,D3D12_RESOURCE_STATE_COMMON);
    if(p.srCore){states.transition(list,p.nativeColor,D3D12_RESOURCE_STATE_COMMON);for(auto& image:p.srOutput)states.transition(list,image.Get(),D3D12_RESOURCE_STATE_COMMON);}
    if(p.srCore&&observation){
        // Eye-first AFW has already reconstructed and upscaled both B views.
        // Its temporal pass exposes same-eye adjacent guidance in native pixels.
        auto& o=*observation;o={};o.dual=true;o.coverageKind=5;o.realEye=2;o.mode=output;o.clear=swap;
        o.original=packed;o.cold=reset;o.unjittered=true;
        o.nativeJitterPixels[0]=-jx*960.f;o.nativeJitterPixels[1]=jy*540.f;
        for(unsigned id=0;id<2;++id){
            const auto view=id==eye?cam.srcWorldToViewMatrix:cam.destWorldToViewMatrix;
            auto projection=id==eye?cam.srcViewToClipMatrix:cam.destViewToClipMatrix;
            projection[2][0]-=jx;projection[2][1]-=jy;
            const auto inverseView=glm::inverse(view),inverseProjection=glm::inverse(projection);
            memcpy(o.view[id],glm::value_ptr(view),64);memcpy(o.inverseView[id],glm::value_ptr(inverseView),64);
            memcpy(o.projection[id],glm::value_ptr(projection),64);memcpy(o.inverseProjection[id],glm::value_ptr(inverseProjection),64);
            o.eyeDepth[id]=id==eye?p.depth.Get():p.afwFilledDepth.Get();
            o.eyeMotion[id]=p.afwMotion[id].Get();o.eyeReject[id]=p.afwReject[id].Get();
        }
    }
    p.session=session;p.render=render;p.history=c[G6A_HISTORY];p.lastEye=eye;
    if(++p.evaluations==1||p.evaluations%60==0)
        log::info("g6-afw",std::format("evaluations={} resets={} render={} eye={} mode={} output={} uiMask={} reconstructed={} debug={} clear={} ignoreMotion={} edgeSnap={} l1={} personLayer={}",p.evaluations,p.resets,render,eye,mode,output,p.rawUi!=nullptr,reconstructed,options.debug,options.clearBeforeWarp,options.ignoreMotionThreshold,!p.srCore&&options.edgeSnap,quality,!p.srCore&&e.UseVeyraPersonMask!=0));
    return true;
}
bool G6AfwPass::recordNative(ID3D12GraphicsCommandList* list,StateTracker& states,ID3D12Resource* target,
                            uint64_t source,unsigned output,bool swap,bool reset,unsigned slot){
    if(!p_||p_->monoModule)return false;
    auto& p=*p_;
    if(!p.nativePack.pso){
        ComPtr<ID3D12Device> device;if(FAILED(list->GetDevice(IID_PPV_ARGS(&device))))return false;
        const auto format=target->GetDesc().Format;
        for(auto& image:p.nativeEyes)image=makeTexture(device.Get(),p.width,p.height,format,false);
        std::vector<uint8_t> bytes;
        if(!p.nativeEyes[0]||!p.nativeEyes[1]||!p.nativePack.loadShader("G6AfwPack.dxil",bytes)||
           !p.nativePack.create(device.Get(),bytes,6,4,1,8,0,true))return false;
        for(unsigned i=0;i<4;++i){
            D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=format;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            d.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;d.Texture2D.MipLevels=1;
            auto h=p.nativePack.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(i)*p.nativePack.increment;
            device->CreateShaderResourceView(p.nativeEyes[i==2?1:0].Get(),&d,h);
        }
        for(unsigned i=0;i<2;++i){
            auto h=p.nativePack.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(4+i)*p.nativePack.increment;
            auto* targetPair=p.fullPair[i]?p.fullPair[i]:p.packed.Get();makeUav(device.Get(),targetPair,format,h);
        }
    }
    reset|=!p.nativeActive||source<p.nativeSource;
    if(reset){p.nativeValid=0;p.nativeNextEye=0;}
    const unsigned eye=p.nativeNextEye;
    if(reset||source!=p.nativeSource){
        states.transition(list,target,D3D12_RESOURCE_STATE_COPY_SOURCE);
        states.transition(list,p.nativeEyes[eye].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(p.nativeEyes[eye].Get(),target);p.nativeValid|=1u<<eye;p.nativeNextEye^=1;
    }
    for(auto& image:p.nativeEyes)states.transition(list,image.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    slot%=2;auto* packed=p.fullPair[slot]?p.fullPair[slot]:p.packed.Get();
    states.transition(list,packed,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    uint32_t args[8]={p.width,p.height,3,output,unsigned(swap),p.nativeValid,0,0};
    p.nativePack.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(p.nativePack,0).ptr,gpuHandleOf(p.nativePack,4+slot).ptr);
    const auto size=packed->GetDesc();list->Dispatch((unsigned(size.Width)+7)/8,(size.Height+7)/8,1);states.uavBarrier(list,packed);
    if(!p.fullPair[slot]){
        states.transition(list,packed,D3D12_RESOURCE_STATE_COPY_SOURCE);states.transition(list,target,D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(target,packed);
    }
    for(auto* r:{target,packed,p.nativeEyes[0].Get(),p.nativeEyes[1].Get()})states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);
    if(!p.nativeActive||reset)log::info("g6-aer",std::format("sequential native TAA eye={} source={} valid={} reset={}",eye,source,p.nativeValid,reset));
    p.nativeActive=true;p.nativeSource=source;return true;
}
bool G6AfwPass::failed() const{return p_&&p_->command.failed;}
bool G6AfwPass::recordMono(ID3D12GraphicsCommandList* list,StateTracker& states,ID3D12Fence* fence,uint64_t completion,
                         ID3D12Resource* target,const g6a_frame& f,unsigned output,bool swap,bool reconstructed,bool reset,
                         const G6AfwOptions& options,unsigned slot,const engine::StereoSettings& settings,const XrCameraPair* monoXr,PdAfwObservation* observation){
    if(!g6::validMonoCameraFrame(f))return false;
    const bool hmd=g6::validTrackedMonoCameraFrame(f);
    if(hmd!=(settings.simulatedHmd||settings.openXr)||(hmd&&!monoXr))return false;
    std::array<float,6> hmdOffsets{};g6a_vr_fov hmdLens{};
    if(hmd&&(!xrMonoEyeOffsets(*monoXr,hmdOffsets)||!xrWireCamera(*monoXr,hmdLens)))return false;
    auto& p=*p_;const auto* c=f.camera;
    const uint64_t now=uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    p.collectMeasurements();p.collectSurfaceHints();p.collectSurfaceState();
    const auto sample=!hmd&&settings.headFollow&&settings.output==2?engine::DepthStereo::trackedHead():engine::DepthStereo::HeadSample{};
    const auto head=p.monoHead.update(settings,sample,now);
    pd::MonoDibrEvaluateParams e;
    e.staticTtlSeconds=0; // Keep masked static observations until contradiction, reset or grid eviction.
    e.enableStatic=settings.monoStatic;e.enableL1=0;e.enableVehicles=settings.monoVehicles;e.measureHoles=settings.monoMeasure;
    e.profileUser=p.timer;
    e.profile=[](void* user,pd::CommandContext* command,pd::MonoDibrStage stage,uint32_t end){
        if(user)static_cast<diagnostics::GpuTimer*>(user)->mark(static_cast<ID3D12GraphicsCommandList*>(command->native),
            diagnostics::GpuStage(unsigned(diagnostics::GpuStage::MonoPrepare)+unsigned(stage)),end!=0);
    };
    e.source.worldToView=glm::make_mat4(reinterpret_cast<const float*>(c+16));
    e.source.viewToClip=glm::make_mat4(reinterpret_cast<const float*>(c+32));
    const float jx=std::bit_cast<float>(c[112]),jy=std::bit_cast<float>(c[113]);
    e.source.viewToClip[2][0]-=jx;e.source.viewToClip[2][1]-=jy;
    e.nativeJitterPixels={-jx*960.f,jy*540.f};
    e.colorJitterUV=reconstructed?glm::vec2(0):e.nativeJitterPixels/glm::vec2(1920,1080);
    const auto projection=engine::stereoProjection(settings,1.f/e.source.viewToClip[0][0],settings.screenWidthMm*.001f);
    if(!hmd&&!projection.valid)return false;
    for(unsigned eye=0;eye<2;++eye){
        e.eyes[eye]=e.source;
        if(hmd){
            const glm::vec3 offset(hmdOffsets[eye*3],hmdOffsets[eye*3+1],hmdOffsets[eye*3+2]);
            const auto mono=xrMonoSource(*monoXr);if(!mono)return false;
            const auto& sq=mono->eye[0].orientation;const auto& eq=monoXr->eye[eye].orientation;
            const auto relative=glm::conjugate(glm::quat(eq[3],eq[0],eq[1],eq[2]))*glm::quat(sq[3],sq[0],sq[1],sq[2]);
            e.eyes[eye].worldToView=glm::mat4_cast(relative)*glm::translate(glm::mat4(1),-offset)*e.source.worldToView;
            auto& proj=e.eyes[eye].viewToClip;
            proj[0][0]=hmdLens.focal_x[eye];proj[1][1]=hmdLens.pose.focal_y[eye];
            proj[2][0]=hmdLens.pose.principal[eye][0];proj[2][1]=hmdLens.pose.principal[eye][1];
            continue;
        }
        const glm::vec3 physical(head[eye*3],head[eye*3+1],head[eye*3+2]);
        glm::vec3 offset=settings.physicalEyeSeparationMm?physical*(projection.baseline/(settings.physicalEyeSeparationMm*.001f)):
            glm::vec3((eye?.5f:-.5f)*projection.baseline,0,0);
        auto& proj=e.eyes[eye].viewToClip;
        if(settings.projectionMode==1||settings.projectionMode==4){
            const float scale=settings.projectionMode==4?settings.cameraScalePercent*.01f:100.f/settings.cameraWorldScalePercent;
            const float ex=physical.x,ey=physical.y,d=settings.viewingDistanceMm*.001f;
            const float sw=settings.screenWidthMm*.001f,sh=sw*9.f/16.f;
            if(sw<=0)return false;
            offset={ex*scale,ey*scale,physical.z*scale+settings.cameraDistanceMm*.001f+(settings.projectionMode==4?(scale-1)*d:0)};
            const float distance=std::max(.05f,d+physical.z);
            proj[0][0]=2*distance/sw;proj[1][1]=2*distance/sh;proj[2][0]-=2*ex/sw;proj[2][1]-=2*ey/sh;
        }else {
            const float scale=std::max(.05f,projection.convergence+offset.z)/projection.convergence;
            proj[2][0]-=offset.x*proj[0][0]/projection.convergence;proj[2][1]-=offset.y*proj[1][1]/projection.convergence;
            proj[0][0]*=scale;proj[1][1]*=scale;
        }
        if(settings.cameraFovOffset){
            const float focal=proj[0][0],shift=proj[2][0];
            const float angle=std::atan((1+shift)/focal)-std::atan((-1+shift)/focal);
            const float targetAngle=std::clamp(angle+glm::radians(float(settings.cameraFovOffset)),.017453293f,3.12413936f);
            const float cot=1/std::tan(targetAngle),center=shift/focal,a=1+center*center,r=std::sqrt(a+cot*cot);
            const float scale=1/((cot>0?a/(r+cot):r-cot)*focal);
            proj[0][0]*=scale;proj[1][1]*=scale;proj[2][0]*=scale;proj[2][1]*=scale;
        }
        e.eyes[eye].worldToView=glm::translate(glm::mat4(1),-offset)*e.source.worldToView;
    }
    auto* inputColor=p.srCore?p.nativeColor:target;
    states.transition(list,inputColor,D3D12_RESOURCE_STATE_COPY_SOURCE);states.transition(list,p.color.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(p.color.Get(),inputColor);states.transition(list,p.color.Get(),D3D12_RESOURCE_STATE_COMMON);
    states.transition(list,inputColor,D3D12_RESOURCE_STATE_COMMON);
    for(auto* r:{p.rawDepth,p.rawMotion,p.rawUi})if(r)states.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    for(auto* r:{p.depth.Get(),p.motion.Get(),p.semantics.Get()})states.transition(list,r,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    uint32_t args[12]={1920,1080,c[G6A_MOTION],0,0,0,p.rawUi?1u:0u,0,0,0,uint32_t(p.hasPedStorage),c[G6A_CRC]};
    p.prepare.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(p.prepare,0).ptr,gpuHandleOf(p.prepare,4).ptr);
    list->Dispatch(240,135,1);
    for(auto* r:{p.depth.Get(),p.motion.Get(),p.semantics.Get()}){states.uavBarrier(list,r);states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);}
    p.command={};p.command.api=pd::GraphicsAPI::D3D12;p.command.native=list;p.command.completion={uint64_t(fence),completion};
    e.commands=&p.command;e.color=&p.input.color;e.depth=&p.input.depth;e.motion=&p.input.motionVectors;e.semantics=&p.semanticDesc;
    e.streamId=g6a_u64(c+G6A_SESSION);e.historyEpoch=c[G6A_HISTORY];e.renderId=g6a_u64(c+G6A_RENDER);
    e.previousRenderId=g6a_u64(c+G6A_PREVIOUS_RENDER);e.sourceTimeUs=g6a_u64(c+12);e.reset=reset;
    e.debugView=environmentPreviewEnabled.load(std::memory_order_relaxed)?2u:(options.debug?1u:0u);
    p.api->ClearLastError();
    if(p.monoSurfaces&&p.surfaceSource){
        char disabled[8]{};GetEnvironmentVariableA("PDDIBR_NATIVE_SURFACES",disabled,sizeof(disabled));
        char depthMesh[8]{};GetEnvironmentVariableA("PDDIBR_DEPTH_MESH",depthMesh,sizeof(depthMesh));
        const bool enabled=settings.monoStatic&&disabled[0]=='1'&&depthMesh[0]=='0';
        const auto inverse=glm::inverse(e.source.worldToView);std::array<float,2> offsets{};
        for(unsigned eye=0;eye<2;eye++)offsets[eye]=std::clamp(glm::dot(glm::vec3(glm::inverse(e.eyes[eye].worldToView)[3]-inverse[3]),glm::vec3(inverse[0])),-.5f,.5f);
        auto packets=p.surfaceSource->surfaces(f,enabled,offsets,hmd?3.f:projection.convergence);
        if(!p.monoSurfaces(p.monoHandle,e.streamId,uint32_t(e.historyEpoch),enabled?1u:0u,packets.data(),uint32_t(packets.size()))){
            log::error("mono-dibr","Native surface input rejected");return false;
        }
    }
    p.monoEvaluate(p.monoHandle,e);p.monoTicket=e.transaction;
    if(p.command.failed||!e.outputValid){p.command.failed=true;log::error("mono-dibr",p.api->GetLastError().message);return false;}
    const bool rawPreview=p.srCore&&e.debugView==2;
    if(rawPreview){p.srPendingFrame=0;p.srPendingDebug=e.debugView;}
    if(p.srCore&&!rawPreview){
        if(!e.auxiliaryValid){p.command.failed=true;log::error("mono-dibr-sr","DIBR did not supply matched depth and motion");return false;}
        const bool srReset=reset||!p.srFrame||e.previousRenderId!=p.srFrame||p.srDebug!=e.debugView;
        if(p.timer)p.timer->mark(list,diagnostics::GpuStage::Sr);
        if(e.renderId!=p.srFrame||reset||p.srDebug!=e.debugView)for(unsigned eye=0;eye<2;eye++){
            Status status=Status::Ok;
            if(!p.sr[eye].created()){
                p.srParams[eye]=p.srCore->allocateParameters(status);if(!p.srParams[eye])return false;
                ngx::DlssSrBackend::CreateDesc d{};d.inputWidth=1920;d.inputHeight=1080;d.outputWidth=p.width;d.outputHeight=p.height;
                d.perfQuality=0;d.model=p.srModel;d.lowResolutionMotion=true;d.depthInverted=true;
                if(!p.sr[eye].create(*p.srCore,list,p.srParams[eye],d,status))return false;
            }
            auto resource=[](const pd::TextureDesc& t){return reinterpret_cast<ID3D12Resource*>(t.native.resource.value);};
            auto& buffers=e.outputs.eyeFrameBuffers[eye];
            ngx::DlssSrBackend::EvalDesc d{};d.color=resource(buffers.color);d.depth=resource(buffers.depth);d.motionVectors=resource(buffers.motionVectors);
            d.output=p.srOutput[eye].Get();d.biasCurrentColorMask=nullptr;d.reset=srReset;
            d.jitterOffsetX=e.nativeJitterPixels.x;d.jitterOffsetY=e.nativeJitterPixels.y;
            // The plugin restores every resource to its declared access on return.
            for(auto* r:{d.color,d.depth,d.motionVectors})states.set(r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            for(auto* r:{d.color,d.depth,d.motionVectors})states.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            states.transition(list,d.output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            if(!p.sr[eye].evaluate(list,p.srParams[eye],d,status))return false;
            states.uavBarrier(list,d.output);states.transition(list,d.output,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            for(auto* r:{d.color,d.depth,d.motionVectors})states.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        if(p.timer)p.timer->mark(list,diagnostics::GpuStage::Sr,true);
        p.srPendingFrame=e.renderId;p.srPendingDebug=e.debugView;
        if(p.evaluations%120==0)log::info("mono-dibr-sr",std::format("order=DIBR->DLSS left={} right={} render={} jitter=({},{}) input=1920x1080 output={}x{} reset={} preview={}",p.sr[0].evaluateCount(),p.sr[1].evaluateCount(),e.renderId,e.nativeJitterPixels.x,e.nativeJitterPixels.y,p.width,p.height,srReset,e.debugView));
    }
    if(p.srCore)for(auto& image:p.srOutput)states.transition(list,image.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    p.recordSurfaceHints(list,states,fence,completion,e);
    p.recordSurfaceState(list,states,fence,completion,e);
    if(settings.monoMeasure)p.recordMeasurements(list,states,fence,completion,e,now);
    slot%=2;auto* packed=p.fullPair[slot]?p.fullPair[slot]:p.packed.Get();
    states.transition(list,p.color.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.uiMask.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,packed,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    args[0]=p.width;args[1]=p.height;args[2]=2;args[3]=output;args[4]=swap?1u:0u;
    args[5]=0;args[6]=p.srCore?(target->GetDesc().Format==DXGI_FORMAT_R8G8B8A8_UNORM?1u:target->GetDesc().Format==DXGI_FORMAT_R10G10B10A2_UNORM?2u:3u):0u;args[7]=0;
    auto& outputPack=rawPreview?p.rawMeshPreview:p.pack;
    outputPack.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(outputPack,0).ptr,gpuHandleOf(outputPack,4+slot).ptr);
    const auto packedDesc=packed->GetDesc();list->Dispatch((unsigned(packedDesc.Width)+7)/8,(packedDesc.Height+7)/8,1);states.uavBarrier(list,packed);
    if(!p.fullPair[slot]){states.transition(list,packed,D3D12_RESOURCE_STATE_COPY_SOURCE);states.transition(list,target,D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(target,packed);}
    for(auto* r:{target,p.color.Get(),packed,p.rawDepth,p.rawMotion,p.rawUi,p.uiMask.Get()})if(r)states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);
    if(p.srCore)for(auto& image:p.srOutput)states.transition(list,image.Get(),D3D12_RESOURCE_STATE_COMMON);
    if(observation&&!rawPreview){
        auto& o=*observation;o={};o.dual=true;o.borrowedCombinedRead=true;o.coverageKind=5;o.realEye=2;o.mode=output;o.clear=swap;
        o.original=packed;o.cold=reset;o.unjittered=reconstructed||p.srCore;
        if(o.unjittered){o.nativeJitterPixels[0]=e.nativeJitterPixels.x;o.nativeJitterPixels[1]=e.nativeJitterPixels.y;}
        else{o.jitter[0]=e.nativeJitterPixels.x/1920;o.jitter[1]=e.nativeJitterPixels.y/1080;}
        for(unsigned eye=0;eye<2;++eye){
            auto projection=e.eyes[eye].viewToClip;
            if(!o.unjittered){projection[2][0]+=jx;projection[2][1]+=jy;}
            const auto inverseView=glm::inverse(e.eyes[eye].worldToView),inverseProjection=glm::inverse(projection);
            memcpy(o.view[eye],glm::value_ptr(e.eyes[eye].worldToView),64);memcpy(o.inverseView[eye],glm::value_ptr(inverseView),64);
            memcpy(o.projection[eye],glm::value_ptr(projection),64);memcpy(o.inverseProjection[eye],glm::value_ptr(inverseProjection),64);
            if(e.auxiliaryValid&&p.temporalMask){
                auto& buffers=e.outputs.eyeFrameBuffers[eye];pd::TextureDesc reject{};
                if(p.temporalMask(p.monoHandle,eye,reject)){
                    o.eyeDepth[eye]=reinterpret_cast<ID3D12Resource*>(buffers.depth.native.resource.value);
                    o.eyeMotion[eye]=reinterpret_cast<ID3D12Resource*>(buffers.motionVectors.native.resource.value);
                    o.eyeReject[eye]=reinterpret_cast<ID3D12Resource*>(reject.native.resource.value);
                }
            }
        }
    }
    if(++p.evaluations==1||p.evaluations%120==0){
        char depthMesh[8]{};GetEnvironmentVariableA("PDDIBR_DEPTH_MESH",depthMesh,sizeof(depthMesh));
        char visible[8]{};GetEnvironmentVariableA("PDDIBR_VISIBLE_MESH",visible,sizeof(visible));
        log::info("mono-dibr-surface",p.srCore&&settings.monoStatic&&visible[0]!='0'&&depthMesh[0]!='1'?"history=visible-depth-mesh->L0-2D views=5 order=DIBR->two-DLSS":"history=L0-2D");
        log::info("mono-dibr",std::format("module={} evaluations={} render={} native=1920x1080 output={}x{} baseline={} convergence={} static={} L1={} vehicles={} auxiliaryValid={} hmd={} applied={}",p.monoHandle,p.evaluations,e.renderId,p.width,p.height,(hmd?glm::length(glm::vec3(hmdOffsets[3]-hmdOffsets[0],hmdOffsets[4]-hmdOffsets[1],hmdOffsets[5]-hmdOffsets[2])):projection.baseline),projection.convergence,e.enableStatic,e.enableL1,e.enableVehicles,e.auxiliaryValid,hmd,g6a_u64(c+G6A_APPLIED)));

    }
    return true;
}
void G6AfwPass::setGpuTimer(diagnostics::GpuTimer* timer){if(p_)p_->timer=timer;}
void G6AfwPass::setSurfaceSource(g6::CameraChannel* source){if(p_)p_->surfaceSource=source;}
bool G6AfwPass::mono() const{return p_&&p_->monoModule;}
bool G6AfwPass::preDlss() const{return p_&&p_->srCore;}
void G6AfwPass::submitted(){if(p_){p_->srFrame=p_->srPendingFrame;p_->srDebug=p_->srPendingDebug;p_->recordingHints=-1;p_->recordingState=-1;p_->recordingMeasurement=-1;if(p_->monoTicket)p_->monoComplete(p_->monoHandle,p_->monoTicket,1);p_->monoTicket=0;p_->command={};}}
void G6AfwPass::cancel(){if(p_){p_->afwGuideValid=false;p_->srFrame=p_->srPendingFrame=0;if(p_->recordingState>=0){auto& h=p_->surfaceFeedback[p_->recordingState];h.completion=0;h.fence.Reset();p_->recordingState=-1;}if(p_->recordingHints>=0){auto& h=p_->holeFeedback[p_->recordingHints];h.completion=0;h.fence.Reset();p_->recordingHints=-1;}if(p_->recordingMeasurement>=0){auto& m=p_->measurements[p_->recordingMeasurement];m.completion=0;m.fence.Reset();p_->recordingMeasurement=-1;}if(p_->command.data)p_->api->CancelCommandContext(p_->command);if(p_->monoTicket)p_->monoComplete(p_->monoHandle,p_->monoTicket,0);p_->monoTicket=0;p_->command={};}}
}
