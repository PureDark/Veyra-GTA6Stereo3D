#include "veyra/engine/DepthStereo.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include <windows.ai.machinelearning.native.h>
#include <winrt/Windows.AI.MachineLearning.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <bit>
#include <cmath>
#include <numbers>
#include <atomic>
#include <fstream>
#include <stdexcept>
#ifdef VEYRA_STEREO_LEIA
#include <SR.hpp>
#endif

namespace veyra::engine {
namespace ml = winrt::Windows::AI::MachineLearning;
using namespace pipeline;
namespace {
#ifdef VEYRA_STEREO_LEIA
// SR-lib owns one process-wide DX12 weaver.
std::atomic_flag weaverInUse{};
struct PhysicalPixels {
    DPI_AWARENESS_CONTEXT previous=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ~PhysicalPixels() { if (previous) SetThreadDpiAwarenessContext(previous); }
};
#endif
void require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}
std::vector<uint8_t> shader(const char* file) {
    std::ifstream stream(runtime::shaderDirectory() / file, std::ios::binary);
    if (!stream) throw std::runtime_error(std::string("Missing stereo shader: ") + file);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}
ComPtr<ID3D12Resource> buffer(ID3D12Device* device, unsigned count) {
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; d.Width=count*sizeof(float);
    d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
    d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR; d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> result;
    winrt::check_hresult(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
        D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&result)));
    return result;
}
void floatView(ID3D12Device* device, ID3D12Resource* res, D3D12_CPU_DESCRIPTOR_HANDLE handle, bool writable) {
    const auto count=static_cast<UINT>(res->GetDesc().Width/sizeof(float));
    if (writable) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC view{}; view.Format=DXGI_FORMAT_R32_FLOAT;
        view.ViewDimension=D3D12_UAV_DIMENSION_BUFFER; view.Buffer.NumElements=count;
        device->CreateUnorderedAccessView(res,nullptr,&view,handle);
    } else {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{}; view.Format=DXGI_FORMAT_R32_FLOAT;
        view.ViewDimension=D3D12_SRV_DIMENSION_BUFFER; view.Buffer.NumElements=count;
        view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        device->CreateShaderResourceView(res,&view,handle);
    }
}
D3D12_CPU_DESCRIPTOR_HANDLE cpu(const ComputePass& p, unsigned slot) {
    return {p.heap->GetCPUDescriptorHandleForHeapStart().ptr+slot*size_t(p.increment)};
}
void dispatch(ID3D12GraphicsCommandList* list, const ComputePass& pass, unsigned srvs,
              std::array<uint32_t,8> constants, unsigned x, unsigned y, unsigned base=0) {
    auto gpu=pass.heap->GetGPUDescriptorHandleForHeapStart().ptr+base*size_t(pass.increment);
    auto data=std::bit_cast<std::array<float,8>>(constants);
    pass.bind(list,data.data(),gpu,gpu+srvs*pass.increment);
    list->Dispatch(x,y,1);
}
ml::TensorFloat tensor(ID3D12Resource* res, std::vector<int64_t> dimensions) {
    auto factory=winrt::get_activation_factory<ml::TensorFloat,ITensorStaticsNative>();
    winrt::com_ptr<IUnknown> result;
    winrt::check_hresult(factory->CreateFromD3D12Resource(res,dimensions.data(),int(dimensions.size()),result.put()));
    return result.as<ml::TensorFloat>();
}
}

struct DepthStereo::Impl {
    unsigned w=0,h=0,mw=0,mh=224;
    unsigned depthMode=0; // relative inverse depth, metric Z, or MoGe point map
    bool temporal=false, historyValid=false, graphPacking=false;
    unsigned nextGuide=0, transfer=0;
    std::array<ComPtr<ID3D12Resource>,2> guides;
    ComPtr<ID3D12Resource> mono,input,depth,bounds,cut,envelope,lowerTap,upperTap,pair;
    ComputePass detect,prep,range,guide,dilate,project,resolve,flat;
    ComPtr<ID3D12Resource> transportLuma,transportMixedLuma,transportMixedUV,transportDataUV,transportTable,transportVectors,transportUiMask;
    ComputePass calibrate,decode,camera,rgbCalibrate,rgbDecode;
    ComPtr<ID3D12Resource> transportRgb;
    ComPtr<ID3D12Resource> dumpLuma,dumpTable;
    ComPtr<ID3D12Fence> dumpFence;
    ComPtr<ID3D12CommandQueue> dumpQueue;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT dumpFootprint{};
    UINT64 dumpBytes=0;
    std::filesystem::path dumpPath;
    unsigned dumpFrames=0,dumpState=0; // 0 armed, 1 copy recorded, 2 fence signalled, 3 saved

