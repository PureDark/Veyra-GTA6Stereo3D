#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/gfx/CommandSlotRing.h"
#include <winrt/base.h>
#include <d3d12sdklayers.h>
#include <bit>
#include "veyra/engine/NativePreviewComposite.h"
#include "veyra/engine/LiveRecorder.h"
#include <fstream>
#include <iostream>
using namespace veyra;
using Microsoft::WRL::ComPtr;
static void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(int argc,char** argv)try{
    check(argc==2,"output directory");const std::filesystem::path out=argv[1];
    winrt::init_apartment();ComPtr<ID3D12Debug> debug;winrt::check_hresult(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));debug->EnableDebugLayer();
    ComPtr<ID3D12Device> device;winrt::check_hresult(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device)));
    ComPtr<ID3D12InfoQueue> info;device.As(&info);ComPtr<ID3D12CommandQueue> queue;D3D12_COMMAND_QUEUE_DESC q{};
    winrt::check_hresult(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));ComPtr<ID3D12Fence> fence;
    winrt::check_hresult(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    winrt::handle event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};gfx::CommandSlotRing ring;Status status{};
    check(ring.initialize(device.Get(),queue.Get(),fence.Get(),event.get(),3,status),"ring");
    pipeline::ComputePass pass;std::vector<uint8_t> shader;check(pass.loadShader("RgbToNv12.dxil",shader),"recording shader");
    check(pass.create(device.Get(),shader,3,1,2),"recording PSO");
    constexpr unsigned w=1920,h=1080;
    auto color=pipeline::makeTexture(device.Get(),w,h,DXGI_FORMAT_R8G8B8A8_UNORM,false);
    auto y=pipeline::makeTexture(device.Get(),w,h,DXGI_FORMAT_R8_UNORM,true);
    auto uv=pipeline::makeTexture(device.Get(),w/2,h/2,DXGI_FORMAT_R8G8_UNORM,true);
    engine::NativePreviewComposite composite;
    ID3D12Resource* input[]={color.Get()};
    check(composite.initialize(device.Get(),input,w,h,DXGI_FORMAT_R8G8B8A8_UNORM),"preview composite");
    auto upload=pipeline::makeUploadBuffer(device.Get(),w*h*4);
    void* ptr;winrt::check_hresult(upload->Map(0,nullptr,&ptr));memset(ptr,160,w*h*4);upload->Unmap(0,nullptr);
    auto cpu=[&](unsigned i){return D3D12_CPU_DESCRIPTOR_HANDLE{pass.heap->GetCPUDescriptorHandleForHeapStart().ptr+i*size_t(pass.increment)};};
    pipeline::DescriptorStager stager;check(stager.initialize(device.Get(),1),"SRV staging");
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};srv.Format=color->GetDesc().Format;srv.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;srv.Texture2D.MipLevels=1;srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    stager.stageSrv(composite.output(),&srv,pass.heap.Get(),0);
    pipeline::makeUav(device.Get(),y.Get(),y->GetDesc().Format,cpu(1));pipeline::makeUav(device.Get(),uv.Get(),uv->GetDesc().Format,cpu(2));
    auto td=y->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 bytes=0;device->GetCopyableFootprints(&td,0,1,0,&fp,nullptr,nullptr,&bytes);
    D3D12_RESOURCE_DESC bd{};bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;bd.Width=bytes;bd.Height=bd.DepthOrArraySize=bd.MipLevels=bd.SampleDesc.Count=1;bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;ComPtr<ID3D12Resource> read;
    winrt::check_hresult(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
    std::array<std::vector<uint8_t>,3> pictures;pipeline::StateTracker states;
    for(unsigned mode=0;mode<3;++mode){
        unsigned slot=0;auto* list=ring.acquireNext(slot,status);check(list,"acquire");
        if(!mode){
            states.transition(list,color.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{color.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{upload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            src.PlacedFootprint={0,{DXGI_FORMAT_R8G8B8A8_UNORM,w,h,1,w*4}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        }
        states.transition(list,color.Get(),D3D12_RESOURCE_STATE_COMMON);
        composite.record(list,0,mode,0,false);
        states.transition(list,composite.output(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);states.transition(list,y.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);states.transition(list,uv.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const float constants[8]={std::bit_cast<float>(w),std::bit_cast<float>(h),0,0,0,0,0,0};
        pass.bind(list,constants,pipeline::gpuHandleOf(pass,0).ptr,pipeline::gpuHandleOf(pass,1).ptr);list->Dispatch(120,68,1);
        states.uavBarrier(list,y.Get());states.uavBarrier(list,uv.Get());states.transition(list,y.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION dst{read.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},src{y.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};dst.PlacedFootprint=fp;
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);states.transition(list,composite.output(),D3D12_RESOURCE_STATE_COMMON);check(ring.submitAndSignal(slot)&&ring.drainQueue(),"submit");
        winrt::check_hresult(read->Map(0,nullptr,&ptr));auto& pixels=pictures[mode];pixels.resize(w*h);
        for(unsigned row=0;row<h;++row)memcpy(pixels.data()+row*w,static_cast<char*>(ptr)+row*fp.Footprint.RowPitch,w);read->Unmap(0,nullptr);
        std::ofstream file(out/std::format("badge-{}.pgm",mode),std::ios::binary);file<<"P5\n1920 1080\n255\n";file.write(reinterpret_cast<char*>(pixels.data()),pixels.size());
    }
    for(unsigned mode=1;mode<3;++mode){
        unsigned dark=0,ink=0,changed=0;
        for(unsigned row=0;row<h;++row)for(unsigned col=0;col<w;++col){auto i=row*w+col;
            if(col<23||col>270||row<23||row>110)check(pictures[mode][i]==pictures[0][i],"badge modified pixels outside its rectangle");
            else{dark+=pictures[mode][i]<90;ink+=pictures[mode][i]>190;changed+=pictures[mode][i]!=pictures[0][i];}
        }
        check(dark>14000&&ink>200&&changed>18000,"recorded badge missing background or lettering");
    }
    check(pictures[1]!=pictures[2],"preview labels identical");
    // Exercise the real window blit at 32:9: the badge must stay inside the
    // centered 16:9 picture instead of being clipped with the black side bars.
    pipeline::GraphicsPass blit;std::vector<uint8_t> vs,ps;
    check(pipeline::loadShaderBytes("PresentBlit_vs.dxil",vs)&&pipeline::loadShaderBytes("PresentBlit_ps.dxil",ps)&&
        blit.create(device.Get(),vs,ps,1,DXGI_FORMAT_R8G8B8A8_UNORM,16),"ultrawide blit");
    stager.stageSrv(composite.output(),&srv,blit.heap.Get(),0);
    auto wideDesc=color->GetDesc();wideDesc.Height=540;wideDesc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_HEAP_PROPERTIES gpuHeap{};gpuHeap.Type=D3D12_HEAP_TYPE_DEFAULT;ComPtr<ID3D12Resource> wide;
    winrt::check_hresult(device->CreateCommittedResource(&gpuHeap,D3D12_HEAP_FLAG_NONE,&wideDesc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&wide)));
    ComPtr<ID3D12DescriptorHeap> rtvHeap;D3D12_DESCRIPTOR_HEAP_DESC rh{};rh.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;rh.NumDescriptors=1;
    winrt::check_hresult(device->CreateDescriptorHeap(&rh,IID_PPV_ARGS(&rtvHeap)));auto rtv=rtvHeap->GetCPUDescriptorHandleForHeapStart();device->CreateRenderTargetView(wide.Get(),nullptr,rtv);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT wideFp{};device->GetCopyableFootprints(&wideDesc,0,1,0,&wideFp,nullptr,nullptr,&bytes);bd.Width=bytes;
    ComPtr<ID3D12Resource> wideRead;winrt::check_hresult(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&wideRead)));
    for(unsigned badge=1;badge<3;++badge){
        unsigned slot=0;auto* list=ring.acquireNext(slot,status);check(list,"ultrawide list");composite.record(list,0,badge,0,false);
        states.transition(list,composite.output(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);states.transition(list,wide.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET);
        const float black[4]={0,0,0,1};list->ClearRenderTargetView(rtv,black,0,nullptr);list->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
        D3D12_VIEWPORT viewport{0,0,1920,540,0,1};D3D12_RECT rect{0,0,1920,540};list->RSSetViewports(1,&viewport);list->RSSetScissorRects(1,&rect);
        auto* blitHeap=blit.heap.Get();list->SetDescriptorHeaps(1,&blitHeap);list->SetGraphicsRootSignature(blit.rootSig.Get());list->SetPipelineState(blit.pso.Get());
        const float dims[16]={960,540,0,1,1920,540,.5f,.5f};list->SetGraphicsRoot32BitConstants(0,16,dims,0);list->SetGraphicsRootDescriptorTable(1,blit.heap->GetGPUDescriptorHandleForHeapStart());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);list->DrawInstanced(3,1,0,0);
        states.transition(list,composite.output(),D3D12_RESOURCE_STATE_COMMON);states.transition(list,wide.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION dst{wideRead.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},src{wide.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};dst.PlacedFootprint=wideFp;
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);check(ring.submitAndSignal(slot)&&ring.drainQueue(),"ultrawide submit");
        winrt::check_hresult(wideRead->Map(0,nullptr,&ptr));unsigned dark=0,ink=0;
        for(unsigned row=0;row<540;++row)for(unsigned col=0;col<1920;++col){
            auto* p=static_cast<uint8_t*>(ptr)+row*wideFp.Footprint.RowPitch+col*4;
            if(col<480||col>=1440)check(p[0]==0&&p[1]==0&&p[2]==0,"badge leaked into 32:9 black bars");
            if(col>=492&&col<614&&row>=12&&row<54){dark+=p[0]<100;ink+=p[0]>190;}
        }
        wideRead->Unmap(0,nullptr);check(dark>3000&&ink>40,"badge missing in ultrawide contained picture");
    }
    std::cout<<"32:9 PresentBlit: both badges visible inside the 16:9 picture; side bars remain black\n";
    engine::NativePreviewComposite hdrComposite;
    check(hdrComposite.initialize(device.Get(),input,w,h,DXGI_FORMAT_R10G10B10A2_UNORM),"HDR preview composite");
    engine::LiveRecorder recorder;engine::RecordingSettings settings;
    const auto recording=out/std::format("recording-{}",GetTickCount64());
    settings.directory=recording.wstring();settings.audio=false;settings.hevc=true;settings.fpsLimit=30;
    std::wstring error;check(recorder.start(settings,error),"start test recording");
    recorder.setPresentRateHint(30);
    for(unsigned frame=0;frame<60;++frame){
        const unsigned mode=(frame/10)%3;
        unsigned slot=0;auto* list=ring.acquireNext(slot,status);check(list,"recording list");
        hdrComposite.record(list,0,mode,2,mode==1);
        const bool recorded=recorder.record(list,{hdrComposite.output(),DXGI_FORMAT_R10G10B10A2_UNORM,w,h,2});
        check(ring.submitAndSignal(slot),"recording submit");
        if(recorded)recorder.submitted(fence.Get(),ring.lastSignaledValue());
        check(ring.drainQueue(),"recording drain");Sleep(35);
    }
    recorder.waitIdle(10000);const auto result=recorder.status();
    check(!result.failed&&!result.finishing&&result.files==1&&result.frames>=40,"V switched or interrupted the recording");
    unsigned files=0;for(auto& file:std::filesystem::directory_iterator(recording))files+=file.path().extension()==L".mp4";
    check(files==1,"multiple recording files");
    std::cout<<"HDR recording: "<<result.frames<<" frames, one file, repeated original/output/hidden switches\n";
    for(UINT64 i=0;i<info->GetNumStoredMessages();++i){SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<uint8_t> data(size);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());info->GetMessage(i,m,&size);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR)throw std::runtime_error(m->pDescription);}
    std::cout<<"PASS recorded NV12 pixels contain both badges; outside pixels unchanged; D3D12 errors=0\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
