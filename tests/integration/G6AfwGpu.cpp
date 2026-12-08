#include "veyra/pipeline/G6AfwPass.h"
#include "veyra/pipeline/SimulatedHmd.h"
#include "veyra/pipeline/PdStereoFg.h"
#include <PDFrameGenVR.h>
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
    const bool profile4k=surfaceReplay||(argc==3 && std::string(argv[2])=="4k");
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
    auto depthUpload=buffer(nativePixels),motionUpload=buffer(nativePixels*2),uiUpload=buffer((pdFg||surfaceReplay)?nativePixels+nativePixels/8+2:nativePixels);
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
    pipeline::G6AfwPass afw;check(afw.initialize(device.Get(),queue.Get(),target.Get(),depth.Get(),motion.Get(),ui.Get(),fullPair.Get(),fullPair.Get(),mono),"AFW initialize");
    auto colorUpload=buffer(profile4k?3840*2160:768*90/4);
    D3D12_RESOURCE_DESC readDesc=colorUpload->GetDesc();D3D12_HEAP_PROPERTIES readHeap{};readHeap.Type=D3D12_HEAP_TYPE_READBACK;
    ComPtr<ID3D12Resource> readback;winrt::check_hresult(device->CreateCommittedResource(&readHeap,D3D12_HEAP_FLAG_NONE,&readDesc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback)));
    if(aer){
        const uint64_t sources[]={10,11,11,12,15,16,2,3};
        const unsigned inputs[]={40,80,140,120,160,200,50,100};
        unsigned expected[2]={},nextEye=0;uint64_t last=0;
        for(unsigned n=0;n<8;++n){
            const bool reset=n==0||sources[n]<last,swap=n==4;const unsigned output=n==5?3:1;
            if(reset){expected[0]=expected[1]=0;nextEye=0;}
            if(reset||sources[n]!=last){expected[nextEye]=inputs[n];nextEye^=1;}
            last=sources[n];
            uint32_t* colors;winrt::check_hresult(colorUpload->Map(0,nullptr,reinterpret_cast<void**>(&colors)));
            std::fill_n(colors,192*90,encode(inputs[n],12,16));colorUpload->Unmap(0,nullptr);
            list=ring.acquireNext(slot,status);pipeline::StateTracker states;
            states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{colorUpload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            src.PlacedFootprint={0,{format,160,90,1,768}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            check(afw.recordNative(list,states,target.Get(),sources[n],output,swap,n==0),"native AER record without metadata");
            states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION read{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};read.PlacedFootprint=src.PlacedFootprint;
            list->CopyTextureRegion(&read,0,0,0,&dst,nullptr);states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COMMON);
            check(ring.submitAndSignal(slot)&&ring.drainQueue(),"native AER submission");
            winrt::check_hresult(readback->Map(0,nullptr,reinterpret_cast<void**>(&colors)));
            for(unsigned side=0;side<2;++side){
                const unsigned at=output==3?(side?67:22)*192+80:45*192+(side?120:40);
                check(std::abs(red(colors[at])-int(expected[side^unsigned(swap)]))<=1,"AER eye cache/repeat/drop/swap/reset");
            }
            readback->Unmap(0,nullptr);
        }
        for(UINT64 i=0;i<info->GetNumStoredMessages();++i){SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<uint8_t> data(size);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());info->GetMessage(i,m,&size);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<"\n";check(false,"D3D12 validation");}}
        std::cout<<"PASS native sequential AER: distinct eyes, no metadata, repeats, source gaps, swap, SBS/OU, reset and D3D12 validation\n";return 0;
    }
    g6a_frame f{};auto read=[&](const char* name,void* out,size_t n){std::ifstream file(std::string(argv[1])+"/"+name,std::ios::binary);check(bool(file.read(static_cast<char*>(out),std::streamsize(n))),"fixture");};read("tag.bin",f.tag,128);read("camera.bin",f.camera,1024);
    const float identity[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    const float projection[16]={1,0,0,0,0,160.f/90.f,0,0,0,0,0,-1,0,0,.1f,0};
    for(unsigned at:{G6A_BASE_VIEW,G6A_LEFT_VIEW,G6A_RIGHT_VIEW}){
        std::memcpy(f.camera+at,identity,64);std::memcpy(f.camera+at+16,projection,64);
    }
    f.camera[G6A_LEFT_VIEW+12]=std::bit_cast<uint32_t>(.15f);
    f.camera[G6A_RIGHT_VIEW+12]=std::bit_cast<uint32_t>(-.15f);
    f.camera[112]=f.camera[113]=0;
    if(mono){
        engine::StereoSettings settings;settings.model=7;settings.output=1;settings.cameraEnabled=true;settings.afwMode=5;settings.monoMeasure=true;settings.eyeSeparationMm=600;settings.convergenceMm=6000;
        settings.simulatedHmd=hmd;
        pipeline::SimulatedHmd simulator;
        uint32_t* colors;winrt::check_hresult(colorUpload->Map(0,nullptr,reinterpret_cast<void**>(&colors)));
        for(unsigned y=0;y<90;y++)for(unsigned x=0;x<192;x++)colors[y*192+x]=encode(x,96,128);colorUpload->Unmap(0,nullptr);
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
            list=ring.acquireNext(slot,status);pipeline::StateTracker states;
            states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{colorUpload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            src.PlacedFootprint={0,{format,160,90,1,768}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            if(!afw.record(list,states,fence.Get(),ring.lastSignaledValue()+1,target.Get(),f,5,1,frame==4,true,frame==0,{},0,&settings,nullptr,nullptr,pose?&*pose:nullptr)){
                list->Close();afw.cancel();check(false,"independent host record");
            }
            auto* output=fullMono?fullPair.Get():target.Get();
            states.transition(list,output,D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION outputCopy{output,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            for(unsigned eye=0;eye<2;eye++){
                D3D12_TEXTURE_COPY_LOCATION read{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};read.PlacedFootprint={eye*512u,{format,1,1,1,256}};
                const unsigned x=fullMono?80+eye*160:40+eye*80;
                D3D12_BOX box{x,45,0,x+1,46,1};list->CopyTextureRegion(&read,0,0,0,&outputCopy,&box);
            }
            states.transition(list,output,D3D12_RESOURCE_STATE_COMMON);
            check(ring.submitAndSignal(slot),"mono submit");afw.submitted();check(ring.drainQueue(),"mono drain");
            D3D12_RANGE range{0,516};winrt::check_hresult(readback->Map(0,&range,reinterpret_cast<void**>(&colors)));
            const float hmdShift=80*.05f/(std::tan(110.f*3.14159265358979323846f/360)*.3f);
            const int low=hmd?int(std::round(81-hmdShift)):77,high=hmd?int(std::round(81+hmdShift)):85;
            const int leftExpected=frame==4?high:low,rightExpected=frame==4?low:high;
            std::cout<<"mono frame="<<frame<<" full="<<fullMono<<" status="<<inactiveStatus[frame]<<" left="<<red(colors[0])<<" right="<<red(colors[128])<<" expected="<<leftExpected<<"/"<<rightExpected<<"\n";
            check(std::abs(red(colors[0])-leftExpected)<=1&&std::abs(red(colors[128])-rightExpected)<=1,"analytic mono stereo disparity survives host adapter and packing");readback->Unmap(0,nullptr);
        }
        for(UINT64 i=0;i<info->GetNumStoredMessages();i++){SIZE_T bytes=0;info->GetMessage(i,nullptr,&bytes);std::vector<uint8_t> data(bytes);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());info->GetMessage(i,m,&bytes);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<"\n";check(false,"host D3D12 validation");}}
        std::cout<<"PASS actual G6AfwPass new mono interface, CAM2 adaptation, dual-eye pack and completion; no game camera switching\n";return 0;
    }
    if(surfaceReplay)
#include "G6AfwSurfaceReplay.inl"
    if(profile4k){
        // GPU interval covers prepare, both AFW projections, optional L1 and SBS pack.
        // Input upload, fence drain, and timestamp readback lie outside the interval.
        D3D12_QUERY_HEAP_DESC qd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2,0};
        ComPtr<ID3D12QueryHeap> times;winrt::check_hresult(device->CreateQueryHeap(&qd,IID_PPV_ARGS(&times)));
        UINT64 hz=0;winrt::check_hresult(queue->GetTimestampFrequency(&hz));
        uint32_t* texels;winrt::check_hresult(colorUpload->Map(0,nullptr,reinterpret_cast<void**>(&texels)));
        for(unsigned y=0;y<2160;y++)for(unsigned x=0;x<3840;x++)
            texels[y*3840+x]=encode(64+(x/16)%128,64+(y/32)%128,96);
        colorUpload->Unmap(0,nullptr);
        for(unsigned quality=0;quality<2;quality++){
            std::vector<double> elapsed;
            for(unsigned frame=0;frame<24;frame++){
                unsigned eye=frame%2,id=1000+quality*32+frame;
                f.tag[2]=f.camera[4]=id;f.tag[4]=f.camera[5]=id;
                g6a_put64(f.tag+18,id);g6a_put64(f.camera+G6A_RENDER,id);f.tag[24]=f.camera[G6A_EYE]=eye;
                f.tag[28]=f.camera[G6A_STATUS]=1;f.tag[13]=f.camera[G6A_MOTION]=1;
                std::memcpy(f.camera+16,f.camera+(eye?G6A_RIGHT_VIEW:G6A_LEFT_VIEW),128);
                std::memcpy(f.camera+48,identity,64);f.camera[60]=std::bit_cast<uint32_t>(eye?.15f:-.15f);
                f.camera[127]=g6a_crc(f.camera,508);f.tag[23]=f.camera[255]=g6a_crc(f.camera,1020);f.tag[31]=g6a_crc(f.tag,124);
                float* d;winrt::check_hresult(depthUpload->Map(0,nullptr,reinterpret_cast<void**>(&d)));
                for(unsigned y=0;y<1080;y++)for(unsigned x=0;x<1920;x++)
                    d[y*1920+x]=x>=600+frame*4 && x<1000+frame*4?.05f:.0125f;
                depthUpload->Unmap(0,nullptr);
                list=ring.acquireNext(slot,status);pipeline::StateTracker states;
                states.transition(list,depth.Get(),D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(depth.Get(),depthUpload.Get());
                states.transition(list,depth.Get(),D3D12_RESOURCE_STATE_COMMON);
                states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
                D3D12_TEXTURE_COPY_LOCATION dst{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{colorUpload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
                src.PlacedFootprint={0,{format,3840,2160,1,15360}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
                pipeline::G6AfwOptions opt{};opt.highQuality=quality!=0;
                list->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);
                check(afw.record(list,states,fence.Get(),ring.lastSignaledValue()+1,target.Get(),f,4,1,false,true,frame==0,opt),"4K AFW record");
                list->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);
                list->ResolveQueryData(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,readback.Get(),0);
                check(ring.submitAndSignal(slot),"4K submit");afw.submitted();check(ring.drainQueue(),"4K drain");
                UINT64* ticks;winrt::check_hresult(readback->Map(0,nullptr,reinterpret_cast<void**>(&ticks)));
                if(frame>=4)elapsed.push_back(double(ticks[1]-ticks[0])*1000./double(hz));
                readback->Unmap(0,nullptr);
            }
            std::sort(elapsed.begin(),elapsed.end());
            std::cout<<"4K capture + combined AFW + SBS quality="<<quality<<" frames="<<elapsed.size()
                     <<" median_ms="<<(elapsed[9]+elapsed[10])*.5<<" p95_ms="<<elapsed[18]<<"\n";
        }
        return 0;
    }
    if(pdFg){
        const unsigned backend=argc==5?unsigned(std::stoul(argv[3])):PD_FSR_FG;
        const unsigned multiplier=argc==5?unsigned(std::stoul(argv[4])):2u;
        check(multiplier>=2&&multiplier<=6,"test multiplier");
        std::array<ComPtr<ID3D12Resource>,2*PDFG_MAX_GENERATED> packed;
        for(unsigned i=0;i<2*(multiplier-1);++i)packed[i]=pipeline::makeTexture(device.Get(),160,90,format,true);
        pipeline::PdStereoFg fg;check(fg.initialize(device.Get(),queue.Get(),target.Get(),packed[0].Get(),packed[1].Get(),backend,multiplier,packed.data()),"load PD stereo backend");
        auto sharedDepth=pipeline::makeTexture(device.Get(),1920,1080,DXGI_FORMAT_R32_FLOAT,false);
        auto sharedMotion=pipeline::makeTexture(device.Get(),1920,1080,DXGI_FORMAT_R32G32_FLOAT,false);
        // Distinguish the shared reconstruction field from AFW's original -96-pixel guide.
        winrt::check_hresult(motionUpload->Map(0,nullptr,reinterpret_cast<void**>(&map)));
        for(unsigned y=0;y<1080;++y)for(unsigned x=1280;x<1360;++x)map[2*(y*1920+x)]=-144.f;
        motionUpload->Unmap(0,nullptr);
        list=ring.acquireNext(slot,status);pipeline::StateTracker guideStates;
        auto uploadGuide=[&](ID3D12Resource* from,ID3D12Resource* to,unsigned pitch){
            guideStates.transition(list,to,D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION src{from,D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},dst{to,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            src.PlacedFootprint={0,{to->GetDesc().Format,1920,1080,1,pitch}};
            list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            guideStates.transition(list,to,D3D12_RESOURCE_STATE_COMMON);
        };
        uploadGuide(depthUpload.Get(),sharedDepth.Get(),1920*4);
        uploadGuide(motionUpload.Get(),sharedMotion.Get(),1920*8);
        check(ring.submitAndSignal(slot)&&ring.drainQueue(),"shared native guides uploaded");
        PdFgPair previous{};
        using namespace DirectX;
        auto loadMatrix=[](const float* v){XMFLOAT4X4 m;memcpy(&m,v,64);return XMLoadFloat4x4(&m);};
        for(unsigned mode=1;mode<=4;++mode)for(unsigned frame=0;frame<6;++frame){
            const unsigned id=1000+mode*20+frame+(frame>=4),eye=frame%2;
            f.tag[2]=f.camera[4]=id;f.tag[4]=f.camera[5]=id;
            g6a_put64(f.tag+18,id);g6a_put64(f.camera+G6A_RENDER,id);g6a_put64(f.camera+G6A_PREVIOUS_RENDER,id-1);
            f.camera[2]|=2;f.tag[3]=f.camera[2];f.tag[24]=f.camera[G6A_EYE]=eye;f.tag[28]=f.camera[G6A_STATUS]=1;
            f.tag[13]=f.camera[G6A_MOTION]=1;f.camera[G6A_MOTION_HISTORY]=G6A_MOTION_SAME_EYE_COMPOSED;
            // Small camera yaw and translation over two depth planes; frame five of
            // combined mode instead teleports, without changing its render counter.
            const float shift=mode==2?float(frame)*.09f:mode==3&&frame==5?80.f:0.f;
            const float yaw=mode==2?float(frame)*.012f:0.f;
            for(unsigned e=0;e<2;++e){
                auto m=XMMatrixRotationY(yaw)*XMMatrixTranslation(shift+(e?-.15f:.15f),0,0);
                XMFLOAT4X4 v;XMStoreFloat4x4(&v,m);memcpy(f.camera+(e?G6A_RIGHT_VIEW:G6A_LEFT_VIEW),&v,64);
            }
            std::memcpy(f.camera+16,f.camera+(eye?G6A_RIGHT_VIEW:G6A_LEFT_VIEW),128);
            XMFLOAT4X4 inverse;XMStoreFloat4x4(&inverse,XMMatrixInverse(nullptr,loadMatrix(reinterpret_cast<const float*>(f.camera+16))));
            std::memcpy(f.camera+48,&inverse,64);
            f.camera[127]=g6a_crc(f.camera,508);f.tag[23]=f.camera[255]=g6a_crc(f.camera,1020);f.tag[31]=g6a_crc(f.tag,124);
            float* semantics;winrt::check_hresult(uiUpload->Map(0,nullptr,reinterpret_cast<void**>(&semantics)));
            for(unsigned group=0;group<nativePixels/8;++group){
                unsigned x=(group*8)%1920;unsigned vehicle=x>=900&&x<1100?256u:1u;
                semantics[nativePixels+group]=1.f+float(vehicle)/512.f;
            }
            semantics[nativePixels+nativePixels/8]=float(f.camera[255]&65535);
            semantics[nativePixels+nativePixels/8+1]=float(f.camera[255]>>16);
            uiUpload->Unmap(0,nullptr);
            uint32_t* colors;winrt::check_hresult(colorUpload->Map(0,nullptr,reinterpret_cast<void**>(&colors)));
            const auto hud=encode(240,250,20);
            for(unsigned y=0;y<90;++y)for(unsigned x=0;x<192;++x)
                colors[y*192+x]=x>=40&&x<60&&y>=20&&y<30?hud:encode(x+(eye?8:0),y,64);
            colorUpload->Unmap(0,nullptr);list=ring.acquireNext(slot,status);pipeline::StateTracker states;
            states.transition(list,ui.Get(),D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(ui.Get(),uiUpload.Get());
            states.transition(list,ui.Get(),D3D12_RESOURCE_STATE_COMMON);
            states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{colorUpload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            src.PlacedFootprint={0,{format,160,90,1,768}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            pipeline::PdAfwObservation observation{};pipeline::G6AfwOptions opt{};opt.highQuality=mode==4;opt.clearBeforeWarp=frame%2==1;
            const auto signal=ring.lastSignaledValue()+1;int64_t pts=int64_t(id)*300000;
            check(afw.record(list,states,fence.Get(),signal,target.Get(),f,mode,1,false,true,frame==0,opt,0,nullptr,&observation),"AFW guides");
            check(observation.coverageKind==(mode==4?3u:mode==3?2u:1u),"coverage belongs to final composition");
            const bool shared=mode==1&&frame==2;
            if(shared){observation.sharedDepth=sharedDepth.Get();observation.sharedMotion=sharedMotion.Get();}
            bool consecutive=fg.snapshot(list,states,fence.Get(),signal,observation,f,1,1,pts,1);
            check(consecutive==(frame!=0&&frame!=4&&!(mode==3&&frame==5)),"reset/prime on new mode, render gap or camera cut");
            check(!fg.snapshot(list,states,fence.Get(),signal,observation,f,1,1,pts,1),"repeat rejected");
            const auto* pair=fg.currentSnapshot();check(pair&&pair->pairId==id&&pair->realEye==eye,"snapshot identity");
            for(unsigned e=0;e<2;++e){
                auto* flags=static_cast<ID3D12Resource*>(pair->eyes[e].flags.resource);states.transition(list,flags,D3D12_RESOURCE_STATE_COPY_SOURCE);
                D3D12_TEXTURE_COPY_LOCATION ts{flags,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},rb{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
                rb.PlacedFootprint={e*512u,{DXGI_FORMAT_R8_UINT,160,1,1,256}};
                D3D12_BOX box{0,24,0,160,25,1};list->CopyTextureRegion(&rb,0,0,0,&ts,&box);
                states.transition(list,flags,D3D12_RESOURCE_STATE_COMMON);
            }
            if(mode==2&&consecutive){
                auto& other=pair->eyes[1-eye];unsigned offset=1024;
                for(auto image:{other.depth,other.motion}){
                    auto* tex=static_cast<ID3D12Resource*>(image.resource);
                    states.transition(list,tex,D3D12_RESOURCE_STATE_COPY_SOURCE);
                    D3D12_TEXTURE_COPY_LOCATION srcGuide{tex,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},rb{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
                    rb.PlacedFootprint={offset,{DXGI_FORMAT(image.format),160,1,1,768}};
                    D3D12_BOX box{0,24,0,160,25,1};list->CopyTextureRegion(&rb,0,0,0,&srcGuide,&box);offset+=1024;
                    states.transition(list,tex,D3D12_RESOURCE_STATE_COMMON);
                }
            }
            if(mode==1&&frame==2){
                auto* tex=static_cast<ID3D12Resource*>(pair->eyes[eye].motion.resource);states.transition(list,tex,D3D12_RESOURCE_STATE_COPY_SOURCE);
                D3D12_TEXTURE_COPY_LOCATION srcGuide{tex,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},rb{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
                rb.PlacedFootprint={3072,{DXGI_FORMAT_R16G16_FLOAT,160,1,1,768}};
                D3D12_BOX box{0,24,0,160,25,1};list->CopyTextureRegion(&rb,0,0,0,&srcGuide,&box);states.transition(list,tex,D3D12_RESOURCE_STATE_COMMON);
            }
            check(ring.submitAndSignal(slot),"snapshot submit");afw.submitted();check(ring.drainQueue(),"snapshot drain");
            uint8_t* bits;winrt::check_hresult(readback->Map(0,nullptr,reinterpret_cast<void**>(&bits)));
            for(unsigned e=0;e<2;++e){auto* row=bits+e*512;check(row[48]==PD_HUD,"HUD has no scene guide");
                if(e==eye)check((row[80]&~(shared?PD_ENGINE_MOTION:0))==(PD_OBSERVED|PD_DEPTH|PD_DYNAMIC|PD_VEHICLE)&&(row[72]&~(shared?PD_ENGINE_MOTION:0))==(PD_OBSERVED|PD_DEPTH),"checked vehicle class and N-2 real motion not admitted");
                else if(consecutive){
                    check((row[80]&PD_DEPTH)!=0,"aligned generated-eye depth");
                    for(unsigned x=0;x<160;++x)if((row[x]&7)==PD_SPLAT)
                        check(!(row[x]&PD_ENGINE_MOTION),"current splat with N-2 object endpoint rejected");
                }
            }
            if(mode==1&&frame==2){
                uint16_t half;memcpy(&half,bits+3072+110*4,2);
                check((bits[eye*512+110]&PD_ENGINE_MOTION)&&std::abs(PackedVector::XMConvertHalfToFloat(half)*160+6.f)<.1f,"shared same-eye -144 native pixels converted to an adjacent -6 pixels at 160 wide");
            }
            if(mode==2&&consecutive){
                const unsigned other=1-eye;
                const auto& b=pair->eyes[other].camera;const auto& a=previous.eyes[other].camera;
                auto toPrevious=loadMatrix(b.inverseProjection)*loadMatrix(b.inverseView)*loadMatrix(a.view)*loadMatrix(a.projection);
                for(unsigned x:{80u,140u}){
                    float z;memcpy(&z,bits+1024+4*x,4);
                    uint16_t half[2];memcpy(half,bits+2048+4*x,4);
                    check((bits[other*512+x]&PD_ENGINE_MOTION)!=0,"previous-eye splat guide available");
                    float u=(x+.5f)/160,v=24.5f/90;
                    auto old=XMVector4Transform(XMVectorSet(2*u-1,1-2*v,z,1),toPrevious);
                    float px=(XMVectorGetX(old)/XMVectorGetW(old)*.5f+.5f-u)*160;
                    float py=(.5f-XMVectorGetY(old)/XMVectorGetW(old)*.5f-v)*90;
                    float mx=PackedVector::XMConvertHalfToFloat(half[0])*160,my=PackedVector::XMConvertHalfToFloat(half[1])*90;
                    if(std::abs(mx-px)>1.3f||std::abs(my-py)>1.3f)std::cerr<<"camera projection vs GPU "<<px<<","<<py<<" "<<mx<<","<<my<<"\n";
                    check(std::abs(mx-px)<1.3f&&std::abs(my-py)<1.3f,"near/far same-eye camera correspondence");
                }
            }
            previous=*pair;readback->Unmap(0,nullptr);
            int64_t middle=0;
            check(fg.generate(fence.Get(),signal,pts-300000,middle)==consecutive,"atomic generation");
            if(consecutive){
                check(middle==pts-300000+300000/multiplier,"first phase PTS");
                const unsigned layout=frame%2?1:3;const bool swap=frame==3;
                for(unsigned phase=0;phase<multiplier-1;++phase){
                    const unsigned dst=(frame%2)+2*phase;
                    const auto& generated=packed[dst];
                    check(fg.phasePts(phase)==pts-300000+300000*(phase+1)/multiplier,"phase PTS");
                    list=ring.acquireNext(slot,status);fg.pack(list,states,dst,layout,swap);
                    states.transition(list,generated.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
                    D3D12_TEXTURE_COPY_LOCATION ts{generated.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},rb{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
                    rb.PlacedFootprint=src.PlacedFootprint;list->CopyTextureRegion(&rb,0,0,0,&ts,nullptr);states.transition(list,generated.Get(),D3D12_RESOURCE_STATE_COMMON);
                    check(ring.submitAndSignal(slot)&&ring.drainQueue(),"consumer fence");winrt::check_hresult(readback->Map(0,nullptr,reinterpret_cast<void**>(&colors)));
                    for(unsigned side=0;side<2;++side){
                        const unsigned at=layout==1?24*192+24+side*80:(12+side*45)*192+48;
                        check(colors[at]==hud,"HUD after single SBS/OU packing");
                    }readback->Unmap(0,nullptr);
                }
            }
        }
        for(UINT64 i=0;i<info->GetNumStoredMessages();++i){SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<uint8_t> v(size);auto* m=reinterpret_cast<D3D12_MESSAGE*>(v.data());
            info->GetMessage(i,m,&size);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<"\n";check(false,"validation");}}
        fg.bypass(L"test history reset");
        check(fg.baseRate()>0,"observed base pairs survive interpolation history reset");
        std::cout<<"PASS AFW modes 1..4 including L1, final guides, alternating physical eyes, N-2 exclusion, HUD, SBS/OU, duplicate/gap, GPU fences\n";return 0;
    }
    uint32_t normalCombined[2]{};
    std::array<uint32_t,6> lightingReference{};
    for(unsigned mode=0;mode<5;++mode)for(unsigned frame=0;frame<6;++frame){
        const unsigned eye=frame%2,id=mode*6+frame+100;f.tag[2]=f.camera[4]=id;f.tag[4]=f.camera[5]=id;
        g6a_put64(f.tag+18,id);g6a_put64(f.camera+G6A_RENDER,id);f.tag[24]=f.camera[G6A_EYE]=eye;
        f.tag[28]=f.camera[G6A_STATUS]=1;f.tag[13]=f.camera[G6A_MOTION]=1;
        std::memcpy(f.camera+16,f.camera+(eye?G6A_RIGHT_VIEW:G6A_LEFT_VIEW),128);
        std::memcpy(f.camera+48,identity,64);f.camera[60]=std::bit_cast<uint32_t>(eye?.15f:-.15f);
        f.camera[127]=g6a_crc(f.camera,508);f.tag[23]=f.camera[255]=g6a_crc(f.camera,1020);f.tag[31]=g6a_crc(f.tag,124);
        list=ring.acquireNext(slot,status);pipeline::StateTracker states;
        uint32_t* colors;winrt::check_hresult(colorUpload->Map(0,nullptr,reinterpret_cast<void**>(&colors)));
        const uint32_t hud=encode(255,224,32);
        for(unsigned y=0;y<90;++y)for(unsigned x=0;x<192;++x)
            colors[y*192+x]=x>=40&&x<60&&y>=20&&y<30?hud:encode(x,y>=54 && y<=66 ? (eye?180:60) : 40,96);
        colorUpload->Unmap(0,nullptr);
        states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{colorUpload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        src.PlacedFootprint={0,{format,160,90,1,768}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        const pipeline::G6AfwOptions options{mode==3||mode==4,(mode==3||mode==4)&&(frame==2||frame==3),2.5f,mode==1||mode==3||mode==4};
        check(afw.record(list,states,fence.Get(),ring.lastSignaledValue()+1,target.Get(),f,mode,1,false,true,frame==0||((mode==3||mode==4)&&frame%2==0),options),"AFW record");
        states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION read{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};read.PlacedFootprint=src.PlacedFootprint;
        list->CopyTextureRegion(&read,0,0,0,&dst,nullptr);states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COMMON);
        check(ring.submitAndSignal(slot),"AFW submit");afw.submitted();check(ring.drainQueue(),"AFW drain");
        winrt::check_hresult(readback->Map(0,nullptr,reinterpret_cast<void**>(&colors)));
        const int nativeRed=red(colors[45*192+(eye?120:40)]);
        check(std::abs(nativeRed-81)<=1,"native source eye is preserved");
        check(colors[25*192+25]==hud&&colors[25*192+105]==hud,"HUD is fixed in both eyes");
        if(mode==3){
            const uint32_t otherColor=colors[45*192+(eye?40:120)];
            if(frame<2)normalCombined[eye]=otherColor;
            else if(options.debug)check(otherColor!=normalCombined[eye],"Debug changes generated-eye pixels");
            else check(otherColor==normalCombined[eye],"Disabling Debug restores normal pixels");
        }
        if(mode==3) lightingReference[frame]=colors[60*192+(eye?40:120)];
        if(mode==4) check(colors[60*192+(eye?40:120)]==lightingReference[frame],"enhanced mode changed Combined's choice with eye-dependent lighting");
        if(mode==1){
            const int otherRed=red(colors[45*192+(eye?40:120)]);
            std::cout<<"eye="<<eye<<" native="<<nativeRed<<" warped="<<otherRed<<"\n";
            check(std::abs(otherRed-(nativeRed+(eye?-8:8)))<=2,"opposite eye has the projected eight-pixel disparity");
            // A skipped HUD pixel must not reappear at its depth-shifted location.
            const unsigned ghostX=eye?31:17;
            check(colors[25*192+(eye?0:80)+ghostX]!=hud,"HUD is not duplicated by reprojection");
        }
        readback->Unmap(0,nullptr);
    }
// Background was visible before the close rectangle covered it. On the last
    // frame a lateral target-eye shift exposes a slit missed by BOTH AFW inputs.
    std::array<std::array<unsigned,80>,4> scan{};
    for(unsigned quality=0;quality<4;++quality)for(unsigned frame=0;frame<7;++frame){
        const bool crackCase=quality>=2;
        const unsigned eye=frame%2,id=200+quality*20+frame;
        f.tag[2]=f.camera[4]=id;f.tag[4]=f.camera[5]=id;
        g6a_put64(f.tag+18,id);g6a_put64(f.camera+G6A_RENDER,id);f.tag[24]=f.camera[G6A_EYE]=eye;
        for(unsigned offset:{G6A_LEFT_VIEW,G6A_RIGHT_VIEW}){
            std::memcpy(f.camera+offset,identity,64);std::memcpy(f.camera+offset+16,projection,64);
        }
        f.camera[G6A_RIGHT_VIEW+12]=std::bit_cast<uint32_t>(frame==6?-.2f:0.f);
        std::memcpy(f.camera+16,f.camera+(eye?G6A_RIGHT_VIEW:G6A_LEFT_VIEW),128);
        std::memcpy(f.camera+48,identity,64);
        f.camera[127]=g6a_crc(f.camera,508);f.tag[23]=f.camera[255]=g6a_crc(f.camera,1020);f.tag[31]=g6a_crc(f.tag,124);
        float* depths;winrt::check_hresult(depthUpload->Map(0,nullptr,reinterpret_cast<void**>(&depths)));
        for(unsigned y=0;y<1080;++y)for(unsigned x=0;x<1920;++x)
            depths[y*1920+x]=(crackCase && frame==6 && x>=80*12 && x<84*12) ? .4f :
                (frame>=3 && x>=64*12 && x<96*12)?.1f:.0125f;
        depthUpload->Unmap(0,nullptr);
        uint32_t* colors;winrt::check_hresult(colorUpload->Map(0,nullptr,reinterpret_cast<void**>(&colors)));
        const unsigned bg=frame<3?80:160;
        for(unsigned y=0;y<90;++y)for(unsigned x=0;x<160;++x)
            colors[y*192+x]=frame>=3 && x>=64 && x<96?encode(235,12,12):encode(bg,bg,bg);
        colorUpload->Unmap(0,nullptr);
        list=ring.acquireNext(slot,status);pipeline::StateTracker states;
        states.transition(list,depth.Get(),D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(depth.Get(),depthUpload.Get());
        states.transition(list,depth.Get(),D3D12_RESOURCE_STATE_COMMON);
        states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{colorUpload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        src.PlacedFootprint={0,{format,160,90,1,768}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        pipeline::G6AfwOptions opt{};opt.highQuality=quality==1;opt.clearBeforeWarp=true;
        check(afw.record(list,states,fence.Get(),ring.lastSignaledValue()+1,target.Get(),f,quality==2?3:4,1,false,true,frame==0||(crackCase && frame==6),opt),"HQ record");
        if(frame==6){
            states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION read{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            read.PlacedFootprint=src.PlacedFootprint;list->CopyTextureRegion(&read,0,0,0,&dst,nullptr);
        }
        states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COMMON);
        check(ring.submitAndSignal(slot),"HQ submit");afw.submitted();check(ring.drainQueue(),"HQ drain");
        if(frame==6){
            winrt::check_hresult(readback->Map(0,nullptr,reinterpret_cast<void**>(&colors)));
            for(unsigned x=0;x<80;x++)scan[quality][x]=colors[45*192+80+x];
            readback->Unmap(0,nullptr);
        }
    }
    unsigned repaired=0;
    for(unsigned x=0;x<80;x++) {
        if(red(scan[2][x])<220 && red(scan[3][x])>=230) ++repaired;
        if(red(scan[2][x])>=230) check(scan[2][x]==scan[3][x],"repair changed an existing foreground hit");
    }
    std::cout<<"bounded foreground crack repaired="<<repaired<<"\n";
    check(repaired>0,"new mode failed to bridge the cold-frame foreground slit");
    unsigned recovered=0,feathered=0;
    for(unsigned x=0;x<80;x++){
        int ordinary=red(scan[0][x]),quality=red(scan[1][x]);
        if(ordinary==0 && quality>=77 && quality<=163){
            ++recovered;if(quality>84 && quality<157)++feathered;
            auto green=hdr?int(((scan[1][x]>>10)&1023)*255/1023):int((scan[1][x]>>8)&255);
            check(std::abs(quality-green)<=2,"foreground red leaked into the background seam");
        }else if(ordinary>=230)check(scan[0][x]==scan[1][x],"foreground changed");
    }
    std::cout<<"dual-blind scanline recovered="<<recovered<<" feathered="<<feathered<<"\n";
    if(!feathered){
        for(unsigned x=36;x<54;x++) std::cout<<x<<"="<<red(scan[0][x])<<"/"<<red(scan[1][x])<<" ";
        std::cout<<"\n";
    }
    check(recovered>=3 && feathered>=1,"expected real L1 coverage and same-surface seam interpolation");

    for(UINT64 i=0;i<info->GetNumStoredMessages();++i){SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<uint8_t> data(size);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());info->GetMessage(i,m,&size);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<"\n";check(false,"D3D12 validation");}}
    std::cout<<"PASS capture AFW: 30 baseline frames, five modes, HUD, disparity, reset, external fence, and matched moving-edge sequences with and without L1\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
