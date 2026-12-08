#pragma once
#include "veyra/pipeline/GpuPassUtils.h"
#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <thread>

namespace veyra::pipeline {
// Explicit, bounded diagnostic only. Normal playback allocates nothing and
// never reads pixels back. Each copy is attached to the graph's existing fence;
// the file writer waits on its own thread, never the render thread.
class NativeDlssCapture {
    static constexpr unsigned frameCount=8,resourceCount=9;
    struct Image {
        ComPtr<ID3D12Resource> read;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT64 rowBytes=0;
        unsigned rows=1,width=0,height=1,format=0;
        bool buffer=false;
    };
    struct Frame {
        std::array<Image,resourceCount> images;
        std::array<uint32_t,12> info{};
        unsigned pair=0;float jx=0,jy=0;bool reset=false;
    };
    std::array<Frame,frameCount> frames_;
    std::filesystem::path path_;
    std::thread writer_;
    unsigned seen_=0,recorded_=0,submitted_=0;
    bool ready_=false,waitForInvalid_=false,waitForTrigger_=false;
    uint64_t nextTriggerPoll_=0;
    std::array<ComPtr<ID3D12Fence>,frameCount> probeFences_;
    std::array<uint64_t,frameCount> probeValues_{};
    int pendingProbe_=-1;
public:
    static std::unique_ptr<NativeDlssCapture> open() {
        wchar_t value[32768]{};
        const auto n=GetEnvironmentVariableW(L"VEYRA_NATIVE_DLSS_CAPTURE",value,32768);
        if(!n||n>=32768)return {};
        std::filesystem::path path(value);std::error_code ec;
        if(!path.is_absolute())return {};
        if(!std::filesystem::create_directory(path,ec)){
            // A normal-video -> protocol reinitialization may abandon an armed
            // capture before it wrote any frames. Re-arm only that empty slot;
            // never overwrite a previous capture or another directory's data.
            if(ec||!std::filesystem::is_directory(path,ec))return {};
            for(const auto& entry:std::filesystem::directory_iterator(path,ec))
                if(entry.path().filename()!=L"trigger.txt"||!entry.is_regular_file())return {};
            if(ec)return {};
        }
        auto p=std::make_unique<NativeDlssCapture>();p->path_=std::move(path);
        p->waitForInvalid_=GetEnvironmentVariableW(L"VEYRA_NATIVE_DLSS_CAPTURE_ON_INVALID",value,32768)>0;
        p->waitForTrigger_=GetEnvironmentVariableW(L"VEYRA_NATIVE_DLSS_CAPTURE_TRIGGER",value,32768)>0;
        return p;
    }
    ~NativeDlssCapture(){if(writer_.joinable())writer_.join();}
    void prepare(const std::array<ID3D12Resource*,resourceCount>& resources) {
        ComPtr<ID3D12Device> device;if(FAILED(resources[0]->GetDevice(IID_PPV_ARGS(&device))))return;
        for(auto& f:frames_)for(unsigned i=0;i<resourceCount;++i){
            if(!resources[i])continue;
            auto& image=f.images[i];auto desc=resources[i]->GetDesc();
            // ui.f32 exposes only the legacy native HUD plane to diagnostic readers.
            if(i==6 && desc.Dimension==D3D12_RESOURCE_DIMENSION_BUFFER && desc.Width>1920ull*1080*sizeof(float))
                desc.Width=1920ull*1080*sizeof(float);
            image.width=unsigned(desc.Width);image.height=desc.Height;image.format=unsigned(desc.Format);
            image.buffer=desc.Dimension==D3D12_RESOURCE_DIMENSION_BUFFER;
            UINT64 bytes=desc.Width;image.rowBytes=bytes;
            if(!image.buffer)device->GetCopyableFootprints(&desc,0,1,0,&image.footprint,&image.rows,&image.rowBytes,&bytes);
            desc={};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=bytes;
            desc.Height=desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;
            if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&image.read)))){
                log::error("native-dlss-capture","Cannot allocate bounded diagnostic buffers");return;
            }
        }
        ready_=true;
        log::info("native-dlss-capture","Armed: 32 warmup frames, then 8 consecutive input/output/depth/motion/status/table frames");
        if(waitForTrigger_)log::info("native-dlss-capture","Waiting for trigger.txt in the diagnostic capture directory");
    }
    void record(ID3D12GraphicsCommandList* list,StateTracker& tracker,
                const std::array<ID3D12Resource*,resourceCount>& resources,
                unsigned pair,float jx,float jy,bool reset,const std::array<uint32_t,12>& info) {
        if(!ready_||recorded_==frameCount)return;
        if(waitForTrigger_){
            // Explicit diagnostics only: leave readbacks idle until the HUD is visible.
            const auto now=GetTickCount64();if(now<nextTriggerPoll_)return;
            nextTriggerPoll_=now+100;std::error_code ec;
            if(!std::filesystem::exists(path_/"trigger.txt",ec))return;
            waitForTrigger_=false;
            log::info("native-dlss-capture","Trigger received; warming up before consecutive capture");
        }
        if(seen_++<32)return;
        if(waitForInvalid_){
            // Explicit diagnostic: poll only completed 8-byte status copies.
            // Never wait on the rendering thread or read full frames until failure.
            int freeProbe=-1;
            for(unsigned n=0;n<frameCount;++n){
                auto& fence=probeFences_[n];
                if(fence&&fence->GetCompletedValue()>=probeValues_[n]){
                    if(fence->GetCompletedValue()!=UINT64_MAX){
                        void* data=nullptr;D3D12_RANGE read{0,8};
                        if(SUCCEEDED(frames_[n].images[4].read->Map(0,&read,&data))){
                            waitForInvalid_&=static_cast<uint32_t*>(data)[0]==0;
                            D3D12_RANGE noWrites{0,0};frames_[n].images[4].read->Unmap(0,&noWrites);
                        }
                    }
                    fence.Reset();
                }
                if(!fence)freeProbe=int(n);
            }
            if(waitForInvalid_){
                if(freeProbe>=0){
                    auto& image=frames_[freeProbe].images[4];auto* state=resources[4];
                    const auto prior=tracker.get(state);tracker.transition(list,state,D3D12_RESOURCE_STATE_COPY_SOURCE);
                    D3D12_TEXTURE_COPY_LOCATION dst{},src{};dst.pResource=image.read.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=image.footprint;
                    src.pResource=state;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
                    tracker.transition(list,state,prior);pendingProbe_=freeProbe;
                }
                return;
            }
            log::info("native-dlss-capture","GPU fallback observed; capturing 8 raw decoder frames");
        }
        auto& f=frames_[recorded_++];f.pair=pair;f.jx=jx;f.jy=jy;f.reset=reset;f.info=info;
        for(unsigned i=0;i<resourceCount;++i){
            if(!resources[i])continue;
            const auto prior=tracker.get(resources[i]);tracker.transition(list,resources[i],D3D12_RESOURCE_STATE_COPY_SOURCE);
            auto& image=f.images[i];
            if(image.buffer)list->CopyBufferRegion(image.read.Get(),0,resources[i],0,image.rowBytes);
            else {
                D3D12_TEXTURE_COPY_LOCATION dst{},src{};dst.pResource=image.read.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=image.footprint;
                src.pResource=resources[i];src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            }
            tracker.transition(list,resources[i],prior);
        }
    }
    void submitted(ID3D12Fence* fence,uint64_t value) {
        if(pendingProbe_>=0){probeFences_[pendingProbe_]=fence;probeValues_[pendingProbe_]=value;pendingProbe_=-1;}
        if(recorded_<=submitted_)return;
        submitted_=recorded_;if(submitted_!=frameCount)return;
        writer_=std::thread([this,fence=ComPtr<ID3D12Fence>(fence),value]{
            try {
                if(fence->GetCompletedValue()<value){
                    HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);if(!event)return;
                    const auto hr=fence->SetEventOnCompletion(value,event);
                    const auto wait=SUCCEEDED(hr)?WaitForSingleObject(event,30000):WAIT_FAILED;
                    CloseHandle(event);if(wait!=WAIT_OBJECT_0)return;
                }
                if(fence->GetCompletedValue()==UINT64_MAX)return;
                static constexpr const char* names[]={"input.rgba16f","output.rgba16f","depth.f32","motion.rg32f","state.u32","table.f32","ui.f32","prepared-motion.rg32f","history-mask.r8"};
                for(unsigned n=0;n<frameCount;++n){
                    auto& f=frames_[n];const auto folder=path_/std::format("{:02}",n);std::filesystem::create_directory(folder);
                    std::ofstream meta(folder/"frame.json");meta<<std::format("{{\"pair\":{},\"jitter\":[{},{}],\"reset\":{},\"info\":[",f.pair,f.jx,f.jy,f.reset);
                    for(unsigned i=0;i<f.info.size();++i)meta<<(i?",":"")<<f.info[i];meta<<"],\"resources\":[";
                    for(unsigned i=0;i<resourceCount;++i){
                        auto& im=f.images[i];if(!im.read)continue;void* data=nullptr;
                        if(FAILED(im.read->Map(0,nullptr,&data)))throw std::runtime_error("Map capture");
                        std::ofstream file(folder/names[i],std::ios::binary);
                        for(unsigned row=0;row<im.rows;++row)file.write(static_cast<const char*>(data)+(im.buffer?0:im.footprint.Offset+size_t(row)*im.footprint.Footprint.RowPitch),im.rowBytes);
                        D3D12_RANGE noWrites{0,0};im.read->Unmap(0,&noWrites);
                        if(!file)throw std::runtime_error("Write capture");
                        meta<<(i?",":"")<<std::format("{{\"file\":\"{}\",\"width\":{},\"height\":{},\"format\":{},\"rowBytes\":{}}}",names[i],im.width,im.height,im.format,im.rowBytes);
                        im.read.Reset();
                    }
                    meta<<"]}";
                }
                std::ofstream(path_/"complete.txt")<<"8 consecutive frames; RGBA16F and float data are linear, tightly packed.\n";
                log::info("native-dlss-capture","Saved 8 consecutive frames; diagnostic copies finished");
            }catch(const std::exception& e){log::error("native-dlss-capture",e.what());}
        });
    }
};
}
