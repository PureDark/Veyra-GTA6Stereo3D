// Explicit, bounded device diagnostic. No GUI, audio, configuration writes or GPU readback.
#include "veyra/source/CaptureCardSource.h"
#include "veyra/pipeline/CaptureUploadFrame.h"
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <chrono>
#include <cstdio>
#include <filesystem>
static bool save(const AVFrame* f,const std::filesystem::path& path){
    if(!f||f->format!=AV_PIX_FMT_P010||f->width!=3840||f->height!=2160)return false;
    FILE* file=nullptr;if(_wfopen_s(&file,path.c_str(),L"wb")||!file)return false;
    bool ok=true;
    for(int p=0;p<2;++p)for(int y=0;y<f->height/(p?2:1);++y)
        ok&=fwrite(f->data[p]+ptrdiff_t(y)*f->linesize[p],1,size_t(f->width)*2,file)==size_t(f->width)*2;
    fclose(file);return ok;
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3&&argc!=4){puts("Usage: uv-probe capture:device:format:-1 output-directory [--raw]");return 2;}
    const bool raw=argc==4&&std::wstring(argv[3])==L"--raw";
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    if(FAILED(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device))))return 3;
    veyra::source::CaptureCardSource source;veyra::source::SourceOpenDesc desc;
    desc.path=argv[1];desc.d3d12Device=device.Get();source.setAudioGain(0);source.setBufferMode(1);
    if(desc.path==L"--gc573-p010"){
        // Address the verified card directly; do not instantiate unrelated virtual cameras.
        const veyra::source::CaptureDevice video{L"AVerMedia GC573",LR"(\\?\pci#ven_1461&dev_0054&subsys_57301461&rev_00#0000000101000a3500#{65e8773d-8f56-11d0-a3b9-00a0c9223196}\{adef4cb5-1401-4177-84ee-fe8b26c13a5b})"};
        const std::wstring key=L"3840:2160:166666:{30313050-0000-0010-8000-00AA00389B71}:{05589F80-C356-11CE-BF01-00AA0055595A}:24:808530000";
            const auto formats=veyra::source::CaptureCardSource::formatsByPath(video.path,nullptr,key,L"3840x2160");
            const auto* format=veyra::source::selectCaptureFormat(formats,-1,key);
            if(!format||format->width!=3840||format->height!=2160)return 7;
            desc.path=veyra::source::CaptureCardSource::makeCapturePath(0,video,format->index,-1,nullptr,9,60,format->key);
    }
    if(!source.configure(desc)||!source.start()){wprintf(L"Capture failed: %ls\n",source.errorMessage().c_str());return 4;}
    std::filesystem::path dir=argv[2];std::filesystem::create_directories(dir);
    unsigned count=0;uint32_t last=~0u;
    const auto started=std::chrono::steady_clock::now();
    const auto deadline=started+std::chrono::seconds(12);
    while(std::chrono::steady_clock::now()<deadline&&count<(raw?8u:4u)){
        veyra::pipeline::FramePacket packet;const AVFrame* frame=nullptr;
        auto result=source.tryRead(packet,&frame);
        if(result!=veyra::source::SourceReadStatus::Frame){WaitForSingleObject(source.frameEvent(),100);continue;}
        auto* p=veyra::pipeline::captureUploadFrame(frame);
        if(raw){
            if(std::chrono::steady_clock::now()<started+std::chrono::seconds(1))continue;
            if(!save(frame,dir/(L"raw-"+std::to_wstring(count)+L".p010")))return 5;
            printf("raw %u paired=%u id=%u\n",count,p&&p->g6Pair,p?p->g6PairId:0);++count;continue;
        }
        if(!p||!p->g6Pair||!p->g6Data||p->g6PairId==last)continue;
        last=p->g6PairId;
        // P010 bytes still reside in the capture upload allocation; no GPU work.
        if(!save(frame,dir/(L"mixed-"+std::to_wstring(count)+L".p010"))||
           !save(p->g6Data.get(),dir/(L"data-"+std::to_wstring(count)+L".p010")))return 5;
        printf("captured %u pair %u flags=%08x extent=%08x profile=%u\n",count,last,
            p->g6FrameInfo[0],p->g6FrameInfo[5],p->g6FrameInfo[11]);++count;
    }
    source.close();CoUninitialize();printf("frames=%u\n",count);return count==(raw?8u:4u)?0:6;
}
