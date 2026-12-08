#include "veyra/pipeline/G6AfwPass.h"
#include "veyra/pipeline/SimulatedHmd.h"
#include "veyra/pipeline/PdStereoFg.h"
#include <PDFrameGenVR.h>
#include "veyra/ngx/NgxCoreHost.h"
#include "veyra/RuntimePaths.h"
#include "veyra/pipeline/EnvironmentPreview.h"
#include <DirectXMath.h>
#include <DirectXPackedVector.h>
#include "veyra/gfx/CommandSlotRing.h"
#include <d3d12sdklayers.h>
#include <winrt/base.h>
#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <cstring>
using namespace veyra;using Microsoft::WRL::ComPtr;
static void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(int argc,char** argv)try{
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);check(argc==2||argc==3||(argc==5&&std::string(argv[2])=="pd-fg"),"fixture directory [hdr10|4k|pd-fg backend multiplier]");
    const bool surfaceReplay=argc==3 && std::string(argv[2])=="surface-ab";
    const bool profile4k=true;
    const bool sameEye=argc==3&&std::string(argv[2])=="afw-same";
    const bool shadowProbe=argc==3&&std::string(argv[2])=="afw-shadow";
    const bool rawAdjacent=shadowProbe||(argc==3&&std::string(argv[2])=="afw-raw");
    const bool alternating=rawAdjacent||sameEye||(argc==3&&std::string(argv[2])=="afw");
    const bool fullMono=argc==3 && std::string(argv[2])=="mono-full";
    const bool hmd=argc==3 && std::string(argv[2])=="mono-hmd";
    const bool mono=hmd||fullMono||(argc==3 && std::string(argv[2])=="mono");
    const bool aer=argc==3 && std::string(argv[2])=="aer";
    const bool pdFg=argc>=3 && std::string(argv[2])=="pd-fg";
    const bool hdr=argc==3 && !profile4k && !mono && !aer && !pdFg;const auto format=hdr?DXGI_FORMAT_R10G10B10A2_UNORM:DXGI_FORMAT_R8G8B8A8_UNORM;
    auto encode=[&](unsigned r,unsigned g,unsigned b){return hdr?0xc0000000u|(r*1023/255)|((g*1023/255)<<10)|((b*1023/255)<<20):0xff000000u|r|(g<<8)|(b<<16);};
    auto red=[&](uint32_t color){return hdr?int((color&1023)*255/1023):int(color&255);};
    ComPtr<ID3D12Debug> debug;winrt::check_hresult(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));debug->EnableDebugLayer();
    ComPtr<ID3D12Device> device;winrt::check_hresult(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device)));
    ComPtr<ID3D12InfoQueue> info;device.As(&info);ComPtr<ID3D12CommandQueue> queue;D3D12_COMMAND_QUEUE_DESC q{};
    winrt::check_hresult(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));ComPtr<ID3D12Fence> fence;
    winrt::check_hresult(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));winrt::handle event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    gfx::CommandSlotRing ring;Status status{};check(ring.initialize(device.Get(),queue.Get(),fence.Get(),event.get(),3,status),"ring");
    auto buffer=[&](unsigned count){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=uint64_t(count)*4;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES h{};h.Type=D3D12_HEAP_TYPE_UPLOAD;ComPtr<ID3D12Resource> r;winrt::check_hresult(device->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&r)));return r;};
    // Default-heap buffers honor the same state transitions as product decode.
    const unsigned nativePixels=1920*1080;
    auto depthUpload=buffer(nativePixels),motionUpload=buffer(nativePixels*2),uiUpload=buffer(nativePixels+nativePixels/8+2);
    float* map;winrt::check_hresult(depthUpload->Map(0,nullptr,reinterpret_cast<void**>(&map)));std::fill_n(map,1920*1080,hmd?.333333f:.033333f);
    // At output x=130 a native tap lands at x=1566. Put a cliff beside it,
    // away from the established HUD and disparity probes.
    for(unsigned y=0;y<1080;++y)std::fill_n(map+y*1920+1567,1920-1567,.066666f);
    depthUpload->Unmap(0,nullptr);
    winrt::check_hresult(motionUpload->Map(0,nullptr,reinterpret_cast<void**>(&map)));std::fill_n(map,1920*1080*2,0.f);
    if(pdFg)for(unsigned y=0;y<1080;++y)for(unsigned x=1280;x<1360;++x)map[2*(y*1920+x)]=-96.f;
    motionUpload->Unmap(0,nullptr);
    winrt::check_hresult(uiUpload->Map(0,nullptr,reinterpret_cast<void**>(&map)));
    for(unsigned y=0;y<1080;++y)for(unsigned x=0;x<1920;++x)map[y*1920+x]=x>=40*12&&x<60*12&&y>=20*12&&y<30*12?1.f:0.f;
    uiUpload->Unmap(0,nullptr);
    auto gpuBuffer=[&](ID3D12Resource* src){auto d=src->GetDesc();D3D12_HEAP_PROPERTIES h{};h.Type=D3D12_HEAP_TYPE_DEFAULT;ComPtr<ID3D12Resource> r;winrt::check_hresult(device->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&r)));return r;};
    auto depth=gpuBuffer(depthUpload.Get()),motion=gpuBuffer(motionUpload.Get()),ui=gpuBuffer(uiUpload.Get());unsigned slot=0;auto* list=ring.acquireNext(slot,status);
    list->CopyResource(depth.Get(),depthUpload.Get());list->CopyResource(motion.Get(),motionUpload.Get());list->CopyResource(ui.Get(),uiUpload.Get());
    D3D12_RESOURCE_BARRIER barriers[3]{};ID3D12Resource* resources[]={depth.Get(),motion.Get(),ui.Get()};for(unsigned i=0;i<3;++i){auto& b=barriers[i];b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={resources[i],D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COMMON};}list->ResourceBarrier(3,barriers);
    check(ring.submitAndSignal(slot)&&ring.drainQueue(),"upload");
    auto target=pipeline::makeTexture(device.Get(),profile4k?3840:160,profile4k?2160:90,format,true);
    auto fullPair=fullMono?pipeline::makeTexture(device.Get(),320,90,format,true):ComPtr<ID3D12Resource>{};
    auto nativeColor=pipeline::makeTexture(device.Get(),1920,1080,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    wchar_t testRuntime[32768]{};check(GetEnvironmentVariableW(L"VEYRA_TEST_NGX_RUNTIME",testRuntime,32768)>0,"private test NGX runtime");
    ngx::NgxCoreHost core;check(core.initialize(device.Get(),testRuntime,"8562ea46-f1a4-4c0c-9f18-fec4fa0db829","2.1.9",status),"NGX core");
    pipeline::G6AfwPass afw;check(afw.initialize(device.Get(),queue.Get(),target.Get(),depth.Get(),motion.Get(),ui.Get(),fullPair.Get(),fullPair.Get(),mono,&core,0,nativeColor.Get()),"AFW initialize");
    auto colorUpload=buffer(profile4k?3840*2160:768*90/4);
    D3D12_RESOURCE_DESC readDesc=colorUpload->GetDesc();D3D12_HEAP_PROPERTIES readHeap{};readHeap.Type=D3D12_HEAP_TYPE_READBACK;
    ComPtr<ID3D12Resource> readback;winrt::check_hresult(device->CreateCommittedResource(&readHeap,D3D12_HEAP_FLAG_NONE,&readDesc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback)));
    g6a_frame f{};auto read=[&](const char* name,void* out,size_t n){std::ifstream file(std::string(argv[1])+"/"+name,std::ios::binary);check(bool(file.read(static_cast<char*>(out),std::streamsize(n))),"fixture");};read("tag.bin",f.tag,128);read("camera.bin",f.camera,1024);
    const float identity[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    const float projection[16]={1,0,0,0,0,160.f/90.f,0,0,0,0,0,-1,0,0,.1f,0};
    for(unsigned at:{G6A_BASE_VIEW,G6A_LEFT_VIEW,G6A_RIGHT_VIEW}){
        std::memcpy(f.camera+at,identity,64);std::memcpy(f.camera+at+16,projection,64);
    }
    f.camera[G6A_LEFT_VIEW+12]=std::bit_cast<uint32_t>(.15f);
    f.camera[G6A_RIGHT_VIEW+12]=std::bit_cast<uint32_t>(-.15f);
    f.camera[112]=f.camera[113]=0;
    #include "G6AfwGuideTest.inc"
    #include "G6AfwFillTest.inc"
    #include "G6AlternatingDlssTest.inc"
    if(mono){
        D3D12_QUERY_HEAP_DESC qd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,10,0};ComPtr<ID3D12QueryHeap> times;
        winrt::check_hresult(device->CreateQueryHeap(&qd,IID_PPV_ARGS(&times)));UINT64 hz;queue->GetTimestampFrequency(&hz);
        engine::StereoSettings settings;settings.model=7;settings.output=1;settings.cameraEnabled=true;settings.afwMode=5;settings.monoMeasure=true;settings.monoStatic=true;settings.eyeSeparationMm=600;settings.convergenceMm=6000;
        settings.simulatedHmd=hmd;
        pipeline::SimulatedHmd simulator;
        uint32_t* colors;winrt::check_hresult(colorUpload->Map(0,nullptr,reinterpret_cast<void**>(&colors)));
        for(unsigned y=0;y<1080;y++)for(unsigned x=0;x<1920;x++){
            auto* h=reinterpret_cast<uint16_t*>(colors)+4*(y*1920+x);
            h[0]=DirectX::PackedVector::XMConvertFloatToHalf(float(x)/1919);
            h[1]=DirectX::PackedVector::XMConvertFloatToHalf(.25f);h[2]=DirectX::PackedVector::XMConvertFloatToHalf(.5f);h[3]=0x3c00;
        }colorUpload->Unmap(0,nullptr);
        for(unsigned frame=0;frame<5;++frame){
            const unsigned id=1000+frame;f.tag[2]=f.camera[4]=id;f.tag[4]=f.camera[5]=id;
            g6a_put64(f.tag+18,id);g6a_put64(f.camera+G6A_RENDER,id);g6a_put64(f.camera+G6A_PREVIOUS_RENDER,id-1);
            g6a_put64(f.tag+6,1000000+frame*33333);g6a_put64(f.camera+12,1000000+frame*33333);
            f.tag[24]=f.camera[G6A_EYE]=G6A_MONO;const unsigned inactiveStatus[]={0,4,2,3,4};f.tag[28]=f.camera[G6A_STATUS]=inactiveStatus[frame];f.tag[13]=f.camera[G6A_MOTION]=1;
            std::memcpy(f.camera+16,identity,64);std::memcpy(f.camera+32,projection,64);std::memcpy(f.camera+48,identity,64);
            std::optional<pipeline::XrCameraPair> pose;
            if(hmd){
                pose=simulator.locate({true,0,3,100,0},1000000+frame*500000);
                auto centre=pipeline::xrMonoSource(*pose);check(bool(centre),"HMD centre pose");
                g6a_vr_fov wire{};check(pipeline::xrWireCamera(*centre,wire),"HMD wire lens");
                const auto& q=centre->eye[0].orientation;const auto& xyz=centre->eye[0].position;
                auto world=DirectX::XMMatrixRotationQuaternion(DirectX::XMVectorSet(q[0],q[1],q[2],q[3]))*DirectX::XMMatrixTranslation(xyz[0],xyz[1],xyz[2]);
                DirectX::XMFLOAT4X4 worldData,viewData;DirectX::XMStoreFloat4x4(&worldData,world);
                DirectX::XMStoreFloat4x4(&viewData,DirectX::XMMatrixInverse(nullptr,world));
                std::memcpy(f.camera+16,&viewData,64);std::memcpy(f.camera+48,&worldData,64);
                f.camera[32]=std::bit_cast<uint32_t>(wire.focal_x[0]);f.camera[37]=std::bit_cast<uint32_t>(wire.pose.focal_y[0]);
                f.tag[28]=f.camera[G6A_STATUS]=1;f.camera[G6A_PROJECTION_MODE]=G6A_OPENXR_MONO;
                g6a_put64(f.tag+20,500+frame);g6a_put64(f.camera+G6A_APPLIED,500+frame);g6a_put64(f.camera+142,1234);
            }
            f.camera[127]=g6a_crc(f.camera,508);f.tag[23]=f.camera[255]=g6a_crc(f.camera,1020);f.tag[31]=g6a_crc(f.tag,124);
            check(pipeline::g6::validMonoCameraFrame(f),"checked native mono camera accepts inactive AFW states");
            auto rejected=f;
            auto seal=[&]{rejected.camera[127]=g6a_crc(rejected.camera,508);rejected.tag[23]=rejected.camera[255]=g6a_crc(rejected.camera,1020);rejected.tag[31]=g6a_crc(rejected.tag,124);};
            for(unsigned value:{1u,5u}){rejected=f;rejected.camera[G6A_PROJECTION_MODE]=0;rejected.tag[28]=rejected.camera[G6A_STATUS]=value;seal();check(!pipeline::g6::validMonoCameraFrame(rejected),"reject active or unknown AFW status");}
            rejected=f;rejected.camera[G6A_PROJECTION_MODE]=0;g6a_put64(rejected.tag+20,7);g6a_put64(rejected.camera+G6A_APPLIED,7);seal();check(!pipeline::g6::validMonoCameraFrame(rejected),"reject applied eye ownership");
            rejected=f;rejected.tag[24]=rejected.camera[G6A_EYE]=0;seal();check(!pipeline::g6::validMonoCameraFrame(rejected),"reject alternating-eye source");
            rejected=f;rejected.camera[16]^=1;check(!pipeline::g6::validMonoCameraFrame(rejected),"reject damaged CAM2");
            float* masks;uiUpload->Map(0,nullptr,reinterpret_cast<void**>(&masks));
            std::fill_n(masks+nativePixels,nativePixels/8,1.f+1.f/512);
            masks[nativePixels+nativePixels/8]=float(f.camera[G6A_CRC]&65535);masks[nativePixels+nativePixels/8+1]=float(f.camera[G6A_CRC]>>16);uiUpload->Unmap(0,nullptr);
            pipeline::environmentPreviewEnabled.store(frame==2);
            list=ring.acquireNext(slot,status);pipeline::StateTracker states;
            states.transition(list,ui.Get(),D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(ui.Get(),uiUpload.Get());states.transition(list,ui.Get(),D3D12_RESOURCE_STATE_COMMON);
            states.transition(list,nativeColor.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{nativeColor.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{colorUpload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            src.PlacedFootprint={0,{DXGI_FORMAT_R16G16B16A16_FLOAT,1920,1080,1,15360}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            list->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,frame*2);
            pipeline::PdAfwObservation observation;
            if(!afw.record(list,states,fence.Get(),ring.lastSignaledValue()+1,target.Get(),f,5,1,frame==4,false,frame==0,{},0,&settings,&observation,nullptr,pose?&*pose:nullptr)){
                list->Close();afw.cancel();check(false,"independent host record");
            }
            if(frame!=2){
                check(observation.dual&&observation.realEye==2&&observation.coverageKind==5,"common stereo observation");
                check(observation.borrowedCombinedRead==true,"guide resource ownership");
                for(unsigned e=0;e<2;++e){check(observation.eyeDepth[e]&&observation.eyeMotion[e]&&observation.eyeReject[e],"per-eye guidance available");
                    check(observation.eyeDepth[e]->GetDesc().Width==1920&&observation.eyeMotion[e]->GetDesc().Format==DXGI_FORMAT_R32G32_FLOAT,"native guide dimensions and units");}
                check(observation.eyeDepth[0]!=observation.eyeDepth[1]&&observation.eyeMotion[0]!=observation.eyeMotion[1],"independent per-eye guides");
            }
            list->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,frame*2+1);
            list->ResolveQueryData(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,frame*2,2,readback.Get(),1024);
            auto* output=fullMono?fullPair.Get():target.Get();
            states.transition(list,output,D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION outputCopy{output,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            for(unsigned eye=0;eye<2;eye++){
                D3D12_TEXTURE_COPY_LOCATION read{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};read.PlacedFootprint={eye*512u,{format,1,1,1,256}};
                const unsigned x=960+eye*1920;
                D3D12_BOX box{x,1080,0,x+1,1081,1};list->CopyTextureRegion(&read,0,0,0,&outputCopy,&box);
            }
            states.transition(list,output,D3D12_RESOURCE_STATE_COMMON);
            check(ring.submitAndSignal(slot),"mono submit");afw.submitted();check(ring.drainQueue(),"mono drain");
            D3D12_RANGE range{0,1040};winrt::check_hresult(readback->Map(0,&range,reinterpret_cast<void**>(&colors)));
            const int left=red(colors[0]),right=red(colors[128]);
            std::cout<<"frame="<<frame<<" left="<<left<<" right="<<right<<std::endl;
            check(left>160&&left<215&&right>160&&right<215,"linear DLSS output encoded exactly once");
            auto* ticks=reinterpret_cast<uint64_t*>(colors+256);std::cout<<"GPU DIBR+2SR+pack ms="<<double(ticks[1]-ticks[0])*1000/hz<<std::endl;
            check(frame==2?std::abs(left-right)<=1:frame==4?left>right:right>left,"dual DLSS preserves eye disparity and swap");readback->Unmap(0,nullptr);
        }
        for(UINT64 i=0;i<info->GetNumStoredMessages();i++){SIZE_T bytes=0;info->GetMessage(i,nullptr,&bytes);std::vector<uint8_t> data(bytes);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());info->GetMessage(i,m,&bytes);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<"\n";check(false,"host D3D12 validation");}}
        std::cout<<"PASS native DIBR -> independent dual NGX SR -> SDR pack, disparity, swap and D3D12 validation\n";return 0;
    }
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
