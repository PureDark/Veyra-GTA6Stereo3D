#include "veyra/engine/DepthStereo.h"
#include <filesystem>
#include <array>
#include <chrono>
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/gfx/CommandSlotRing.h"
#include <winrt/base.h>
#include <d3d12sdklayers.h>
#include <bit>
#include <iostream>
#include <cmath>
#include <cstring>
#include <fstream>
using namespace veyra;
using Microsoft::WRL::ComPtr;
void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
uint32_t crc32(const uint8_t* b,unsigned n){uint32_t c=~0u;while(n--){c^=*b++;for(int i=0;i<8;i++)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}return ~c;}
int main(int argc,char** argv) try {
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    winrt::init_apartment();
    ComPtr<ID3D12Debug> debug;winrt::check_hresult(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)));debug->EnableDebugLayer();
    ComPtr<ID3D12Device> device;winrt::check_hresult(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device)));
    ComPtr<ID3D12InfoQueue> info;device.As(&info);
    ComPtr<ID3D12CommandQueue> queue;D3D12_COMMAND_QUEUE_DESC q{};winrt::check_hresult(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12Fence> fence;winrt::check_hresult(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    winrt::handle event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};gfx::CommandSlotRing ring;Status status{};
    check(ring.initialize(device.Get(),queue.Get(),fence.Get(),event.get(),3,status),"ring");
    unsigned slot=0;auto acquire=[&](){auto* l=ring.acquireNext(slot,status);check(l,"acquire");return l;};
    auto submit=[&](){check(ring.submitAndSignal(slot),"submit");check(ring.drainQueue(),"drain");};
    auto readBuffer=[&](ID3D12Resource* resource){
        auto desc=resource->GetDesc();D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;desc.Flags=D3D12_RESOURCE_FLAG_NONE;
        ComPtr<ID3D12Resource> read;winrt::check_hresult(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
        auto* l=acquire();pipeline::StateTracker s;s.transition(l,resource,D3D12_RESOURCE_STATE_COPY_SOURCE);l->CopyResource(read.Get(),resource);s.transition(l,resource,D3D12_RESOURCE_STATE_COMMON);submit();
        void* data;winrt::check_hresult(read->Map(0,nullptr,&data));std::vector<uint32_t> result(desc.Width/4);std::memcpy(result.data(),data,desc.Width);read->Unmap(0,nullptr);return result;
    };
    check(argc==2||argc==3,"fixture directory and optional live pair ID");
    const bool live=argc==3;
    const uint32_t pair=live?uint32_t(std::stoul(argv[2])):42u;
    const std::filesystem::path dir=argv[1];
    auto file=[&](const std::filesystem::path& path){std::ifstream f(path,std::ios::binary);check(bool(f),"fixture open");return std::vector<uint8_t>{std::istreambuf_iterator<char>(f),{}};};
    constexpr unsigned samples=1920*1080;
    engine::DepthStereo stereo;engine::StereoSettings settings{1,7,0,50};
    stereo.open(device.Get(),queue.Get(),nullptr,L"does-not-exist",640,360,DXGI_FORMAT_R8G8B8A8_UNORM,settings);
    std::array<ComPtr<ID3D12Resource>,2> texture,upload;
    std::array<std::vector<uint8_t>,2> source={file(dir/"mixed.p010"),file(dir/"data.p010")};
    for(unsigned f=0;f<2;++f){
        texture[f]=pipeline::makeTexture(device.Get(),3840,2160,DXGI_FORMAT_P010,false);
        upload[f]=pipeline::makeUploadBuffer(device.Get(),3840ull*3240*2);
        check(source[f].size()==3840ull*3240*2,"full P010 fixture");
    }
    const auto expectedDepth=file(dir/"depth.f32"),expectedMotion=file(dir/"motion.f32"),camera=file(dir/"camera.bin");
    for(unsigned scenario=0;scenario<(live?1u:8u);++scenario){
        for(unsigned f=0;f<2;++f){
            uint16_t* p;winrt::check_hresult(upload[f]->Map(0,nullptr,reinterpret_cast<void**>(&p)));
            std::memcpy(p,source[f].data(),source[f].size());
            if(scenario==1||scenario==2||scenario==6||scenario==7){
                std::ifstream loc(dir/(scenario==1?"y.location":scenario==2?"uv.location":"camera.location"));
                unsigned kind,plane,x,y,bit;check(bool(loc>>kind>>plane>>x>>y>>bit),"corruption coordinate");
                if(kind==f+1){const size_t index=plane?(2160+y)*3840+x*2+plane-1:y*3840+x;p[index]^=uint16_t(16<<6);}
                if(scenario==7){std::ifstream second(dir/"camera2.location");check(bool(second>>kind>>plane>>x>>y>>bit),"second camera coordinate");if(kind==f+1){const size_t index=plane?(2160+y)*3840+x*2+plane-1:y*3840+x;p[index]^=uint16_t(16<<6);}}
            }
            if(scenario==5&&f==0)std::memset(p+2128*3840,0,3840*4*2);
            upload[f]->Unmap(0,nullptr);
        }
        auto* list=acquire();pipeline::StateTracker states;
        if(!(scenario&1))for(unsigned f=0;f<2;++f){
            states.transition(list,texture[f].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            for(unsigned plane=0;plane<2;++plane){
                D3D12_TEXTURE_COPY_LOCATION dst{texture[f].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};dst.SubresourceIndex=plane;
                D3D12_TEXTURE_COPY_LOCATION src{upload[f].Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
                src.PlacedFootprint={plane?3840ull*2160*2:0,{plane?DXGI_FORMAT_R16G16_UNORM:DXGI_FORMAT_R16_UNORM,plane?1920u:3840u,plane?1080u:2160u,1,7680}};
                list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            }
            states.transition(list,texture[f].Get(),D3D12_RESOURCE_STATE_COMMON);
        }
        auto& inputs=(scenario&1)?upload:texture;
        const unsigned pitch=(scenario&1)?7680:0;
        stereo.recordTransport(list,inputs[1].Get(),0,scenario==3?pair+1:pair,scenario!=4,pitch,inputs[0].Get(),pitch);
        submit();auto meta=readBuffer(stereo.transportStatus()),d=readBuffer(stereo.transportDepth()),m=readBuffer(stereo.transportMotion());
        bool valid=scenario!=3&&scenario!=4&&scenario!=5;
        if(meta[512]!=std::bit_cast<uint32_t>(valid?1.f:0.f)){std::cerr<<"header scenario="<<scenario<<" valid="<<std::bit_cast<float>(meta[512])<<"\n";check(false,"header validity");}
        check(meta[523]==std::bit_cast<uint32_t>(valid&&scenario!=7?1.f:0.f),"camera majority/CRC");
        if(valid&&scenario!=7)check(!std::memcmp(meta.data()+16,camera.data(),512),"camera bits");
        unsigned rejected=0;
        for(unsigned i=0;i<samples;++i){
            if(d[i]==0x7fc00000){++rejected;check(m[i*2]==0x7fc00000&&m[i*2+1]==0x7fc00000,"motion rejection");}
            else {check(!std::memcmp(&d[i],expectedDepth.data()+i*4,4),"depth float24 bits");check(!std::memcmp(&m[i*2],expectedMotion.data()+i*8,8),"motion half2 bits");}
        }
        check(rejected==(!valid?samples:(scenario==1||scenario==2?256u:0u)),"payload corruption isolation");
        std::cout<<"v6 case="<<scenario<<" rejected="<<rejected<<" checked="<<samples<<std::endl;
    }
    for(UINT64 i=0;i<info->GetNumStoredMessages();++i){SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<uint8_t> data(size);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());info->GetMessage(i,m,&size);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<std::endl;check(false,"D3D12 validation");}}
    std::cout<<"PASS v6 DepthStereo product path: all 1080p values, both Y/UV frame planes, corruption, camera and pair rejection\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