    std::array<ComputePass,2> crop;
    std::array<ComPtr<ID3D12Resource>,2> cropped;
    GraphicsPass display;
    ComPtr<ID3D12Resource> stereoMotion;
    std::array<ComPtr<ID3D12Resource>,2> sourceShift;
    ID3D12Resource* monoMotion=nullptr;
    ComputePass packMotion;
    void attachWeaver(ID3D12Device*,HWND,DXGI_FORMAT);
    void drawPair(ID3D12GraphicsCommandList* list, StateTracker& states, ID3D12Resource* target,
                  D3D12_CPU_DESCRIPTOR_HANDLE rtv);
    ml::LearningModelSession session{nullptr};
    ml::LearningModelBinding binding{nullptr};
#ifdef VEYRA_STEREO_LEIA
    SimulatedReality::SRInterfaceDX12* weaver=nullptr;
    HWND window=nullptr;
    bool ownsWeaver=false, lens=false;
    bool lensHintsAvailable=true;
    uint64_t retryAfter=0;
    void updateLens() {
        const bool focused=GetAncestor(window,GA_ROOT)==GetForegroundWindow();
        if (!lensHintsAvailable || focused==lens || GetTickCount64()<retryAfter) return;
        auto hr=focused?SimulatedReality::SREnableLensHint():SimulatedReality::SRDisableLensHint();
        if (SUCCEEDED(hr)) lens=focused;
        else if (hr==E_NOINTERFACE) lensHintsAvailable=false;
        else {
            retryAfter=GetTickCount64()+5000;
            log::warn("depth-stereo",std::format("Leia lens hint failed hr=0x{:08X}",unsigned(hr)));
        }
    }
    ~Impl() {
        if (lens) SimulatedReality::SRDisableLensHint();
        if (weaver) weaver->Delete();
        if (ownsWeaver) weaverInUse.clear();
    }
#endif
};
DepthStereo::DepthStereo()=default;
DepthStereo::~DepthStereo()=default;
void DepthStereo::open(ID3D12Device* device, ID3D12CommandQueue* queue, HWND window,
                       const std::filesystem::path& dir, unsigned width, unsigned height,
                       DXGI_FORMAT fmt, StereoSettings settings,bool graphPacking) try {
    require(width && height && width<=D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION/2 &&
            settings.valid() && settings.output>=1,"Unsupported stereo extent or mode");
#ifndef VEYRA_STEREO_LEIA
    require(settings.output!=2,"LeiaSR requires a build with VEYRA_SRLIB_ROOT");
    (void)window;
#endif
    p_=std::make_unique<Impl>();
    auto& p=*p_;
    p.graphPacking=graphPacking;
    p.w=width; p.h=height; p.mw=settings.model==0?384:392; p.temporal=settings.model==2 || settings.model==5;
    p.depthMode=settings.model==6 ? 2u : (settings.usesMeters() ? 1u : 0u);
    const wchar_t* files[]={L"zipdepth.onnx",L"dav2-small.onnx",L"vda-small.onnx",
                            L"dav2-metric-indoor.onnx",L"dav2-metric-outdoor.onnx",
                            L"vda-metric-small.onnx",L"moge-2-small.onnx"};
    if (settings.transport()) { p.mw=1920; p.mh=1080; p.depthMode=3; }
    const unsigned plane=p.mw*p.mh;
    p.input=buffer(device,plane*3*(p.temporal?2:1)); p.depth=buffer(device,plane*(p.depthMode==2 ? 7 : 1)); p.bounds=buffer(device,8); p.cut=buffer(device,1);
    if (!settings.transport()) {
        auto path=dir/files[settings.model];
        if (!std::filesystem::is_regular_file(path)) throw std::runtime_error("Missing depth model: "+winrt::to_string(path.wstring()));
        auto model=ml::LearningModel::LoadFromFilePath(path.wstring());
        auto factory=winrt::get_activation_factory<ml::LearningModelDevice,ILearningModelDeviceFactoryNative>();
        winrt::com_ptr<IUnknown> native;
        winrt::check_hresult(factory->CreateFromD3D12CommandQueue(queue,native.put()));
        p.session=ml::LearningModelSession(model,native.as<ml::LearningModelDevice>());
        p.binding=ml::LearningModelBinding(p.session);
        auto inShape=std::vector<int64_t>{1,3,p.mh,p.mw};
        if (p.temporal) inShape.insert(inShape.begin()+1,2);
        auto outShape=model.OutputFeatures().GetAt(0).as<ml::TensorFeatureDescriptor>().Shape();
        std::vector<int64_t> out(outShape.begin(),outShape.end());
        // Some exporters leave symbolic singleton axes even with a fixed input.
        require(out.size()>=2 && out.size()<=4,"Unexpected model output rank");
        if (p.depthMode==2) {
            require(out==std::vector<int64_t>{1,p.mh,p.mw,7},"Unexpected MoGe geometry shape");
        } else {
            std::fill(out.begin(),out.end(),1); out[out.size()-2]=p.mh; out.back()=p.mw;
        }
        winrt::Windows::Foundation::Collections::PropertySet props;
        props.Insert(L"DisableTensorCpuSync",winrt::box_value(true));
        p.binding.Bind(L"image",tensor(p.input.Get(),inShape));
        p.binding.Bind(p.depthMode==2 ? L"geometry" : L"depth",tensor(p.depth.Get(),out),props);
    } else {
        p.transportLuma=makeTexture(device,3840,2160,DXGI_FORMAT_R16_UNORM,false);
        p.transportMixedLuma=makeTexture(device,3840,2160,DXGI_FORMAT_R16_UNORM,false);
        p.transportMixedUV=makeTexture(device,1920,1080,DXGI_FORMAT_R16G16_UNORM,false);
        p.transportDataUV=makeTexture(device,1920,1080,DXGI_FORMAT_R16G16_UNORM,false);
        p.transportRgb=makeTexture(device,2880,2160,DXGI_FORMAT_R8G8B8A8_UNORM,false);
        p.transportTable=buffer(device,4896); p.transportVectors=buffer(device,plane*2); p.transportUiMask=buffer(device,plane+plane/8+2);
        require(p.transportLuma && p.calibrate.create(device,shader("G6Calibrate.dxil"),6,5,1) &&
                p.decode.create(device,shader("G6Decode.dxil"),8,5,3) &&
                p.camera.create(device,shader("StereoCamera.dxil"),2,1,1) &&
                p.rgbCalibrate.create(device,shader("G6RgbCalibrate.dxil"),6,5,1) &&
                p.rgbDecode.create(device,shader("G6RgbDecode.dxil"),8,5,3),"Cannot initialize G6D2 decoder");
        wchar_t dumpDirectory[32768]{};
        const auto dumpLength=GetEnvironmentVariableW(L"VEYRA_G6_DUMP",dumpDirectory,32768);
        if(dumpLength && dumpLength<32768) {
            p.dumpPath=dumpDirectory; std::filesystem::create_directories(p.dumpPath);
            p.dumpQueue=queue;
            winrt::check_hresult(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&p.dumpFence)));
            auto readback=[&](UINT64 bytes) {
                auto d=p.transportTable->GetDesc(); d.Width=bytes; d.Flags=D3D12_RESOURCE_FLAG_NONE;
                D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_READBACK;
                ComPtr<ID3D12Resource> result;
                winrt::check_hresult(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&result)));
                return result;
            };
            auto d=p.transportLuma->GetDesc();
            device->GetCopyableFootprints(&d,0,1,0,&p.dumpFootprint,nullptr,nullptr,&p.dumpBytes);
            p.dumpLuma=readback(p.dumpBytes); p.dumpTable=readback(4896*4);
        }
        for(auto* pass:{&p.calibrate,&p.decode}) {
            makeSrv(device,p.transportMixedLuma.Get(),DXGI_FORMAT_R16_UNORM,cpu(*pass,0));
            makeSrv(device,p.transportMixedUV.Get(),DXGI_FORMAT_R16G16_UNORM,cpu(*pass,2));
            makeSrv(device,p.transportLuma.Get(),DXGI_FORMAT_R16_UNORM,cpu(*pass,3));
            makeSrv(device,p.transportDataUV.Get(),DXGI_FORMAT_R16G16_UNORM,cpu(*pass,4));
        }
        makeSrv(device,p.transportMixedLuma.Get(),DXGI_FORMAT_R16_UNORM,cpu(p.calibrate,1));
        floatView(device,p.transportTable.Get(),cpu(p.calibrate,5),true);
        floatView(device,p.transportTable.Get(),cpu(p.decode,1),false);
        floatView(device,p.depth.Get(),cpu(p.decode,5),true);
        floatView(device,p.transportVectors.Get(),cpu(p.decode,6),true);
        floatView(device,p.transportUiMask.Get(),cpu(p.decode,7),true);
        floatView(device,p.transportTable.Get(),cpu(p.camera,0),false);
        floatView(device,p.bounds.Get(),cpu(p.camera,1),true);
        for(auto* pass:{&p.rgbCalibrate,&p.rgbDecode}){
            makeSrv(device,p.transportRgb.Get(),DXGI_FORMAT_R8G8B8A8_UNORM,cpu(*pass,0));
            makeSrv(device,p.transportMixedUV.Get(),DXGI_FORMAT_R16G16_UNORM,cpu(*pass,2));
            makeSrv(device,p.transportLuma.Get(),DXGI_FORMAT_R16_UNORM,cpu(*pass,3));
            makeSrv(device,p.transportDataUV.Get(),DXGI_FORMAT_R16G16_UNORM,cpu(*pass,4));
        }
        makeSrv(device,p.transportMixedLuma.Get(),DXGI_FORMAT_R16_UNORM,cpu(p.rgbCalibrate,1));
        floatView(device,p.transportTable.Get(),cpu(p.rgbCalibrate,5),true);
        floatView(device,p.transportTable.Get(),cpu(p.rgbDecode,1),false);
        floatView(device,p.depth.Get(),cpu(p.rgbDecode,5),true);
        floatView(device,p.transportVectors.Get(),cpu(p.rgbDecode,6),true);
        floatView(device,p.transportUiMask.Get(),cpu(p.rgbDecode,7),true);
    }
    require(p.detect.create(device,shader("StereoCut.dxil"),3,2,1,8,0,true) &&
            p.prep.create(device,shader("StereoInput.dxil"),3,2,1,8,0,true) &&
            (p.depthMode==1 || p.range.create(device,shader(p.depthMode==2 ? "StereoGeometry.dxil" : "StereoRange.dxil"),3,2,1)) &&
            p.guide.create(device,shader("StereoGuide.dxil"),12,5,1) &&
            p.dilate.create(device,shader("StereoEnvelope.dxil"),4,1,1) &&
            p.project.create(device,shader("StereoProject.dxil"),14,4,3,8,0,true) &&
            p.resolve.create(device,shader("StereoResolve.dxil"),p.graphPacking?12:4,3,1) &&
            (p.graphPacking || (p.flat.create(device,shader("StereoFlatPair.dxil"),2,1,1,8,0,true) &&
            p.display.create(device,shader("StereoDisplay_vs.dxil"),shader("StereoDisplay_ps.dxil"),1,fmt))),
            "Unable to create stereo shader pipelines");
    floatView(device,p.input.Get(),cpu(p.detect,1),false);
    floatView(device,p.cut.Get(),cpu(p.detect,2),true);
    floatView(device,p.cut.Get(),cpu(p.prep,1),false);
    floatView(device,p.input.Get(),cpu(p.prep,2),true);
    if (p.depthMode!=1) {
        floatView(device,p.depth.Get(),cpu(p.range,0),false);
        floatView(device,p.cut.Get(),cpu(p.range,1),false);
        floatView(device,p.bounds.Get(),cpu(p.range,2),true);
    }
    const auto guideFormat=p.depthMode==3?DXGI_FORMAT_R32G32B32A32_FLOAT:DXGI_FORMAT_R16G16B16A16_FLOAT;
    for (auto& g : p.guides) {
        g=makeTexture(device,p.mw,p.mh,guideFormat,true);
        require(g.Get()!=nullptr,"Unable to allocate stereo depth guide");
    }
    p.envelope=makeTexture(device,p.mw,p.mh,DXGI_FORMAT_R32_FLOAT,true);
    require(p.envelope.Get()!=nullptr,"Unable to allocate stereo depth envelope");
    // Both tables stay immutable while commands from earlier frames execute.
    for (unsigned i=0;i<2;++i) {
        const unsigned base=i*6;
        floatView(device,p.input.Get(),cpu(p.guide,base),false);
        floatView(device,p.depth.Get(),cpu(p.guide,base+1),false);
        floatView(device,p.bounds.Get(),cpu(p.guide,base+2),false);
        floatView(device,p.cut.Get(),cpu(p.guide,base+3),false);
        makeSrv(device,p.guides[i^1].Get(),guideFormat,cpu(p.guide,base+4));
        makeUav(device,p.guides[i].Get(),guideFormat,cpu(p.guide,base+5));
        makeSrv(device,p.guides[i].Get(),guideFormat,cpu(p.dilate,i*2));
        makeUav(device,p.envelope.Get(),DXGI_FORMAT_R32_FLOAT,cpu(p.dilate,i*2+1));
        makeSrv(device,p.guides[i].Get(),guideFormat,cpu(p.project,i*7));
        makeSrv(device,p.envelope.Get(),DXGI_FORMAT_R32_FLOAT,cpu(p.project,i*7+2));
        floatView(device,p.bounds.Get(),cpu(p.project,i*7+3),false);
    }
    resize(device,width,height,fmt);
    if (settings.output==2) p.attachWeaver(device,window,fmt);
} catch (const winrt::hresult_error& e) { throw std::runtime_error(winrt::to_string(e.message())); }

