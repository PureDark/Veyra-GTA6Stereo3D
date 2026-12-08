#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/gfx/CommandSlotRing.h"
#include <d3d12sdklayers.h>
#include <winrt/base.h>
#include <bit>
#include <iostream>
#include <cmath>
using namespace veyra;using namespace veyra::pipeline;
static void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
int main()try{
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    ComPtr<ID3D12Debug> debug;winrt::check_hresult(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));debug->EnableDebugLayer();
    ComPtr<ID3D12Device> device;winrt::check_hresult(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device)));
    ComPtr<ID3D12CommandQueue> queue;D3D12_COMMAND_QUEUE_DESC q{};winrt::check_hresult(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12Fence> fence;winrt::check_hresult(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    winrt::handle event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};gfx::CommandSlotRing ring;Status status{};
    check(ring.initialize(device.Get(),queue.Get(),fence.Get(),event.get(),3,status),"ring");
    auto buffer=[&](unsigned count,D3D12_HEAP_TYPE type){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=uint64_t(count)*4;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES h{};h.Type=type;ComPtr<ID3D12Resource> r;winrt::check_hresult(device->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,type==D3D12_HEAP_TYPE_READBACK?D3D12_RESOURCE_STATE_COPY_DEST:D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&r)));return r;};
    constexpr unsigned W=1920,H=1080;
    auto depth=buffer(W*H,D3D12_HEAP_TYPE_UPLOAD),motion=buffer(W*H*2,D3D12_HEAP_TYPE_UPLOAD),table=buffer(4896,D3D12_HEAP_TYPE_UPLOAD),old=buffer(W*H*2,D3D12_HEAP_TYPE_UPLOAD),ui=buffer(W*H,D3D12_HEAP_TYPE_UPLOAD);
    float* f;depth->Map(0,nullptr,reinterpret_cast<void**>(&f));std::fill_n(f,W*H,.1f);depth->Unmap(0,nullptr);
    ui->Map(0,nullptr,reinterpret_cast<void**>(&f));std::fill_n(f,W*H,0.f);ui->Unmap(0,nullptr);
    table->Map(0,nullptr,reinterpret_cast<void**>(&f));std::fill_n(f,4896,0.f);f[512]=f[522]=f[523]=1;f[513]=std::bit_cast<float>(42u);f[18]=std::bit_cast<float>(37u);table->Unmap(0,nullptr);
    old->Map(0,nullptr,reinterpret_cast<void**>(&f));for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x){f[(y*W+x)*2]=float(x)*.01f;f[(y*W+x)*2+1]=4;}old->Unmap(0,nullptr);
    auto color=makeTexture(device.Get(),3840,2160,DXGI_FORMAT_R16G16B16A16_FLOAT,true),previous=makeTexture(device.Get(),W,H,DXGI_FORMAT_R32G32_FLOAT,true);
    auto oldDepth=buffer(W*H,D3D12_HEAP_TYPE_UPLOAD),previousDepth=makeTexture(device.Get(),W,H,DXGI_FORMAT_R32_FLOAT,false);
    auto outColor=makeTexture(device.Get(),W,H,DXGI_FORMAT_R16G16B16A16_FLOAT,true),outDepth=makeTexture(device.Get(),W,H,DXGI_FORMAT_R32_FLOAT,true),outMotion=makeTexture(device.Get(),W,H,DXGI_FORMAT_R32G32_FLOAT,true);
    auto blocks=makeTexture(device.Get(),240,135,DXGI_FORMAT_R32_UINT,true),raw=makeTexture(device.Get(),W,H,DXGI_FORMAT_R32G32_FLOAT,true),mask=makeTexture(device.Get(),W,H,DXGI_FORMAT_R32_FLOAT,true);
    auto outUi=makeTexture(device.Get(),W,H,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    ComputePass pass;std::vector<uint8_t> shader;check(pass.loadShader("NativeDlssPrepare.dxil",shader)&&pass.create(device.Get(),shader,14,7,7,48,0,true),"prepare shader");
    auto handle=[&](unsigned i){auto h=pass.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(i)*pass.increment;return h;};
    auto srv=[&](unsigned i,ID3D12Resource* r,DXGI_FORMAT fmt,unsigned count=0){D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=fmt;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;d.ViewDimension=count?D3D12_SRV_DIMENSION_BUFFER:D3D12_SRV_DIMENSION_TEXTURE2D;if(count)d.Buffer.NumElements=count;else d.Texture2D.MipLevels=1;device->CreateShaderResourceView(r,&d,handle(i));};
    srv(0,color.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT);srv(1,depth.Get(),DXGI_FORMAT_R32_FLOAT,W*H);srv(2,motion.Get(),DXGI_FORMAT_R32_FLOAT,W*H*2);srv(3,table.Get(),DXGI_FORMAT_R32_FLOAT,4896);srv(4,previous.Get(),DXGI_FORMAT_R32G32_FLOAT);
    srv(5,ui.Get(),DXGI_FORMAT_R32_FLOAT,W*H);
    srv(6,previousDepth.Get(),DXGI_FORMAT_R32_FLOAT);
    std::array<ID3D12Resource*,7> outputs{outColor.Get(),outDepth.Get(),outMotion.Get(),blocks.Get(),raw.Get(),mask.Get(),outUi.Get()};for(unsigned i=0;i<7;++i)makeUav(device.Get(),outputs[i],outputs[i]->GetDesc().Format,handle(7+i));
    unsigned slot;auto* list=ring.acquireNext(slot,status);StateTracker tracker;
    tracker.transition(list,previous.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION dst{previous.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{old.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};src.PlacedFootprint={0,{DXGI_FORMAT_R32G32_FLOAT,W,H,1,W*8}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    tracker.transition(list,previous.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);tracker.transition(list,color.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    check(ring.submitAndSignal(slot)&&ring.drainQueue(),"upload");
    auto read=[&](ID3D12Resource* r){D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 size;auto d=r->GetDesc();device->GetCopyableFootprints(&d,0,1,0,&fp,nullptr,nullptr,&size);auto b=buffer(unsigned((size+3)/4),D3D12_HEAP_TYPE_READBACK);
        list=ring.acquireNext(slot,status);tracker.transition(list,r,D3D12_RESOURCE_STATE_COPY_SOURCE);D3D12_TEXTURE_COPY_LOCATION to{b.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},from{r,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};to.PlacedFootprint=fp;list->CopyTextureRegion(&to,0,0,0,&from,nullptr);check(ring.submitAndSignal(slot)&&ring.drainQueue(),"read");
        void* p;b->Map(0,nullptr,&p);const unsigned row=unsigned(d.Width)*4*(d.Format==DXGI_FORMAT_R32G32_FLOAT?2:1);std::vector<float> result(size_t(row/4)*d.Height);for(unsigned y=0;y<d.Height;++y)std::memcpy(result.data()+y*row/4,static_cast<char*>(p)+y*fp.Footprint.RowPitch,row);b->Unmap(0,nullptr);return result;};
    for(unsigned caseIndex=0;caseIndex<17;++caseIndex){
        const unsigned scenario=caseIndex>=15?5:caseIndex>=12?caseIndex-3:caseIndex;
        table->Map(0,nullptr,reinterpret_cast<void**>(&f));f[128]=scenario==4||scenario==5?-.5f/960:0;f[130]=scenario==4||scenario==5?.5f/960:0;
        f[18]=std::bit_cast<float>(scenario==5||scenario>=9?39u:37u);f[56]=scenario==5||scenario>=9?.15f+f[128]:0;f[104]=scenario==5||scenario>=9?-.15f+f[130]:0;table->Unmap(0,nullptr);
        motion->Map(0,nullptr,reinterpret_cast<void**>(&f));for(unsigned i=0;i<W*H;++i){f[i*2]=scenario==1||scenario==11?2.f/W:scenario==7?2.25f:2.f;f[i*2+1]=0;}if(scenario==3)f[0]=NAN;motion->Unmap(0,nullptr);
        oldDepth->Map(0,nullptr,reinterpret_cast<void**>(&f));std::fill_n(f,W*H,scenario==6||scenario==8?.01f:.1f);if(scenario==7)f[400*W+903]=.01f;oldDepth->Unmap(0,nullptr);
        old->Map(0,nullptr,reinterpret_cast<void**>(&f));for(unsigned y=0;y<H;++y)for(unsigned x=0;x<W;++x){f[(y*W+x)*2]=float(x)*.01f;f[(y*W+x)*2+1]=4;}if(scenario==7)f[(400*W+903)*2]=400;old->Unmap(0,nullptr);
        list=ring.acquireNext(slot,status);for(auto* r:outputs)tracker.transition(list,r,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        tracker.transition(list,previous.Get(),D3D12_RESOURCE_STATE_COPY_DEST);list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);tracker.transition(list,previous.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tracker.transition(list,previousDepth.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dd{previousDepth.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},ds{oldDepth.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};ds.PlacedFootprint={0,{DXGI_FORMAT_R32_FLOAT,W,H,1,W*4}};list->CopyTextureRegion(&dd,0,0,0,&ds,nullptr);
        tracker.transition(list,previousDepth.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        uint32_t args[48]={scenario==10?1u:0u,1,42,0,scenario==1||scenario==11?2u:1u,1,scenario==2||scenario>=9?0u:1u,caseIndex==16?0u:1u};
        args[43]=caseIndex>=15;
        args[42]=caseIndex>=15?0u:caseIndex>=12?2u:scenario>=9?1u:0u;
        for(unsigned j=0;j<4;++j)args[8+5*j]=args[24+5*j]=std::bit_cast<uint32_t>(1.f);
        if(scenario==8)args[24+12]=std::bit_cast<uint32_t>(6.f/W);
        pass.bind(list,reinterpret_cast<float*>(args),gpuHandleOf(pass,0).ptr,gpuHandleOf(pass,7).ptr);list->Dispatch(240,135,1);
        for(auto* r:outputs)tracker.uavBarrier(list,r);check(ring.submitAndSignal(slot)&&ring.drainQueue(),"dispatch");
        const auto mv=read(outMotion.Get()),history=read(mask.Get()),bad=read(blocks.Get());
        const unsigned at=400*W+900;
        const float expected=caseIndex==16?0.f:caseIndex==15?12.02f:scenario>=9?2.f:scenario==2||scenario==6?0.f:scenario==8?3.f:scenario==7?11.27f:scenario==5?301.89f:scenario==4?11.01f:11.02f;
        const bool rejected=caseIndex==16||scenario==2||scenario==6||scenario==8||scenario==10;
        check(std::abs(mv[at*2]-expected)<.0002f&&std::abs(mv[at*2+1]-(rejected||scenario>=9?0.f:4.f))<.0001f,"motion composition / surface-weighted sampling / camera-only local fallback");
        check(history[at]==(rejected?1.f:0.f)&&history[400*W+1919]==(scenario>=9&&!rejected?0.f:1.f),"local history rejection");
        unsigned corrupted=0;for(float x:bad)corrupted|=std::bit_cast<unsigned>(x);check(corrupted==unsigned(scenario==3),"disocclusion must not reject the entire frame");
    }
    // AFW consumes output pixels, unlike the UV-valued internal reprojection.
    ComputePass afw;check(afw.loadShader("G6AfwPrepare.dxil",shader)&&afw.create(device.Get(),shader,7,4,3,12),"AFW prepare");
    auto ad=makeTexture(device.Get(),960,540,DXGI_FORMAT_R32_FLOAT,true),am=makeTexture(device.Get(),960,540,DXGI_FORMAT_R32G32_FLOAT,true),au=makeTexture(device.Get(),960,540,DXGI_FORMAT_R8G8B8A8_UNORM,true);
    auto ah=[&](unsigned i){auto h=afw.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(i)*afw.increment;return h;};
    ID3D12Resource* ins[]{depth.Get(),motion.Get(),ui.Get()};ID3D12Resource* outs[]{ad.Get(),am.Get(),au.Get()};
    for(unsigned i=0;i<3;++i){D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=DXGI_FORMAT_R32_FLOAT;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;d.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;d.Buffer.NumElements=W*H*(i==1?2:1);device->CreateShaderResourceView(ins[i],&d,ah(i));makeUav(device.Get(),outs[i],outs[i]->GetDesc().Format,ah(4+i));}
    D3D12_SHADER_RESOURCE_VIEW_DESC colorView{};colorView.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;colorView.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;colorView.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;colorView.Texture2D.MipLevels=1;device->CreateShaderResourceView(color.Get(),&colorView,ah(3));
    for(unsigned convention=1;convention<=2;++convention){
        motion->Map(0,nullptr,reinterpret_cast<void**>(&f));for(unsigned i=0;i<W*H;++i){f[i*2]=convention==1?2.f:2.f/W;f[i*2+1]=convention==1?-4.f:-4.f/H;}motion->Unmap(0,nullptr);
        list=ring.acquireNext(slot,status);for(auto* r:outs)tracker.transition(list,r,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        uint32_t args[12]={960,540,convention,1,0,0,0,0,std::bit_cast<uint32_t>(12.f),std::bit_cast<uint32_t>(-24.f),0,0};afw.bind(list,reinterpret_cast<float*>(args),gpuHandleOf(afw,0).ptr,gpuHandleOf(afw,4).ptr);list->Dispatch(120,68,1);
        for(auto* r:outs)tracker.uavBarrier(list,r);check(ring.submitAndSignal(slot)&&ring.drainQueue(),"AFW guide submit");
        const auto mv=read(am.Get());check(std::abs(mv[(200*960+400)*2]-7.f)<.00001f&&std::abs(mv[(200*960+400)*2+1]+14.f)<.00001f,"AFW native-pixel/UV motion plus lens offset must become output pixels exactly once");
    }
    ComputePass hq;
    check(hq.loadShader("G6AfwPrepareHQ.dxil",shader)&&hq.create(device.Get(),shader,7,4,3,12),"HQ AFW prepare");
    auto hh=[&](unsigned i){auto h=hq.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(i)*hq.increment;return h;};
    for(unsigned i=0;i<3;++i){
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=DXGI_FORMAT_R32_FLOAT;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;d.Buffer.NumElements=W*H*(i==1?2:1);
        device->CreateShaderResourceView(ins[i],&d,hh(i));makeUav(device.Get(),outs[i],outs[i]->GetDesc().Format,hh(4+i));
    }
    device->CreateShaderResourceView(color.Get(),&colorView,hh(3));
    for(float phase : {-.25f,.25f}){
        float* z;float* v;
        depth->Map(0,nullptr,reinterpret_cast<void**>(&z));motion->Map(0,nullptr,reinterpret_cast<void**>(&v));
        for(unsigned i=0;i<W*H;++i){
            const float sample=float(i%W)-phase;
            z[i]=.1f+sample*.00001f;v[i*2]=sample*.002f;v[i*2+1]=0;
        }
        depth->Unmap(0,nullptr);motion->Unmap(0,nullptr);
        list=ring.acquireNext(slot,status);for(auto* r:outs)tracker.transition(list,r,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        uint32_t args[12]={960,540,1,1,std::bit_cast<uint32_t>(phase),0,0,0,0,0,0,0};
        hq.bind(list,reinterpret_cast<float*>(args),gpuHandleOf(hq,0).ptr,gpuHandleOf(hq,4).ptr);list->Dispatch(120,68,1);
        for(auto* r:outs)tracker.uavBarrier(list,r);
        check(ring.submitAndSignal(slot)&&ring.drainQueue(),"HQ jitter guide submit");
        const auto d=read(ad.Get()),mv=read(am.Get());
        check(std::abs(d[200*960+400]-(.1f+800.5f*.00001f))<.0000001f,"HQ depth changed with sample phase");
        check(std::abs(mv[(200*960+400)*2]-.8005f)<.000001f,"HQ velocity changed with sample phase");
    }
    ComPtr<ID3D12InfoQueue> info;device.As(&info);for(UINT64 i=0;i<info->GetNumStoredMessages();++i){SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<uint8_t> b(size);auto* m=reinterpret_cast<D3D12_MESSAGE*>(b.data());info->GetMessage(i,m,&size);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<'\n';check(false,"D3D12 validation");}}
    std::cout<<"PASS GPU two-step motion: pixel/UV units, lens correction, jitter, same-surface interpolation, occlusion history rejection with same-eye camera fallback, reset, local corruption; AFW receives output pixels in both conventions\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
