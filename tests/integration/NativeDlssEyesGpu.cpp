#include "veyra/pipeline/NativeDlssPass.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/RuntimePaths.h"
#include <d3d12sdklayers.h>
#include <winrt/base.h>
#include <bit>
#include <iostream>
using namespace veyra;using namespace veyra::pipeline;
static void check(bool b,const char* s){if(!b){std::cerr<<"FAIL before teardown: "<<s<<std::endl;throw std::runtime_error(s);}}
int main()try{
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);std::cout<<std::unitbuf;
    gfx::D3D12DeviceContext ctx;gfx::DeviceContextDesc dd{};dd.enableDebugLayer=true;Status status{};
    check(ctx.initialize(dd,status),"device");auto* device=ctx.device();gfx::CommandSlotRing ring;
    check(ring.initialize(device,ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),3,status),"ring");
    auto buffer=[&](uint64_t size,D3D12_HEAP_TYPE type){D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=size;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES h{};h.Type=type;ComPtr<ID3D12Resource> r;winrt::check_hresult(device->CreateCommittedResource(&h,D3D12_HEAP_FLAG_NONE,&d,type==D3D12_HEAP_TYPE_UPLOAD?D3D12_RESOURCE_STATE_GENERIC_READ:type==D3D12_HEAP_TYPE_READBACK?D3D12_RESOURCE_STATE_COPY_DEST:D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&r)));return r;};
    constexpr unsigned W=1920,H=1080;
    auto depth=buffer(W*H*4,D3D12_HEAP_TYPE_DEFAULT),motion=buffer(W*H*8,D3D12_HEAP_TYPE_DEFAULT),table=buffer(4896*4,D3D12_HEAP_TYPE_DEFAULT);
    auto data=buffer(W*H*12,D3D12_HEAP_TYPE_UPLOAD),meta=buffer(4896*4,D3D12_HEAP_TYPE_UPLOAD);
    float* f;data->Map(0,nullptr,reinterpret_cast<void**>(&f));std::fill_n(f,W*H,.1f);std::fill_n(f+W*H,W*H*2,0.f);data->Unmap(0,nullptr);
    auto color=makeTexture(device,3840,2160,DXGI_FORMAT_R16G16B16A16_FLOAT,true);
    ComPtr<ID3D12DescriptorHeap> heap;D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;hd.NumDescriptors=1;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    winrt::check_hresult(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)));makeUav(device,color.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,heap->GetCPUDescriptorHandleForHeapStart());
    ComPtr<ID3D12DescriptorHeap> cpuHeap;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_NONE;winrt::check_hresult(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&cpuHeap)));makeUav(device,color.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpuHeap->GetCPUDescriptorHandleForHeapStart());
    unsigned slot=0;auto* list=ring.acquireNext(slot,status);StateTracker tracker;
    tracker.transition(list,depth.Get(),D3D12_RESOURCE_STATE_COPY_DEST);tracker.transition(list,motion.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(depth.Get(),0,data.Get(),0,W*H*4);list->CopyBufferRegion(motion.Get(),0,data.Get(),W*H*4,W*H*8);
    tracker.transition(list,depth.Get(),D3D12_RESOURCE_STATE_COMMON);tracker.transition(list,motion.Get(),D3D12_RESOURCE_STATE_COMMON);
    ngx::NgxCoreHost core;check(core.initialize(device,runtime::localRuntimeDirectory().wstring(),"8562ea46-f1a4-4c0c-9f18-fec4fa0db829","2.1.9",status),"NGX core");
    NativeDlssPass pass;check(pass.initialize(device,list,&core,0,color.Get(),depth.Get(),motion.Get(),table.Get()),"native pass");
    check(ring.submitAndSignal(slot)&&ring.drainQueue(),"init submit");
    auto read=[&](ID3D12Resource* resource,unsigned x,unsigned y){auto desc=resource->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 bytes;
        device->GetCopyableFootprints(&desc,0,1,0,&fp,nullptr,nullptr,&bytes);auto result=buffer(bytes,D3D12_HEAP_TYPE_READBACK);
        list=ring.acquireNext(slot,status);tracker.transition(list,resource,D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION dst{result.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},src{resource,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};dst.PlacedFootprint=fp;
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);check(ring.submitAndSignal(slot)&&ring.drainQueue(),"readback");
        void* p;result->Map(0,nullptr,&p);uint64_t value;std::memcpy(&value,static_cast<char*>(p)+y*fp.Footprint.RowPitch+x*8,8);result->Unmap(0,nullptr);return value;};
    for(unsigned frame=1;frame<=10;++frame){
        const unsigned eye=(frame-1)&1;const bool newSession=frame>=9;const bool reset=frame<=2||frame==9||frame==10;
        meta->Map(0,nullptr,reinterpret_cast<void**>(&f));std::fill_n(f,4896,0.f);f[512]=f[522]=f[523]=1;f[513]=std::bit_cast<float>(frame);f[18]=std::bit_cast<float>(37u);meta->Unmap(0,nullptr);
        list=ring.acquireNext(slot,status);tracker.transition(list,table.Get(),D3D12_RESOURCE_STATE_COPY_DEST);list->CopyBufferRegion(table.Get(),0,meta.Get(),0,4896*4);
        tracker.transition(list,color.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);ID3D12DescriptorHeap* heaps[]{heap.Get()};list->SetDescriptorHeaps(1,heaps);
        const float rgba[4]={eye?0.f:.8f,0.f,eye?.8f:0.f,1};list->ClearUnorderedAccessViewFloat(heap->GetGPUDescriptorHandleForHeapStart(),cpuHeap->GetCPUDescriptorHandleForHeapStart(),color.Get(),rgba,0,nullptr);tracker.uavBarrier(list,color.Get());
        std::array<uint32_t,12> info{};info[0]=37;info[5]=1920|(1080u<<16);info[10]=1;
        std::array<uint32_t,16> id{};id[1]=newSession?2:1;id[3]=frame;id[7]=1;id[9]=eye;id[10]=frame>2?frame-2:0;id[13]=1;
        g6a_frame facts{};g6a_put64(facts.camera+G6A_PREVIOUS_RENDER,frame-1);
        check(pass.dispatch(list,tracker,false,true,frame,info,id,&facts)&&pass.reconstructed(),"eye evaluate");
        check(ring.submitAndSignal(slot)&&ring.drainQueue(),"eye submit");
        const uint64_t state=read(pass.diagnosticState(),0,0);check(uint32_t(state)==0&&uint32_t(state>>32)==unsigned(reset),"eye-local history reset/continuity");
        const auto pixel=read(color.Get(),1920,1080);const auto red=uint16_t(pixel),blue=uint16_t(pixel>>32);
        check(eye?(blue>0x3000&&red<0x2000):(red>0x3000&&blue<0x2000),"opposite-eye color contaminated temporal history");
        check(pass.evaluations()==frame,"eye evaluate count");
        std::cout<<"frame="<<frame<<" eye="<<eye<<" reset="<<reset<<" redHalf="<<red<<" blueHalf="<<blue<<"\n";
    }
    check(pass.release(),"feature release");core.shutdown();ring.shutdown();
    ComPtr<ID3D12InfoQueue> info;device->QueryInterface(IID_PPV_ARGS(&info));
    for(UINT64 i=0;info&&i<info->GetNumStoredMessages();++i){SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<uint8_t> b(size);auto* m=reinterpret_cast<D3D12_MESSAGE*>(b.data());info->GetMessage(i,m,&size);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<'\n';check(false,"D3D12 validation");}}
    std::cout<<"PASS NGX alternating eyes: isolated color histories, same-eye continuity, session reset, clean release, D3D12 errors=0\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