DepthStereo::HeadSample DepthStereo::trackedHead() {
    HeadSample result;
#ifdef VEYRA_STEREO_LEIA
    SimulatedReality::SRHeadData h{};
    try { if(SimulatedReality::SRGetHead(&h)!=S_OK)return result; }catch(...){return result;}
    result.frame=h.frameId;result.time=h.time;
    result.eyes={float(h.eyeLeft.x)*.001f,float(h.eyeLeft.y)*.001f,float(h.eyeLeft.z)*.001f,
                 float(h.eyeRight.x)*.001f,float(h.eyeRight.y)*.001f,float(h.eyeRight.z)*.001f};
    result.valid=std::all_of(result.eyes.begin(),result.eyes.end(),[](float f){return std::isfinite(f);});
#endif
    return result;
}

void DepthStereo::Impl::attachWeaver(ID3D12Device* device,HWND hwnd,DXGI_FORMAT fmt) {
#ifdef VEYRA_STEREO_LEIA
    require(!weaverInUse.test_and_set(),"Another Veyra presentation already owns the LeiaSR weaver");
    ownsWeaver=true; window=hwnd;
    PhysicalPixels physical;
    SimulatedReality::SRRequestTracking(SimulatedReality::SR_TRACK_HEAD);
    winrt::check_hresult(SimulatedReality::CreateSRInterfaceDX12(device,window,&weaver));
    require(weaver,"LeiaSR did not return a weaver");
    weaver->SetShaderSRGBConversion(false,false);
    weaver->SetInputTexture(pair.Get()); weaver->SetOutputFormat(fmt);
    updateLens();
#else
    throw std::runtime_error("LeiaSR requires a build with VEYRA_SRLIB_ROOT");
#endif
}

