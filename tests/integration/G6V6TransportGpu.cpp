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
    check(argc==2,"fixture directory argument");
    const std::filesystem::path dir=argv[1];
    auto file=[&](const std::filesystem::path& path){std::ifstream f(path,std::ios::binary);check(bool(f),"fixture open");return std::vector<uint8_t>{std::istreambuf_iterator<char>(f),{}};};
    auto buffer=[&](unsigned count){
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=uint64_t(count)*4;
        d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12_HEAP_PROPERTIES h{};h.Type=D3D12_HEAP_TYPE_DEFAULT;ComPtr<ID3D12Resource> b;
        winrt::check_hresult(device->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&b)));return b;
    };
    constexpr unsigned samples=1920*1080;
    auto table=buffer(4896),depth=buffer(samples),motion=buffer(samples*2),ui=buffer(samples+samples/8+2);
    pipeline::ComputePass calibrate,decode;
    check(calibrate.create(device.Get(),file(dir.parent_path()/"G6Calibrate.dxil"),6,5,1),"calibrate PSO");
    check(decode.create(device.Get(),file(dir.parent_path()/"G6Decode.dxil"),8,5,3),"decode PSO");
    std::array<ComPtr<ID3D12Resource>,4> texture;
    std::array<ComPtr<ID3D12Resource>,2> upload;
    std::array<std::vector<uint8_t>,2> source={file(dir/"mixed.p010"),file(dir/"data.p010")};
    for(unsigned f=0;f<2;++f){
        texture[f*2]=pipeline::makeTexture(device.Get(),3840,2160,DXGI_FORMAT_R16_UNORM,false);
        texture[f*2+1]=pipeline::makeTexture(device.Get(),1920,1080,DXGI_FORMAT_R16G16_UNORM,false);
        upload[f]=pipeline::makeUploadBuffer(device.Get(),3840ull*3240*2);
        check(source[f].size()==3840ull*3240*2,"full P010 fixture");
    }
    auto cpu=[&](const pipeline::ComputePass& p,unsigned slot){return D3D12_CPU_DESCRIPTOR_HANDLE{p.heap->GetCPUDescriptorHandleForHeapStart().ptr+slot*size_t(p.increment)};};
    auto texView=[&](const pipeline::ComputePass& p,unsigned slot,unsigned index){
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=texture[index]->GetDesc().Format;d.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;d.Texture2D.MipLevels=1;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        device->CreateShaderResourceView(texture[index].Get(),&d,cpu(p,slot));
    };
    auto bufferView=[&](const pipeline::ComputePass& p,unsigned slot,ID3D12Resource* r,bool uav){
        if(uav){D3D12_UNORDERED_ACCESS_VIEW_DESC d{};d.Format=DXGI_FORMAT_R32_FLOAT;d.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;d.Buffer.NumElements=UINT(r->GetDesc().Width/4);device->CreateUnorderedAccessView(r,nullptr,&d,cpu(p,slot));}
        else {D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=DXGI_FORMAT_R32_FLOAT;d.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;d.Buffer.NumElements=UINT(r->GetDesc().Width/4);d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;device->CreateShaderResourceView(r,&d,cpu(p,slot));}
    };
    for(auto* pass:{&calibrate,&decode}){texView(*pass,0,0);texView(*pass,2,1);texView(*pass,3,2);texView(*pass,4,3);}
    texView(calibrate,1,0);bufferView(calibrate,5,table.Get(),true);
    bufferView(decode,1,table.Get(),false);bufferView(decode,5,depth.Get(),true);bufferView(decode,6,motion.Get(),true);bufferView(decode,7,ui.Get(),true);
    const auto expectedDepth=file(dir/"depth.f32"),expectedMotion=file(dir/"motion.f32"),camera=file(dir/"camera.bin");
    const auto expectedUi=std::filesystem::exists(dir/"ui.f32")?file(dir/"ui.f32"):std::vector<uint8_t>(samples*4);
    for(unsigned scenario=0;scenario<8;++scenario){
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
        for(unsigned i=0;i<4;++i){
            states.transition(list,texture[i].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{texture[i].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            D3D12_TEXTURE_COPY_LOCATION src{upload[i/2].Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            src.PlacedFootprint={i%2?3840ull*2160*2:0,{i%2?DXGI_FORMAT_R16G16_UNORM:DXGI_FORMAT_R16_UNORM,i%2?1920u:3840u,i%2?1080u:2160u,1,7680}};
            list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);states.transition(list,texture[i].Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        auto dispatch=[&](pipeline::ComputePass& pass,unsigned groups){
            std::array<uint32_t,8> c{scenario==3?43u:42u,scenario==4?0u:1u};auto words=std::bit_cast<std::array<float,8>>(c);
            auto gpu=pass.heap->GetGPUDescriptorHandleForHeapStart().ptr;pass.bind(list,words.data(),gpu,gpu+5*pass.increment);list->Dispatch(groups,1,1);
        };
        states.transition(list,table.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);dispatch(calibrate,1);
        states.transition(list,table.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        states.transition(list,depth.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);states.transition(list,motion.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);states.transition(list,ui.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);dispatch(decode,8100);
        for(auto& t:texture)states.transition(list,t.Get(),D3D12_RESOURCE_STATE_COMMON);
        for(auto* r:{table.Get(),depth.Get(),motion.Get(),ui.Get()})states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);
        submit();auto meta=readBuffer(table.Get()),d=readBuffer(depth.Get()),m=readBuffer(motion.Get()),u=readBuffer(ui.Get());
        bool valid=scenario!=3&&scenario!=4&&scenario!=5;
        if(meta[512]!=std::bit_cast<uint32_t>(valid?1.f:0.f)){std::cerr<<"header scenario="<<scenario<<" valid="<<std::bit_cast<float>(meta[512])<<"\n";check(false,"header validity");}
        check(meta[523]==std::bit_cast<uint32_t>(valid&&scenario!=7?1.f:0.f),"camera majority/CRC");
        if(valid&&scenario!=7)check(!std::memcmp(meta.data()+16,camera.data(),1024),"camera bits");
        unsigned rejected=0;
        for(unsigned i=0;i<samples;++i){
            if(d[i]==0x7f800000)check(u[i]==0,"corrupt block clears UI");
            else check(!std::memcmp(&u[i],expectedUi.data()+i*4,4),"exact paired UI bit");
            if(d[i]==0x7f800000){++rejected;check(m[i*2]==0x7f800000&&m[i*2+1]==0x7f800000,"block-check rejection reason");}
            else {if(std::memcmp(&d[i],expectedDepth.data()+i*4,4))std::cerr<<"sample="<<i<<" depth="<<std::hex<<d[i]<<" motion="<<m[i*2]<<std::dec<<"\n";check(!std::memcmp(&d[i],expectedDepth.data()+i*4,4),"depth float24 bits");check(!std::memcmp(&m[i*2],expectedMotion.data()+i*8,8),"motion half2 bits");}
        }
        check(rejected==(!valid?samples:(scenario==1||scenario==2?256u:0u)),"payload corruption isolation");
        std::cout<<"v7 case="<<scenario<<" rejected="<<rejected<<" checked="<<samples<<std::endl;
    }
    for(UINT64 i=0;i<info->GetNumStoredMessages();++i){SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<uint8_t> data(size);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());info->GetMessage(i,m,&size);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<std::endl;check(false,"D3D12 validation");}}
    std::cout<<"PASS v7 GPU: all 1080p values, both Y/UV frame planes, corruption, camera and pair rejection\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
