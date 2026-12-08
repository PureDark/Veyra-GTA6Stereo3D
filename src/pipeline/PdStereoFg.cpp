#include "veyra/pipeline/PdStereoFg.h"
#include "veyra/pipeline/FrameBatch.h"
#include <PDFrameGenVR_NGX.h>
#include <filesystem>
#include <DirectXMath.h>
#include <fstream>
#include <regex>
#include "veyra/RuntimePaths.h"
#include <numeric>
#include "veyra/engine/FrameRateWindow.h"
#include "veyra/engine/DeadlineWait.h"
#include <array>
#include <optional>
namespace veyra::pipeline {
namespace {
PdFgView view(ID3D12Resource* r){
    const auto d=r->GetDesc();return {r,unsigned(d.Format),unsigned(d.Width),d.Height,0,0,0,0,unsigned(d.Width),d.Height,0,0};
}
bool cameraCut(const PdFgCamera& a,const PdFgCamera& b){
    float distance=0;
    for(unsigned i=12;i<15;++i){float d=b.inverseView[i]-a.inverseView[i];distance+=d*d;}
    float facing=0;
    for(unsigned i=8;i<11;++i)facing+=a.inverseView[i]*b.inverseView[i];
    if(distance>2500.f||facing<.7071f)return true;
    for(unsigned i:{0u,5u,10u,11u,14u,15u})
        if(std::abs(a.projection[i]-b.projection[i])>.12f*std::max(.01f,std::abs(a.projection[i])))return true;
    return false;
}
}
struct PdStereoFg::Impl {
    struct Slot {ComPtr<ID3D12Resource> resources[2][4],xrResources[2][4],validity;PdFgPair pair{},xrPair{};XrCameraPair monoViews{};uint64_t recorded=0;uint32_t cameraSettings=0;};
    Slot slots[2];int current=-1;bool mono=false,dual=false,continuous=false;
    ComPtr<ID3D12Device> device;ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Resource> outputs[PDFG_MAX_GENERATED][2],packed[PDFG_MAX_GENERATED*2];
    unsigned count=1;int64_t pts[PDFG_MAX_GENERATED]{};
    decltype(&PDFrameGenVR_SubmitBatch) submitBatch{};
    XrCameraPair xrAnchor{},xrDisplayViews{};bool xrActive=false;ComputePass xrPass;
    ComputePass snapshotPass,packPass,xrDisplayPass;
    float xrToReference[2][16]{};
    PdFgApi api{{sizeof(api),PDFG_VERSION}};HMODULE module=nullptr;void* context=nullptr;
    engine::FrameRateWindow basePairs;
    std::optional<std::array<uint64_t,3>> lastCountedPair;
    unsigned width=0,height=0;DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    decltype(&PDFrameGenVR_GetNativeStatus) nativeStatus{};
    std::wstring status=L"等待第二个有效 AFW 帧对";
    ~Impl(){
        // Graph teardown normally drains its direct queue. Cover standalone callers too.
        if(context&&api.Destroy(context)==PD_BUSY){
            ComPtr<ID3D12Fence> done;
            if(SUCCEEDED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&done)))&&SUCCEEDED(queue->Signal(done.Get(),1)))
                done->SetEventOnCompletion(1,nullptr);
            api.Destroy(context);
        }
        if(module)FreeLibrary(module);
    }
};
PdStereoFg::PdStereoFg():p_(std::make_unique<Impl>()){}
PdStereoFg::~PdStereoFg()=default;
const wchar_t* PdStereoFg::status()const{return p_->status.c_str();}
const PdFgPair* PdStereoFg::currentSnapshot()const{return p_->current>=0?&p_->slots[p_->current].pair:nullptr;}
double PdStereoFg::baseRate() const{return p_->basePairs.rate(engine::DeadlineWait::now100ns());}
void PdStereoFg::bypass(const wchar_t* message){
    auto& p=*p_;p.current=-1;p.continuous=false;p.xrAnchor={};p.xrActive=false;if(p.context)p.api.Reset(p.context);p.status=message;
}
bool PdStereoFg::initialize(ID3D12Device* d,ID3D12CommandQueue* q,ID3D12Resource* eye,ID3D12Resource* packed0,ID3D12Resource* packed1,unsigned backend,unsigned multiplier,const ComPtr<ID3D12Resource>* allPacked,bool useHostNgx){
    auto& p=*p_;wchar_t exe[32768];auto n=GetModuleFileNameW(nullptr,exe,32768);if(!n||n>=32768)return false;
    auto path=std::filesystem::path(exe).parent_path()/L"PDFrameGenVR.dll";
    p.module=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if(!p.module){p.status=L"插件缺失或无法加载";return false;}
    auto get=reinterpret_cast<PdFgGetApi>(GetProcAddress(p.module,"PDFrameGenVR_GetApi"));p.status=L"插件 ABI、格式或设备不支持";
    p.device=d;p.queue=q;p.format=eye->GetDesc().Format;p.width=unsigned(eye->GetDesc().Width);p.height=eye->GetDesc().Height;
    PdFgCaps caps{{sizeof(caps),PDFG_VERSION}};
    const unsigned bit=p.format==DXGI_FORMAT_R8G8B8A8_UNORM?1:p.format==DXGI_FORMAT_R10G10B10A2_UNORM?2:p.format==DXGI_FORMAT_R16G16B16A16_FLOAT?4:0;
    if(!get||get(PDFG_VERSION,&p.api)||p.api.QueryCapabilities(d,&caps)||!(caps.colorFormatMask&bit)||!caps.twoX)return false;
    auto createVendor=reinterpret_cast<PdFgCreateVendorFn>(GetProcAddress(p.module,"PDFrameGenVR_CreateVendor"));
    p.nativeStatus=reinterpret_cast<decltype(p.nativeStatus)>(GetProcAddress(p.module,"PDFrameGenVR_GetNativeStatus"));
    if(!createVendor||!p.nativeStatus){p.status=L"插件版本不支持厂商帧生成";return false;}
    const auto data=runtime::localDataDirectory();
    const auto library=backend==PD_DLSS_FG?runtime::localRuntimeDirectory():backend==PD_FSR_FG?data/"amd"/"fidelityfx":data/"intel"/"experimental";
    std::string project;
    if(backend==PD_DLSS_FG&&!useHostNgx){
        std::ifstream config(runtime::applicationRoot()/"runtime"/"config"/"ngx-local.json");
        std::string document{std::istreambuf_iterator<char>(config),{}};std::smatch match;
        if(std::regex_search(document,match,std::regex(R"cfg("ngxProjectId"\s*:\s*"([^"]+)")cfg")))project=match[1].str();
    }
    PdFgVendorDesc spec{{sizeof(spec),PDFG_VERSION},backend,0,library.c_str(),data.c_str(),project.empty()?nullptr:project.c_str()};
    uint32_t detail=0;
    uint32_t result;
    if(backend==PD_DLSS_FG&&useHostNgx){
        auto shared=reinterpret_cast<decltype(&PDFrameGenVR_CreateVendorWithNgx)>(GetProcAddress(p.module,"PDFrameGenVR_CreateVendorWithNgx"));
        if(!shared){p.status=L"请更新独立帧生成插件以共用 NGX";return false;}
        const auto ngx=PdFgLocalNgxFunctions();
        result=shared(d,q,&spec,&ngx,&p.context,&detail);
    }else result=createVendor(d,q,&spec,&p.context,&detail);
    if(result!=PD_OK){
        p.status=std::format(L"厂商后端无法初始化 (0x{:08X})",detail);return false;
    }
    p.submitBatch=reinterpret_cast<decltype(p.submitBatch)>(GetProcAddress(p.module,"PDFrameGenVR_SubmitBatch"));
    auto maxGenerated=reinterpret_cast<decltype(&PDFrameGenVR_MaxGenerated)>(GetProcAddress(p.module,"PDFrameGenVR_MaxGenerated"));
    const unsigned maximum=(p.submitBatch&&maxGenerated)?maxGenerated(p.context):1;
    if(multiplier<2||multiplier>PDFG_MAX_GENERATED+1||multiplier-1>maximum){
        p.status=std::format(L"当前后端最高支持 {}×",maximum+1);return false;
    }
    p.count=multiplier-1;
    if(p.count>1&&!allPacked)return false;
    std::vector<uint8_t> bytes;
    if(!p.snapshotPass.loadShader("G6AfwSnapshot.dxil",bytes)||!p.snapshotPass.create(d,bytes,52,9,4,48,0,true) ||
       !p.packPass.loadShader("G6AfwPack.dxil",bytes)||!p.packPass.create(d,bytes,6*p.count,4,1,8,0,true))return false;
    p.status=L"帧生成纹理或描述符分配失败";
    const DXGI_FORMAT formats[]={p.format,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R16G16_FLOAT,DXGI_FORMAT_R8_UINT};
    for(auto& slot:p.slots){
        slot.validity=makeTexture(d,1,1,DXGI_FORMAT_R32G32_UINT,false);
        if(!slot.validity)return false;
    }
    for(unsigned slot=0;slot<2;++slot)for(unsigned e=0;e<2;++e)for(unsigned j=0;j<4;++j){
        auto& r=p.slots[slot].resources[e][j];r=makeTexture(d,p.width,p.height,formats[j],true);if(!r)return false;
        makeUav(d,r.Get(),formats[j],cpuHandleOf(p.snapshotPass,(slot*2+e)*13+9+j));
    }
    for(unsigned phase=0;phase<p.count;++phase){
        const unsigned base=6*phase;
        makeSrv(d,nullptr,p.format,cpuHandleOf(p.packPass,base));
        makeSrv(d,nullptr,DXGI_FORMAT_R8G8B8A8_UNORM,cpuHandleOf(p.packPass,base+3));
        for(unsigned e=0;e<2;++e){
            auto& out=p.outputs[phase][e];out=makeTexture(d,p.width,p.height,p.format,true);if(!out)return false;
            makeSrv(d,out.Get(),p.format,cpuHandleOf(p.packPass,base+1+e));
            auto& packed=p.packed[2*phase+e];packed=allPacked?allPacked[2*phase+e].Get():(e?packed1:packed0);
            if(!packed)return false;
            makeUav(d,packed.Get(),p.format,cpuHandleOf(p.packPass,base+4+e));
        }
    }
    p.status=L"等待第二个有效 AFW 帧对";return true;
}
bool PdStereoFg::snapshot(ID3D12GraphicsCommandList* l,StateTracker& states,ID3D12Fence* fence,uint64_t completion,const PdAfwObservation& obs,const g6a_frame& f,uint64_t epoch,uint64_t rev,int64_t pts,unsigned space){
    auto& p=*p_;if(p.mono!=obs.mono||p.dual!=obs.dual){bypass(L"等待连续游戏帧");p.mono=obs.mono;p.dual=obs.dual;}
    if(!obs.mono&&!obs.dual&&(!obs.coverage||!obs.coverageKind)){bypass(L"AFW 辅助数据不可用");return false;}
    const auto* c=f.camera;const auto session=g6a_u64(c+G6A_SESSION),render=g6a_u64(c+G6A_RENDER);
    const std::array<uint64_t,3> identity{epoch,session,render};
    if(p.lastCountedPair!=identity){
        p.basePairs.complete(engine::DeadlineWait::now100ns());
        p.lastCountedPair=identity;
    }
    auto* prev=p.current>=0?&p.slots[p.current]:nullptr;
    if(prev&&prev->pair.session==session&&prev->pair.epoch==epoch&&prev->pair.pairId==render&&prev->pair.settings==rev&&prev->pair.history==c[G6A_HISTORY])return false;
    const unsigned index=p.current==0?1:0;auto& slot=p.slots[index];
    if(slot.recorded&&!fenceComplete(fence,slot.recorded)){p.continuous=false;p.status=L"GPU 槽忙，跳过中间帧";return false;}
    p.xrActive=false;slot.monoViews={};
    const PdFgPair older=slot.pair;
    slot.pair={};auto& pair=slot.pair;pair.header={sizeof(pair),PDFG_VERSION};
    pair.epoch=epoch;pair.session=session;pair.history=c[G6A_HISTORY];pair.settings=rev;pair.pairId=pair.sourceRenderId=render;
    pair.realEye=obs.realEye;pair.pts100ns=pts;slot.cameraSettings=c[G6A_SETTINGS];
    bool continuous=prev&&!obs.cold&&prev->pair.epoch==epoch&&prev->pair.session==session&&prev->pair.settings==rev&&prev->pair.history==pair.history&&
        prev->cameraSettings==slot.cameraSettings&&(obs.mono||obs.dual||prev->pair.realEye!=pair.realEye)&&prev->pair.pairId+1==render&&prev->pair.pts100ns<pts&&uint64_t(pts)-uint64_t(prev->pair.pts100ns)<=10000000;
    for(unsigned e=0;e<(obs.mono?1u:2u);++e){
        auto& eye=pair.eyes[e];eye.eyeId=e;eye.colorSpace=space;eye.source=e==obs.realEye?PD_REAL:PD_RECONSTRUCTED;
        auto& cam=eye.camera;memcpy(cam.view,obs.view[e],64);memcpy(cam.inverseView,obs.inverseView[e],64);
        memcpy(cam.projection,obs.projection[e],64);memcpy(cam.inverseProjection,obs.inverseProjection[e],64);
        cam.reverseZ=1;memcpy(cam.jitterUV,obs.jitter,8);
        continuous=continuous&&!cameraCut(prev->pair.eyes[e].camera,cam);
        auto& res=slot.resources[e];eye.color=view(res[0].Get());eye.depth=view(res[1].Get());eye.motion=view(res[2].Get());eye.flags=view(res[3].Get());
    }
    if(!continuous)p.api.Reset(p.context);
    // Camera packets may carry an explicit previous render. Reject any other interval.
    if(continuous && g6a_u64(c+G6A_PREVIOUS_RENDER) && g6a_u64(c+G6A_PREVIOUS_RENDER)!=prev->pair.sourceRenderId){
        continuous=false;p.api.Reset(p.context);
    }
    pair.motionFromPairId=render;pair.motionToPairId=continuous?prev->pair.pairId:0;
    auto& pass=p.snapshotPass;
    constexpr auto srv=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,uav=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    auto* realDepth=obs.sharedDepth?obs.sharedDepth:obs.realDepth;
    auto* realMotion=obs.sharedMotion?obs.sharedMotion:obs.realMotion;
    for(auto* r:{obs.original,obs.hud,realDepth,realMotion,obs.sharedMask})if(r)states.transition(l,r,srv);
    if(obs.sharedState){
        states.transition(l,obs.sharedState,D3D12_RESOURCE_STATE_COPY_SOURCE);
        states.transition(l,slot.validity.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
        l->CopyResource(slot.validity.Get(),obs.sharedState);
        states.transition(l,obs.sharedState,srv);
        states.transition(l,slot.validity.Get(),D3D12_RESOURCE_STATE_COMMON);
    }
    if(obs.transportMask)states.transition(l,obs.transportMask,srv);
    if(obs.coverage){states.set(obs.coverage,uav);states.transition(l,obs.coverage,srv);}
    for(unsigned e=0;e<(obs.mono?1u:2u);++e){
        bool real=e==obs.realEye;unsigned base=(index*2+e)*13;
        auto set=[&](unsigned i,ID3D12Resource* r,DXGI_FORMAT fmt){makeSrv(p.device.Get(),r,fmt,cpuHandleOf(pass,base+i));};
        set(0,obs.original,p.format);set(1,obs.reconstructed,p.format);set(2,obs.hud,obs.hud->GetDesc().Format);
        auto* depth=obs.dual?obs.eyeDepth[e]:real?realDepth:obs.otherDepth;
        auto* motion=obs.dual?obs.eyeMotion[e]:real?realMotion:obs.otherMotion;
        auto* reject=obs.dual?obs.eyeReject[e]:obs.sharedMask;
        if(obs.dual)for(auto* resource:{depth,motion,reject})if(resource){if(obs.borrowedCombinedRead)states.set(resource,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);states.transition(l,resource,srv);}
        set(3,depth,DXGI_FORMAT_R32_FLOAT);set(4,motion,obs.dual||real?DXGI_FORMAT_R32G32_FLOAT:DXGI_FORMAT_R16G16_FLOAT);
        set(5,obs.coverageKind==2?nullptr:obs.coverage,DXGI_FORMAT_R8_UINT);
        set(6,obs.coverageKind==2?obs.coverage:nullptr,DXGI_FORMAT_R32G32B32A32_FLOAT);
        D3D12_SHADER_RESOURCE_VIEW_DESC semantic{};semantic.Format=DXGI_FORMAT_R32_FLOAT;
        semantic.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;semantic.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
        semantic.Buffer.NumElements=obs.transportMask?unsigned(obs.transportMask->GetDesc().Width/4):1;
        p.device->CreateShaderResourceView(obs.transportMask,&semantic,cpuHandleOf(pass,base+7));
        set(8,reject,DXGI_FORMAT_R8_UNORM);
        uint32_t args[48]={p.width,p.height,uint32_t(real),obs.mono?4u:obs.coverageKind,obs.mode,uint32_t(continuous),unsigned(obs.clear)};
        args[7]=unsigned(c[G6A_MOTION_HISTORY]==G6A_MOTION_ADJACENT);
        args[10]=std::bit_cast<uint32_t>(obs.nativeJitterPixels[0]);args[11]=std::bit_cast<uint32_t>(obs.nativeJitterPixels[1]);
        args[12]=(obs.transportMask?1u:0u)|(obs.sharedDepth?2u:0u);args[13]=c[G6A_CRC];
        if(obs.dual){args[4]=e^unsigned(obs.clear);args[6]=obs.mode==3;args[14]=depth&&motion&&reject;}
        if(continuous)for(unsigned i=0;i<2;++i)args[8+i]=std::bit_cast<uint32_t>(obs.jitter[i]-prev->pair.eyes[e].camera.jitterUV[i]);
        if(real&&!obs.mono&&continuous&&c[G6A_MOTION]!=0){
            const auto& a=prev->pair;const PdFgCamera* nativePrior=nullptr;float fraction=1;
            if(!obs.sharedMotion&&args[7])nativePrior=&a.eyes[a.realEye].camera;
            else if(older.session==session&&older.epoch==epoch&&older.settings==rev&&older.history==pair.history&&
                    a.motionToPairId==older.pairId&&older.sourceRenderId+2==render&&older.realEye==e&&older.pts100ns<a.pts100ns&&
                    !cameraCut(older.eyes[e].camera,a.eyes[e].camera)){
                nativePrior=&older.eyes[e].camera;
                fraction=float(double(pts-a.pts100ns)/double(pts-older.pts100ns));
            }
            if(nativePrior){
                using namespace DirectX;
                auto matrix=[](const float* raw){XMFLOAT4X4 v;memcpy(&v,raw,64);return XMLoadFloat4x4(&v);};
                auto map=[&](uint32_t* dest,const PdFgCamera& from,const PdFgCamera& to){
                    XMFLOAT4X4 m;XMStoreFloat4x4(&m,matrix(from.inverseProjection)*matrix(from.inverseView)*matrix(to.view)*matrix(to.projection));memcpy(dest,&m,64);
                };
                args[14]=1;args[15]=std::bit_cast<uint32_t>(fraction);
                map(args+16,pair.eyes[e].camera,*nativePrior);map(args+32,*nativePrior,a.eyes[e].camera);
            }
        }
        for(auto& r:slot.resources[e])states.transition(l,r.Get(),uav);
        pass.bind(l,reinterpret_cast<float*>(args),gpuHandleOf(pass,base).ptr,gpuHandleOf(pass,base+9).ptr);l->Dispatch((p.width+7)/8,(p.height+7)/8,1);
        for(auto& r:slot.resources[e])states.transition(l,r.Get(),D3D12_RESOURCE_STATE_COMMON);
        if(obs.dual)for(auto* resource:{depth,motion,reject})if(resource)states.transition(l,resource,obs.borrowedCombinedRead?D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE:D3D12_RESOURCE_STATE_COMMON);
    }
    if(obs.coverage)states.transition(l,obs.coverage,uav);
    if(obs.transportMask)states.transition(l,obs.transportMask,D3D12_RESOURCE_STATE_COMMON);
    for(auto* r:{obs.original,obs.hud,realDepth,realMotion,obs.sharedMask})if(r)states.transition(l,r,D3D12_RESOURCE_STATE_COMMON);
    p.current=index;p.continuous=continuous;slot.recorded=completion;
    if(!continuous)p.status=L"已取得深度和运动矢量，等待连续游戏帧";
    return continuous;
}
bool PdStereoFg::snapshotNative(ID3D12GraphicsCommandList* l,StateTracker& states,ID3D12Fence* fence,uint64_t completion,
                              PdAfwObservation& obs,const std::array<uint32_t,16>& identity,const std::array<uint32_t,12>& info,
                              const g6a_frame* facts,bool reconstructed,bool reset,uint64_t epoch,uint64_t rev,int64_t pts,unsigned space){
    using namespace DirectX;
    obs.mono=true;obs.realEye=0;obs.cold=reset;obs.coverageKind=4;
    const float jx=std::bit_cast<float>(info[6]),jy=std::bit_cast<float>(info[7]);
    if(reconstructed){obs.nativeJitterPixels[0]=-jx*960;obs.nativeJitterPixels[1]=jy*540;}
    else {obs.jitter[0]=-jx*.5f;obs.jitter[1]=jy*.5f;}
    // The mono screen-space path gets camera-inclusive engine vectors from HDMI.
    // If the optional camera channel is absent, keep the SDK reference view fixed.
    XMMATRIX viewMatrix=XMMatrixIdentity(),projection=XMMatrixPerspectiveFovRH(XM_PIDIV2,16.f/9,1000.f,.1f);
    if(facts){
        XMFLOAT4X4 v,proj;
        memcpy(&v,facts->camera+16,64);memcpy(&proj,facts->camera+32,64);
        if(reconstructed){proj._31-=jx;proj._32-=jy;}
        viewMatrix=XMLoadFloat4x4(&v);projection=XMLoadFloat4x4(&proj);
    }
    auto store=[](float* out,FXMMATRIX m){XMFLOAT4X4 v;XMStoreFloat4x4(&v,m);memcpy(out,&v,64);};
    store(obs.view[0],viewMatrix);store(obs.inverseView[0],XMMatrixInverse(nullptr,viewMatrix));
    store(obs.projection[0],projection);store(obs.inverseProjection[0],XMMatrixInverse(nullptr,projection));
    if(facts)return snapshot(l,states,fence,completion,obs,*facts,epoch,rev,pts,space);
    g6a_frame metadata{};
    g6a_put64(metadata.camera+G6A_SESSION,g6a_u64(identity.data()+1));
    g6a_put64(metadata.camera+G6A_RENDER,g6a_u64(identity.data()+3));
    metadata.camera[G6A_HISTORY]=identity[7];metadata.camera[G6A_SETTINGS]=identity[12];
    return snapshot(l,states,fence,completion,obs,metadata,epoch,rev,pts,space);
}
bool PdStereoFg::recorded(int64_t pts,uint64_t fence)const{
    return p_->current>=0&&p_->slots[p_->current].pair.pts100ns==pts&&p_->slots[p_->current].recorded==fence;
}
bool PdStereoFg::xrReference(ID3D12GraphicsCommandList* list,StateTracker& states,const XrCameraPair& observed){
    using namespace DirectX;
    auto& p=*p_;
    auto fail=[&]{p.continuous=false;p.xrActive=false;p.xrAnchor={};p.api.Reset(p.context);return false;};
    if(p.current<0||!observed.space)return fail();
    auto& slot=p.slots[p.current];auto& prior=p.slots[1-p.current];
    if(p.mono){
        slot.monoViews=observed;
        if(prior.monoViews.space!=observed.space){p.continuous=false;p.api.Reset(p.context);}
        // Native screen-space FG already contains camera motion. No depth warp.
        return p.continuous;
    }
    bool replace=!p.continuous||observed.space!=p.xrAnchor.space;
    for(unsigned e=0;e<2&&!replace;++e){
        const auto& a=p.xrAnchor.eye[e];const auto& b=observed.eye[e];float dot=0,dist=0;
        for(unsigned i=0;i<4;++i)dot+=a.orientation[i]*b.orientation[i];
        for(unsigned i=0;i<3;++i){float d=a.position[i]-b.position[i];dist+=d*d;}
        replace=std::abs(dot)<.99452f||dist>.0064f; // 12 degrees or 8 cm from the reference.
    }
    if(replace){p.xrAnchor=observed;p.continuous=false;p.api.Reset(p.context);}
    if(!p.xrPass.pso){
        std::vector<uint8_t> bytes;
        if(!p.xrPass.loadShader("G6XrReference.dxil",bytes)||!p.xrPass.create(p.device.Get(),bytes,40,6,4,56,0,true))return fail();
    }
    if(!p.xrDisplayPass.pso){
        std::vector<uint8_t> bytes;
        if(!p.xrDisplayPass.loadShader("G6XrDisplay.dxil",bytes)||
           !p.xrDisplayPass.create(p.device.Get(),bytes,PDFG_MAX_GENERATED*2*5,4,1,20,0,true))return fail();
    }
    auto matrix=[](const float* ptr){XMFLOAT4X4 value;memcpy(&value,ptr,64);return XMLoadFloat4x4(&value);};
    auto store=[](float* ptr,FXMMATRIX value){XMFLOAT4X4 v;XMStoreFloat4x4(&v,value);memcpy(ptr,&v,64);};
    auto pose=[](const XrEyeCamera& c){
        const auto& q=c.orientation;const auto& t=c.position;
        return XMMatrixRotationQuaternion(XMVectorSet(q[0],q[1],q[2],q[3]))*XMMatrixTranslation(t[0],t[1],t[2]);
    };
    auto map=[&](const PdFgCamera& from,const PdFgCamera& to){
        return matrix(from.inverseProjection)*matrix(from.inverseView)*matrix(to.view)*matrix(to.projection);
    };
    slot.xrPair=slot.pair;p.xrDisplayViews=observed;
    for(unsigned e=0;e<2;++e)p.xrDisplayViews.eye[e].position=p.xrAnchor.eye[e].position;
    for(unsigned e=0;e<2;++e){
        auto& eye=slot.xrPair.eyes[e];const auto& raw=slot.pair.eyes[e].camera;auto& ref=eye.camera;
        const auto world=pose(p.xrAnchor.eye[e])*XMMatrixInverse(nullptr,pose(observed.eye[e]))*matrix(raw.inverseView);
        store(ref.inverseView,world);store(ref.view,XMMatrixInverse(nullptr,world));
        const auto& t=p.xrAnchor.eye[e].tangent;
        ref.projection[0]=2/(t[1]-t[0]);ref.projection[5]=2/(t[3]-t[2]);
        ref.projection[8]=(t[1]+t[0])/(t[1]-t[0]);ref.projection[9]=(t[3]+t[2])/(t[3]-t[2]);
        store(ref.inverseProjection,XMMatrixInverse(nullptr,matrix(ref.projection)));
        ref.jitterUV[0]=ref.jitterUV[1]=0;
        struct Params { float to[16],back[16],previous[16];uint32_t w,h,continuous,pad;float jitter[2],unused[2]; } args{};
        const auto transform=map(raw,ref);store(args.to,transform);store(args.back,XMMatrixInverse(nullptr,transform));
        // Generated color has no generated depth. Rotate its reference view
        // to B without borrowing B geometry or claiming B's translated origin.
        auto display=raw;
        auto displayWorld=matrix(raw.inverseView);displayWorld.r[3]=world.r[3];
        store(display.inverseView,displayWorld);store(display.view,XMMatrixInverse(nullptr,displayWorld));
        store(p.xrToReference[e],map(display,ref));
        args.w=p.width;args.h=p.height;args.continuous=p.continuous;
        if(p.continuous){const auto& prev=prior.pair.eyes[e].camera;store(args.previous,map(prev,prior.xrPair.eyes[e].camera));
            for(unsigned k=0;k<2;++k)args.jitter[k]=raw.jitterUV[k]-prev.jitterUV[k];}
        unsigned base=(p.current*2+e)*10;
        const unsigned priorIndex=p.continuous?1-p.current:p.current;
        ID3D12Resource* src[]={slot.resources[e][0].Get(),slot.resources[e][1].Get(),slot.resources[e][2].Get(),slot.resources[e][3].Get(),
            p.slots[priorIndex].resources[e][1].Get(),p.slots[priorIndex].resources[e][3].Get()};
        for(unsigned i=0;i<6;++i){
            makeSrv(p.device.Get(),src[i],src[i]->GetDesc().Format,cpuHandleOf(p.xrPass,base+i));
            states.transition(list,src[i],D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        PdFgView* output[]={&eye.color,&eye.depth,&eye.motion,&eye.flags};
        for(unsigned j=0;j<4;++j){
            auto& target=slot.xrResources[e][j];auto fmt=src[j]->GetDesc().Format;
            if(!target)target=makeTexture(p.device.Get(),p.width,p.height,fmt,true);
            if(!target)return fail();
            makeUav(p.device.Get(),target.Get(),fmt,cpuHandleOf(p.xrPass,base+6+j));*output[j]=view(target.Get());
            states.transition(list,target.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        }
        p.xrPass.bind(list,reinterpret_cast<const float*>(&args),gpuHandleOf(p.xrPass,base).ptr,gpuHandleOf(p.xrPass,base+6).ptr);
        list->Dispatch((p.width+7)/8,(p.height+7)/8,1);
        for(auto* r:src)states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);
        for(auto& r:slot.xrResources[e])states.transition(list,r.Get(),D3D12_RESOURCE_STATE_COMMON);
    }
    p.xrActive=true;return p.continuous;
}
// FG keeps a stable computational reference. Generated phases use B's
// orientation/FOV at the reference origin; no B depth or B fallback color.
// The submitted pose describes exactly this rotation-only mapping.
bool PdStereoFg::displayXrGenerated(ID3D12GraphicsCommandList* list,StateTracker& states,ID3D12Resource* target,unsigned phase){
    auto& p=*p_;if(!p.xrActive||p.current<0||!target||phase>=p.count||!p.xrDisplayPass.pso)return false;
    const auto desc=target->GetDesc();
    if(desc.Width!=2ull*p.width||desc.Height!=p.height||desc.Format!=p.format)return false;
    auto& slot=p.slots[p.current];auto& pass=p.xrDisplayPass;
    states.transition(list,target,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    for(unsigned e=0;e<2;++e){
        const unsigned base=(phase*2+e)*5;
        ID3D12Resource* input[]={p.outputs[phase][e].Get(),slot.resources[e][1].Get(),
            slot.resources[e][0].Get(),slot.xrResources[e][3].Get()};
        for(unsigned i=0;i<4;++i){
            makeSrv(p.device.Get(),input[i],input[i]->GetDesc().Format,cpuHandleOf(pass,base+i));
            states.transition(list,input[i],D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        makeUav(p.device.Get(),target,desc.Format,cpuHandleOf(pass,base+4));
        struct Params {float to[16];uint32_t width,height,left,pad;} args{};
        memcpy(args.to,p.xrToReference[e],64);args.width=p.width;args.height=p.height;args.left=e*p.width;
        pass.bind(list,reinterpret_cast<const float*>(&args),gpuHandleOf(pass,base).ptr,gpuHandleOf(pass,base+4).ptr);
        list->Dispatch((p.width+7)/8,(p.height+7)/8,1);
        for(auto* resource:input)states.transition(list,resource,D3D12_RESOURCE_STATE_COMMON);
    }
    states.uavBarrier(list,target);states.transition(list,target,D3D12_RESOURCE_STATE_COMMON);return true;
}
bool PdStereoFg::packXrReference(ID3D12GraphicsCommandList* list,StateTracker& states,ID3D12Resource* target){
    auto& p=*p_;if(!p.xrActive||p.current<0||!target)return false;
    const auto desc=target->GetDesc();
    if(desc.Width!=2ull*p.width||desc.Height!=p.height||desc.Format!=p.format||desc.DepthOrArraySize!=1)return false;
    auto& slot=p.slots[p.current];
    for(unsigned eye=0;eye<2;++eye)if(!slot.xrResources[eye][0])return false;
    states.transition(list,target,D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION dst{target,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    for(unsigned eye=0;eye<2;++eye){
        auto* color=slot.xrResources[eye][0].Get();
        states.transition(list,color,D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION src{color,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        list->CopyTextureRegion(&dst,eye*p.width,0,0,&src,nullptr);
        states.transition(list,color,D3D12_RESOURCE_STATE_COMMON);
    }
    states.transition(list,target,D3D12_RESOURCE_STATE_COMMON);return true;
}
XrCameraPair PdStereoFg::xrGeneratedViews(unsigned phase)const{
    const auto& p=*p_;if(!p.mono||p.current<0)return p.xrDisplayViews;
    const auto& a=p.slots[1-p.current];const auto& b=p.slots[p.current];
    const float t=float(double(p.pts[std::min(phase,p.count-1)]-a.pair.pts100ns)/double(b.pair.pts100ns-a.pair.pts100ns));
    return xrInterpolateViews(a.monoViews,b.monoViews,t);
}


bool PdStereoFg::generate(ID3D12Fence* producer,uint64_t signal,int64_t lastPublished,int64_t& midpoint){
    auto& p=*p_;if(!p.continuous)return false;p.continuous=false;
    const auto& a=p.xrActive?p.slots[1-p.current].xrPair:p.slots[1-p.current].pair;
    const auto& b=p.xrActive?p.slots[p.current].xrPair:p.slots[p.current].pair;
    if(a.pts100ns+(b.pts100ns-a.pts100ns)/(p.count+1)<=lastPublished)return false;
    PdFgRequest requests[PDFG_MAX_GENERATED]{};
    PdFgTicket tickets[PDFG_MAX_GENERATED]{};
    for(unsigned phase=0;phase<p.count;++phase){
        auto& r=requests[phase];r.header={sizeof(r),PDFG_VERSION};r.a=&a;r.b=&b;
        r.viewMode=p.mono?PD_VIEW_MONO:p.dual?PD_VIEW_RECONSTRUCTED_STEREO:PD_VIEW_STEREO;
        for(unsigned eye=0;eye<(p.mono?1u:2u);++eye)r.output[eye]=view(p.outputs[phase][eye].Get());
        r.producerFence=producer;r.producerValue=signal;r.alpha=float(phase+1)/(p.count+1);
        tickets[phase].header={sizeof(PdFgTicket),PDFG_VERSION};
    }
    auto code=p.submitBatch?p.submitBatch(p.context,requests,p.count,tickets):p.api.SubmitInterpolation(p.context,requests,tickets);
    const auto& t=tickets[0];
    if(code!=PD_OK){p.status=code==PD_BUSY?L"GPU 槽忙，跳过中间帧":std::format(L"后端未生成帧 (0x{:08X})",p.nativeStatus(p.context));return false;}
    if(FAILED(p.queue->Wait(static_cast<ID3D12Fence*>(t.readyFence),t.readyValue))){p.status=L"GPU 完成栅栏失败";return false;}
    for(unsigned phase=0;phase<p.count;++phase)p.pts[phase]=tickets[phase].pts100ns;
    midpoint=t.pts100ns;return true;
}
int64_t PdStereoFg::phasePts(unsigned phase)const{return p_->pts[phase];}
void PdStereoFg::resolved(bool valid){
    p_->status=valid?(p_->mono?L"工作中 · 单视图":p_->dual?L"工作中 · 双眼重建":L"工作中 · AFW 双眼"):L"深度或运动矢量校验未通过";
    if(!valid&&p_->context)p_->api.Reset(p_->context);
}
void PdStereoFg::pack(ID3D12GraphicsCommandList* l,StateTracker& tracker,unsigned slot,unsigned layout,bool swap,ID3D12Resource* validityReadback){
    auto& p=*p_;auto& pass=p.packPass;auto* target=p.packed[slot].Get();auto desc=target->GetDesc();
    auto& outputs=p.outputs[slot/2];const unsigned base=6*(slot/2);
    if(validityReadback){
        for(unsigned n=0;n<2;++n){
            auto* state=p.slots[n?p.current:1-p.current].validity.Get();
            tracker.transition(l,state,D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION src{state,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            D3D12_TEXTURE_COPY_LOCATION dst{validityReadback,D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            dst.PlacedFootprint={n*512ull,{DXGI_FORMAT_R32G32_UINT,1,1,1,256}};
            l->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            tracker.transition(l,state,D3D12_RESOURCE_STATE_COMMON);
        }
    }
    if(p.mono){
        auto* output=outputs[0].Get();
        tracker.transition(l,output,D3D12_RESOURCE_STATE_COPY_SOURCE);
        tracker.transition(l,target,D3D12_RESOURCE_STATE_COPY_DEST);
        if(desc.Width==2ull*p.width){
            D3D12_TEXTURE_COPY_LOCATION src{output,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},dst{target,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            l->CopyTextureRegion(&dst,0,0,0,&src,nullptr);l->CopyTextureRegion(&dst,p.width,0,0,&src,nullptr);
        }else l->CopyResource(target,output);
        tracker.transition(l,output,D3D12_RESOURCE_STATE_COMMON);
        tracker.transition(l,target,D3D12_RESOURCE_STATE_COMMON);
        return;
    }
    for(auto& eye:outputs)tracker.transition(l,eye.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker.transition(l,target,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    unsigned args[]={p.width,p.height,3,layout,unsigned(swap),3,0,0};
    pass.bind(l,reinterpret_cast<float*>(args),gpuHandleOf(pass,base).ptr,gpuHandleOf(pass,base+4+slot%2).ptr);
    l->Dispatch((unsigned(desc.Width)+7)/8,(desc.Height+7)/8,1);
    tracker.transition(l,target,D3D12_RESOURCE_STATE_COMMON);
    for(auto& eye:outputs)tracker.transition(l,eye.Get(),D3D12_RESOURCE_STATE_COMMON);
}
} // namespace veyra::pipeline