void DepthStereo::openWeaver(ID3D12Device* device,HWND window,unsigned width,unsigned height,DXGI_FORMAT fmt) try {
    p_=std::make_unique<Impl>();
    require(p_->flat.create(device,shader("StereoFlatPair.dxil"),2,1,1,8,0,true),"Cannot create Leia input pass");
    resize(device,width,height,fmt);
    p_->attachWeaver(device,window,fmt);
} catch (const winrt::hresult_error& e) { throw std::runtime_error(winrt::to_string(e.message())); }

void DepthStereo::resize(ID3D12Device* device,unsigned width,unsigned height,DXGI_FORMAT fmt) {
    auto& p=*p_;
    require(width && height && width<=D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION/2,"Unsupported stereo output size");
    if (p.mono && width==p.w && height==p.h) return;
    auto mono=makeTexture(device,width,height,fmt,false);
    ComPtr<ID3D12Resource> pair;
    if (!p.graphPacking) pair=makeTexture(device,width*2,height,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    require(mono && (p.graphPacking || pair),"Unable to allocate stereo textures");
#ifdef VEYRA_STEREO_LEIA
    if (p.weaver) p.weaver->SetInputTexture(pair.Get());
#endif
    p.mono=std::move(mono);
    p.historyValid=false; p.pair=std::move(pair);
    p.w=width; p.h=height;
    if (!p.graphPacking) {
        makeSrv(device,p.mono.Get(),fmt,cpu(p.flat,0));
        makeUav(device,p.pair.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(p.flat,1));
    }
    if (!p.prep.heap) return; // Display-only instance has no inference or reprojection resources.
    p.lowerTap=makeTexture(device,width*2,height,DXGI_FORMAT_R32_UINT,true);
    p.upperTap=makeTexture(device,width*2,height,DXGI_FORMAT_R32_UINT,true);
    require(p.lowerTap && p.upperTap,"Unable to allocate stereo visibility maps");
    makeSrv(device,p.mono.Get(),fmt,cpu(p.detect,0));
    makeSrv(device,p.mono.Get(),fmt,cpu(p.prep,0));
    for (unsigned i=0;i<2;++i) {
        makeSrv(device,p.mono.Get(),fmt,cpu(p.project,i*7+1));
        makeUav(device,p.lowerTap.Get(),DXGI_FORMAT_R32_UINT,cpu(p.project,i*7+4));
        makeUav(device,p.upperTap.Get(),DXGI_FORMAT_R32_UINT,cpu(p.project,i*7+5));
        // Unused on display-only / zero-motion paths. DX12 still needs a valid null descriptor.
        D3D12_UNORDERED_ACCESS_VIEW_DESC nullShift{}; nullShift.Format=DXGI_FORMAT_R16_FLOAT;
        nullShift.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(nullptr,nullptr,&nullShift,cpu(p.project,i*7+6));
    }
    for(unsigned table=p.graphPacking?1:0;table<(p.graphPacking?3u:1u);++table){
        makeSrv(device,p.mono.Get(),fmt,cpu(p.resolve,table*4));
        makeSrv(device,p.lowerTap.Get(),DXGI_FORMAT_R32_UINT,cpu(p.resolve,table*4+1));
        makeSrv(device,p.upperTap.Get(),DXGI_FORMAT_R32_UINT,cpu(p.resolve,table*4+2));
    }
    if (!p.graphPacking) {
        makeUav(device,p.pair.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpu(p.resolve,3));
        makeSrv(device,p.pair.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,p.display.heap->GetCPUDescriptorHandleForHeapStart());
    }
}

void DepthStereo::preparePacked(ID3D12Device* device,DXGI_FORMAT fmt,ID3D12Resource* even,ID3D12Resource* odd,
                                ID3D12Resource* monoMotion) try {
    auto& p=*p_;
    makeUav(device,even,fmt,cpu(p.resolve,7));
    makeUav(device,odd,fmt,cpu(p.resolve,11));
    if (!monoMotion) return;
    p.monoMotion=monoMotion;
    p.stereoMotion=makeTexture(device,p.w,p.h,DXGI_FORMAT_R16G16_FLOAT,true);
    require(p.stereoMotion && p.packMotion.create(device,shader("StereoPackMotion.dxil"),14,6,1,8,0,true),"Cannot allocate SBS motion guidance");
    for(auto& shift:p.sourceShift){
        shift=makeTexture(device,p.w,p.h,DXGI_FORMAT_R16_FLOAT,true);
        require(shift.Get()!=nullptr,"Cannot allocate disparity history for SBS motion");
    }
    for (unsigned i=0;i<2;++i) {
        unsigned base=i*7;
        makeUav(device,p.sourceShift[i].Get(),DXGI_FORMAT_R16_FLOAT,cpu(p.project,i*7+6));
        makeSrv(device,monoMotion,DXGI_FORMAT_R16G16_FLOAT,cpu(p.packMotion,base));
        makeSrv(device,p.lowerTap.Get(),DXGI_FORMAT_R32_UINT,cpu(p.packMotion,base+1));
        makeSrv(device,p.upperTap.Get(),DXGI_FORMAT_R32_UINT,cpu(p.packMotion,base+2));
        makeSrv(device,p.sourceShift[i].Get(),DXGI_FORMAT_R16_FLOAT,cpu(p.packMotion,base+3));
        makeSrv(device,p.sourceShift[i^1].Get(),DXGI_FORMAT_R16_FLOAT,cpu(p.packMotion,base+4));
        floatView(device,p.cut.Get(),cpu(p.packMotion,base+5),false);
        makeUav(device,p.stereoMotion.Get(),DXGI_FORMAT_R16G16_FLOAT,cpu(p.packMotion,base+6));
    }
} catch (const winrt::hresult_error& e) { throw std::runtime_error(winrt::to_string(e.message())); }

ID3D12Resource* DepthStereo::packedMotion() const { return p_->stereoMotion.Get(); }

void DepthStereo::recordPacked(ID3D12GraphicsCommandList* list,ID3D12Resource* destination,unsigned parity,
                              const StereoSettings& settings,bool reset,bool useMotion) {
    auto& p=*p_;
    recordProjection(list,destination,{},settings,reset,(parity+1)*4);
    if (!useMotion) return;
    StateTracker states;
    auto* previous=p.sourceShift[p.nextGuide].Get(); // recordPair advanced the ping-pong index.
    auto* current=p.sourceShift[p.nextGuide^1].Get();
    for(auto* r : {p.monoMotion,p.lowerTap.Get(),p.upperTap.Get(),previous,current,p.cut.Get()})
        states.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.stereoMotion.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    dispatch(list,p.packMotion,6,{p.w,p.h},(p.w+7)/8,(p.h+7)/8,p.nextGuide*7);
    for(auto* r : {p.monoMotion,p.lowerTap.Get(),p.upperTap.Get(),previous,current,p.cut.Get(),p.stereoMotion.Get()})
        states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);
}

void DepthStereo::recordInput(ID3D12GraphicsCommandList* list,ID3D12Resource* source,unsigned transfer,bool reset) {
    auto& p=*p_;
    StateTracker states;
    p.transfer=transfer;
    reset=reset || !p.historyValid;
    states.transition(list,source,D3D12_RESOURCE_STATE_COPY_SOURCE);
    states.transition(list,p.mono.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(p.mono.Get(),source);
    states.transition(list,source,D3D12_RESOURCE_STATE_COMMON);
    states.transition(list,p.mono.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.input.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.cut.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    dispatch(list,p.detect,2,{p.mw,p.mh,p.temporal,reset,transfer},1,1);
    states.transition(list,p.cut.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.input.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    dispatch(list,p.prep,2,{p.mw,p.mh,p.temporal,reset,transfer},(p.mw+7)/8,(p.mh+7)/8);
    states.transition(list,p.cut.Get(),D3D12_RESOURCE_STATE_COMMON);
    states.transition(list,p.input.Get(),D3D12_RESOURCE_STATE_COMMON);
    states.transition(list,p.mono.Get(),D3D12_RESOURCE_STATE_COMMON);
}
void DepthStereo::evaluate() try {
    if (p_->depthMode==3) {
        auto& p=*p_;
        if(p.dumpState==1) {
            winrt::check_hresult(p.dumpQueue->Signal(p.dumpFence.Get(),1)); p.dumpState=2;
        } else if(p.dumpState==2 && p.dumpFence->GetCompletedValue()>=1) {
            auto save=[&](ID3D12Resource* resource,UINT64 bytes,const wchar_t* name) {
                void* data=nullptr; D3D12_RANGE read{0,SIZE_T(bytes)};
                winrt::check_hresult(resource->Map(0,&read,&data));
                std::ofstream file(p.dumpPath/name,std::ios::binary);
                file.write(static_cast<const char*>(data),std::streamsize(bytes));
                D3D12_RANGE written{0,0}; resource->Unmap(0,&written);
            };
            save(p.dumpLuma.Get(),p.dumpBytes,L"capture.luma.u16");
            save(p.dumpTable.Get(),4896*4,L"capture.table.f32");
            std::ofstream(p.dumpPath/L"capture.txt")<<"width=3840\nheight=2160\nrowPitch="<<p.dumpFootprint.Footprint.RowPitch<<"\nformat=P010-Y-R16_UNORM\n";
            p.dumpState=3;
            log::info("g6d2","Saved one raw luma frame and calibration table");
        }
        return;
    }
    auto result=p_->session.Evaluate(p_->binding,L"stereo");
    winrt::check_hresult(result.ErrorStatus());
} catch (const winrt::hresult_error& e) { throw std::runtime_error(winrt::to_string(e.message())); }
void DepthStereo::prepareTransportColor(ID3D12Device* device,ID3D12Resource* primary,ID3D12Resource* extra) {
    auto& p=*p_; require(p.depthMode==3,"Not a G6D2 session");
    ID3D12Resource* sources[]={primary,extra};
    for(unsigned i=0;i<2;++i)if(auto* source=sources[i]) {
        auto desc=source->GetDesc();
        p.cropped[i]=makeTexture(device,unsigned(desc.Width),desc.Height,desc.Format,true);
        require(p.cropped[i] && p.crop[i].create(device,shader("G6Color.dxil"),3,2,1,8,0,true),"Cannot initialize G6D2 color extraction");
        makeSrv(device,source,desc.Format,cpu(p.crop[i],0));
        floatView(device,p.transportTable.Get(),cpu(p.crop[i],1),false);
        makeUav(device,p.cropped[i].Get(),desc.Format,cpu(p.crop[i],2));
    }
}
void DepthStereo::recordTransport(ID3D12GraphicsCommandList* list,ID3D12Resource* raw,unsigned slice,unsigned pairId,bool paired,unsigned uploadPitch,ID3D12Resource* mixed,unsigned mixedPitch,bool rgbSingle) {
    auto& p=*p_; StateTracker states;
    paired=paired&&raw&&mixed;
    auto copy=[&](ID3D12Resource* source,unsigned pitch,ID3D12Resource* y,ID3D12Resource* uv) {
        if(!source)return;
        const bool upload=source->GetDesc().Dimension==D3D12_RESOURCE_DIMENSION_BUFFER;
        if(!upload)states.transition(list,source,D3D12_RESOURCE_STATE_COPY_SOURCE);
        for(unsigned plane=0;plane<2;++plane) {
            auto* target=plane?uv:y;
            states.transition(list,target,D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION src{source,upload?D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT:D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            if(upload)src.PlacedFootprint={plane?uint64_t(pitch)*2160:0,{plane?DXGI_FORMAT_R16G16_UNORM:DXGI_FORMAT_R16_UNORM,plane?1920u:3840u,plane?1080u:2160u,1,pitch}};
            else src.SubresourceIndex=slice*source->GetDesc().MipLevels+plane*source->GetDesc().MipLevels*source->GetDesc().DepthOrArraySize;
            D3D12_TEXTURE_COPY_LOCATION dst{target,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        }
        if(!upload)states.transition(list,source,D3D12_RESOURCE_STATE_COMMON);
    };
    if(rgbSingle){
        paired=paired&&raw->GetDesc().Dimension==D3D12_RESOURCE_DIMENSION_BUFFER&&uploadPitch>=11520;
        if(paired){
            states.transition(list,p.transportRgb.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION src{raw,D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            src.PlacedFootprint={0,{DXGI_FORMAT_R8G8B8A8_UNORM,2880,2160,1,uploadPitch}};
            D3D12_TEXTURE_COPY_LOCATION dst{p.transportRgb.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        }
        states.transition(list,p.transportRgb.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    }else{
        copy(mixed,mixedPitch,p.transportMixedLuma.Get(),p.transportMixedUV.Get());
        copy(raw,uploadPitch,p.transportLuma.Get(),p.transportDataUV.Get());
    }
    for(auto* r:{p.transportMixedLuma.Get(),p.transportMixedUV.Get(),p.transportLuma.Get(),p.transportDataUV.Get()})
        states.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.transportTable.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    dispatch(list,rgbSingle?p.rgbCalibrate:p.calibrate,5,{pairId,paired?1u:0u},1,1);
    states.transition(list,p.transportTable.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.depth.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    states.transition(list,p.transportVectors.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    states.transition(list,p.transportUiMask.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    dispatch(list,rgbSingle?p.rgbDecode:p.decode,5,{},8100,1);
    if(!rgbSingle && p.dumpLuma && p.dumpState==0 && ++p.dumpFrames==30) {
        states.transition(list,p.transportLuma.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        states.transition(list,p.transportTable.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION dst{p.dumpLuma.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}; dst.PlacedFootprint=p.dumpFootprint;
        D3D12_TEXTURE_COPY_LOCATION src{p.transportLuma.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        list->CopyBufferRegion(p.dumpTable.Get(),0,p.transportTable.Get(),0,4896*4);
        p.dumpState=1;
    }
    for(auto* r:{p.transportRgb.Get(),p.transportMixedLuma.Get(),p.transportMixedUV.Get(),p.transportLuma.Get(),p.transportDataUV.Get(),p.transportTable.Get(),p.depth.Get(),p.transportVectors.Get(),p.transportUiMask.Get()})
        states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);
}
void DepthStereo::recordTransportColor(ID3D12GraphicsCommandList* list,ID3D12Resource* source,unsigned index) {
    auto& p=*p_; StateTracker states; auto* temp=p.cropped.at(index).Get();
    states.transition(list,source,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.transportTable.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,temp,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const auto desc=source->GetDesc();
    dispatch(list,p.crop[index],2,{},(unsigned(desc.Width)+7)/8,(desc.Height+7)/8);
    states.transition(list,temp,D3D12_RESOURCE_STATE_COPY_SOURCE);
    states.transition(list,source,D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(source,temp);
    for(auto* r:{source,temp,p.transportTable.Get()})states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);
}
ID3D12Resource* DepthStereo::transportDepth() const { return p_->depth.Get(); }
ID3D12Resource* DepthStereo::transportMotion() const { return p_->transportVectors.Get(); }
ID3D12Resource* DepthStereo::transportUiMask() const { return p_->transportUiMask.Get(); }
ID3D12Resource* DepthStereo::transportStatus() const { return p_->transportTable.Get(); }

void DepthStereo::Impl::drawPair(ID3D12GraphicsCommandList* list, StateTracker& states, ID3D12Resource* target,
                                 D3D12_CPU_DESCRIPTOR_HANDLE rtv) {
    states.transition(list,pair.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    states.transition(list,target,D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_VIEWPORT vp{0,0,float(w),float(h),0,1};
    D3D12_RECT rect{0,0,LONG(w),LONG(h)};
    list->RSSetViewports(1,&vp); list->RSSetScissorRects(1,&rect);
    list->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
#ifdef VEYRA_STEREO_LEIA
    if (weaver) {
        PhysicalPixels physical;
        updateLens();
        weaver->Weave(list,vp,rect);
    }
    else
#endif
    {
        ID3D12DescriptorHeap* heaps[]={display.heap.Get()};
        list->SetDescriptorHeaps(1,heaps); list->SetGraphicsRootSignature(display.rootSig.Get());
        list->SetPipelineState(display.pso.Get());
        list->SetGraphicsRootDescriptorTable(1,display.heap->GetGPUDescriptorHandleForHeapStart());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST); list->DrawInstanced(3,1,0,0);
    }
}

void DepthStereo::recordFlatPair(ID3D12GraphicsCommandList* list,ID3D12Resource* target,D3D12_CPU_DESCRIPTOR_HANDLE rtv,bool packed) {
    auto& p=*p_;
    StateTracker states;
    states.transition(list,target,D3D12_RESOURCE_STATE_COPY_SOURCE);
    states.transition(list,p.mono.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(p.mono.Get(),target);
    states.transition(list,p.mono.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.pair.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    dispatch(list,p.flat,1,{p.w,p.h,packed},(p.w+7)/8,(p.h+7)/8);
    p.drawPair(list,states,target,rtv);
    for (auto* resource : {target,p.mono.Get(),p.pair.Get()})
        states.transition(list,resource,D3D12_RESOURCE_STATE_COMMON);
    p.historyValid=false;
}

void DepthStereo::recordPair(ID3D12GraphicsCommandList* list,ID3D12Resource* target,
                             D3D12_CPU_DESCRIPTOR_HANDLE rtv,const StereoSettings& settings,bool reset) {
    recordProjection(list,target,rtv,settings,reset,0);
}

void DepthStereo::recordProjection(ID3D12GraphicsCommandList* list,ID3D12Resource* target,
                                  D3D12_CPU_DESCRIPTOR_HANDLE rtv,const StereoSettings& settings,bool reset,unsigned descriptorBase) {
    auto& p=*p_;
    StateTracker states;
    states.transition(list,p.depth.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.bounds.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    states.transition(list,p.cut.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    reset=reset || !p.historyValid;
    const float tanHalfFov=std::tan(settings.horizontalFov*std::numbers::pi_v<float>/360.f);
    if (p.depthMode==0) dispatch(list,p.range,2,{p.mw*p.mh,reset},1,1);
    const bool estimateFov=p.depthMode==2 && settings.autoMogeFov && settings.projectionMode!=5;
    if (p.depthMode==2)
        dispatch(list,p.range,2,{std::bit_cast<uint32_t>(tanHalfFov),std::bit_cast<uint32_t>(float(p.w)/p.h),
                                 estimateFov,reset},1,1);
    if(settings.transport()) {
        states.transition(list,p.transportTable.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        dispatch(list,p.camera,1,{std::bit_cast<uint32_t>(settings.eyeSeparationMm*.001f),
            std::bit_cast<uint32_t>(settings.convergenceMm*.001f),std::bit_cast<uint32_t>(settings.screenWidthMm*.001f),
            std::bit_cast<uint32_t>(settings.viewingDistanceMm*.001f),std::bit_cast<uint32_t>(settings.physicalEyeSeparationMm*.001f),
            std::bit_cast<uint32_t>(settings.referenceDepthMm*.001f),std::bit_cast<uint32_t>(settings.referenceScalePercent*.01f),
            settings.projectionMode|(settings.keepFovConstraint?256u:0u)|(settings.swapEyes?512u:0u)|(settings.physicalParameters?1024u:0u)},1,1);
        states.transition(list,p.transportTable.Get(),D3D12_RESOURCE_STATE_COMMON);
    }
    states.transition(list,p.bounds.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    auto* current=p.guides[p.nextGuide].Get();
    auto* previous=p.guides[p.nextGuide^1].Get();
    states.transition(list,previous,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.input.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,current,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    // Metric guides store 0.5 m / Z. Applying the scale below gives the
    // per-eye shift fx * baseline / 2 * (1/Z - 1/Z0) before the safety cap.
    const auto projection=stereoProjection(settings,tanHalfFov,settings.screenWidthMm*.001f);
    const bool physical=settings.physicalParameters&&settings.physicalDepth();
    const float planeMeters=physical?projection.convergence:3.f*std::exp2((50.f-settings.convergence)/25.f);
    float convergenceValue=settings.usesMeters()?0.5f/planeMeters:settings.convergence/100.f;
    float disparityScale=settings.usesMeters()?(physical?projection.baseline:settings.strength*0.0032f)/(estimateFov?1.f:tanHalfFov):settings.strength/1000.f;
    if(physical&&settings.transport()) {
        const auto [a,b]=nativeDepthCoefficients(settings);
        // Guide uses reverse-Z ordering, independently of the source depth direction.
        const float signedB=settings.nativeReversed?b:-b;
        convergenceValue=settings.nativeReversed?a+b/planeMeters:1-a-b/planeMeters;
        disparityScale=projection.baseline/(2*tanHalfFov*signedB);
    }
    if(physical&&!projection.valid)disparityScale=0;
    if(settings.swapEyes)disparityScale=-disparityScale;
    const auto convergence=std::bit_cast<uint32_t>(convergenceValue);
    dispatch(list,p.guide,5,{p.mw,p.mh,p.temporal,reset,convergence,p.depthMode|(settings.transport()&&!settings.nativeReversed?256u:0u)},(p.mw+7)/8,(p.mh+7)/8,p.nextGuide*6);
    states.transition(list,current,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.envelope.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    dispatch(list,p.dilate,1,{p.mw,p.mh,settings.usesMeters()?1u:settings.transport()?2u:0u},(p.mw+7)/8,(p.mh+7)/8,p.nextGuide*2);
    states.transition(list,p.envelope.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.mono.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.lowerTap.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    states.transition(list,p.upperTap.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    std::array<uint32_t,8> args{p.w,p.h,p.mw,p.mh,std::bit_cast<uint32_t>(disparityScale),
                                convergence,1,p.transfer};
    const auto gx=(p.w+7)/8, gy=(p.h+7)/8;
    auto* shift=p.sourceShift[p.nextGuide].Get();
    if (shift) states.transition(list,shift,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    dispatch(list,p.project,4,args,gx,gy,p.nextGuide*7);
    states.uavBarrier(list,p.lowerTap.Get());
    states.uavBarrier(list,p.upperTap.Get());
    args[6]=(shift?2u:0u) | (estimateFov?4u:0u) | (settings.transport()?8u:0u);
    dispatch(list,p.project,4,args,gx,gy,p.nextGuide*7);
    if (shift) states.transition(list,shift,D3D12_RESOURCE_STATE_COMMON);
    states.transition(list,p.lowerTap.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    states.transition(list,p.upperTap.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    auto* resolved=p.graphPacking ? target : p.pair.Get();
    states.transition(list,resolved,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    // The hole search must cover the narrowest allowed automatic FOV (30 degrees).
    const float maxScale=estimateFov ? std::abs(disparityScale)/std::tan(std::numbers::pi_v<float>/12.f) : std::abs(disparityScale);
    const unsigned radius=settings.transport()?97:2*std::min(48u,unsigned(std::ceil(p.w*maxScale*0.5f)))+1;
    const unsigned outputWidth=p.graphPacking?p.w:p.w*2;
    dispatch(list,p.resolve,3,{p.w,p.h,radius,p.graphPacking},(outputWidth+7)/8,gy,descriptorBase);
    if (!p.graphPacking) p.drawPair(list,states,target,rtv);
    for (auto* resource : {target,p.depth.Get(),p.cut.Get(),p.bounds.Get(),p.input.Get(),previous,current,p.envelope.Get(),
                           p.lowerTap.Get(),p.upperTap.Get(),p.mono.Get(),resolved})
        states.transition(list,resource,D3D12_RESOURCE_STATE_COMMON);
    p.nextGuide^=1;
    p.historyValid=true;
}
}
