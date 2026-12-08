#include "veyra/pipeline/G6Capture.h"
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/sink/ImageExportSink.h"
#include "veyra/RuntimePaths.h"
#include <d3d12sdklayers.h>
#include <winrt/base.h>
#include <fstream>
#include <iostream>
#include <cmath>
extern "C" {
#include <libavutil/frame.h>
}
using namespace veyra;
static std::runtime_error failure(const char* text) { std::cerr << "FAIL before teardown: " << text << std::endl; return std::runtime_error(text); }
std::vector<uint64_t> readHalf(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& ring,ID3D12Resource* texture){
    auto td=texture->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 bytes=0;
    ctx.device()->GetCopyableFootprints(&td,0,1,0,&fp,nullptr,nullptr,&bytes);
    D3D12_RESOURCE_DESC bd{};bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;bd.Width=bytes;bd.Height=bd.DepthOrArraySize=bd.MipLevels=bd.SampleDesc.Count=1;bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;Microsoft::WRL::ComPtr<ID3D12Resource> read;
    winrt::check_hresult(ctx.device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
    unsigned slot=0;Status status{};auto* list=ring.acquireNext(slot,status);if(!list)throw failure("reference copy list");
    pipeline::StateTracker tracker;tracker.transition(list,texture,D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION dst{},src{};dst.pResource=read.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=fp;
    src.pResource=texture;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    tracker.transition(list,texture,D3D12_RESOURCE_STATE_COMMON);
    if(!ring.submitAndSignal(slot)||!ring.drainQueue())throw failure("reference readback");
    void* data=nullptr;winrt::check_hresult(read->Map(0,nullptr,&data));std::vector<uint64_t> pixels(size_t(td.Width)*td.Height);
    for(unsigned y=0;y<td.Height;++y)memcpy(pixels.data()+size_t(y)*td.Width,
        static_cast<const char*>(data)+y*fp.Footprint.RowPitch,td.Width*8);
    read->Unmap(0,nullptr);return pixels;
}
void checkOriginal(gfx::D3D12DeviceContext& ctx,gfx::CommandSlotRing& ring,ID3D12Resource* texture){
    auto td=texture->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 bytes=0;
    ctx.device()->GetCopyableFootprints(&td,0,1,0,&fp,nullptr,nullptr,&bytes);
    D3D12_RESOURCE_DESC bd{};bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;bd.Width=bytes;bd.Height=bd.DepthOrArraySize=bd.MipLevels=bd.SampleDesc.Count=1;bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;Microsoft::WRL::ComPtr<ID3D12Resource> read;
    winrt::check_hresult(ctx.device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
    unsigned slot=0;Status status{};auto* list=ring.acquireNext(slot,status);if(!list)throw failure("reference copy list");
    pipeline::StateTracker tracker;tracker.transition(list,texture,D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION dst{},src{};dst.pResource=read.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=fp;
    src.pResource=texture;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    tracker.transition(list,texture,D3D12_RESOURCE_STATE_COMMON);
    if(!ring.submitAndSignal(slot)||!ring.drainQueue())throw failure("reference readback");
    void* data=nullptr;winrt::check_hresult(read->Map(0,nullptr,&data));unsigned wrong=0,nonzero=0;
    for(unsigned y=0;y<2160;y+=2)for(unsigned x=0;x<3840;x+=2){
        const auto* row=reinterpret_cast<const uint64_t*>(static_cast<const char*>(data)+y*fp.Footprint.RowPitch);
        const auto* next=reinterpret_cast<const uint64_t*>(static_cast<const char*>(data)+(y+1)*fp.Footprint.RowPitch);
        wrong+=row[x]!=row[x+1]||row[x]!=next[x]||row[x]!=next[x+1];nonzero+=(row[x]&0xffffffffffffull)!=0;
    }
    read->Unmap(0,nullptr);
    if(wrong||nonzero<10000)throw failure("V reference contains reconstructed/black pixels, not original 1080p samples");
    std::cout<<"Original reference: all 2073600 native samples preserved as exact 2x2 copies after NGX\n";
}
int main(int argc,char** argv) try {
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    std::cout << std::unitbuf;
    if(argc!=2&&argc!=3)return 2;
    const bool repeatOnly=argc==3&&std::string(argv[2])=="repeat";
    const unsigned model=argc==3&&!repeatOnly?unsigned(std::stoul(argv[2])):0;
    if(model>=3)return 2;
    std::vector<float> ui(1920*1080);
    std::ifstream maskFile(std::filesystem::path(argv[1])/"ui.f32",std::ios::binary);
    if(maskFile&&!maskFile.read(reinterpret_cast<char*>(ui.data()),ui.size()*4))return 2;
    std::array<std::vector<uint16_t>,2> fixture;
    std::array<pipeline::g6::Tag,2> tag;
    for(unsigned i=0;i<2;++i){fixture[i].resize(3840*3240);std::ifstream input(std::filesystem::path(argv[1])/(i?"data.p010":"mixed.p010"),std::ios::binary);
        if(!input.read(reinterpret_cast<char*>(fixture[i].data()),fixture[i].size()*2))return 2;
        const auto t=pipeline::g6::readTag(reinterpret_cast<const uint8_t*>(fixture[i].data()),7680,3840,2160);
        if(!t)throw failure("real capture tag");tag[i]=*t;}
    winrt::init_apartment();gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status{};
    gfx::DeviceContextDesc dd{};dd.enableDebugLayer=true;
    if(!ctx.initialize(dd,status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),6,status))return 2;
    pipeline::EnhanceGraph graph(ctx,ring);pipeline::EnhanceGraphDesc gd{};
    gd.sourceWidth=gd.workWidth=3840;gd.sourceHeight=gd.workHeight=2160;
    gd.nrWidth=gd.flowWidth=960;gd.nrHeight=gd.flowHeight=540;gd.captureBitDepth=10;gd.hdrInput=true;
    gd.enableNr=gd.enableSr=gd.enableFg=false;gd.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
    wchar_t testRuntime[32768]{};
    if(GetEnvironmentVariableW(L"VEYRA_TEST_NGX_RUNTIME",testRuntime,32768))gd.runtimeAbsPath=testRuntime;
    if(!graph.initialize(gd)||!graph.createViews())throw failure("initialize graph");
    graph.setNativeDlss({true,model}); // Must work with Stereo3D and video SR both OFF.
    pipeline::g6::Capture capture;
    std::vector<pipeline::g6::FramePtr> retained;
    uint64_t count=0;
    const unsigned frameCount=repeatOnly?1:GetEnvironmentVariableW(L"VEYRA_NATIVE_DLSS_CAPTURE",nullptr,0)?44:7;
    for(unsigned frame=0;frame<frameCount;++frame){
        // Diagnostic writer test repeats a saved pair after its prior GPU use
        // completed. It verifies capture IO, not temporal quality/convergence.
        if(frame>=7){capture.reset();retained.clear();}
        const bool transport=frame>=7||(frame%2)==0,corrupt=frame==2||frame==4,bulk=frame==4;
        auto write=[&](AVFrame& f,bool data){
            pipeline::selectCaptureUploadTarget(f);
            f.color_range=AVCOL_RANGE_MPEG;f.color_trc=AVCOL_TRC_SMPTE2084;f.colorspace=AVCOL_SPC_BT2020_NCL;f.color_primaries=AVCOL_PRI_BT2020;
            auto& src=fixture[data?1:0];
            for(unsigned y=0;y<2160;++y)std::memcpy(f.data[0]+y*f.linesize[0],src.data()+y*3840,7680);
            for(unsigned y=0;y<1080;++y)std::memcpy(f.data[1]+y*f.linesize[1],src.data()+(2160+y)*3840,7680);
            if(corrupt&&data)reinterpret_cast<uint16_t*>(f.data[0])[0]=0;
            if(bulk&&data)for(unsigned y=0;y<2128;++y)std::memset(f.data[0]+y*f.linesize[0],0,7680);
            pipeline::sampleCaptureUploadProxy(f,f.data[0],f.linesize[0],false);return true;
        };
        // Reproduce the PS system menu: no explicit protocol Normal tag.
        if(frame==1)for(unsigned missing=0;missing<2;++missing)
            if(capture.push({},frame*333334+missing*166667,ctx.device(),[&](AVFrame& f){return write(f,false);}))
                throw failure("isolated invalid tag exposed a transport frame");
        const auto firstTag=frame==1?std::optional<pipeline::g6::Tag>{}:std::optional<pipeline::g6::Tag>{transport?tag[0]:pipeline::g6::Tag{pipeline::g6::Normal,0}};
        auto first=capture.push(firstTag,frame*333334+(frame==1?333334:0),ctx.device(),[&](AVFrame& f){return write(f,false);});
        auto pair=transport?capture.push(tag[1],frame*333334+166667,ctx.device(),[&](AVFrame& f){return write(f,true);}):first;
        if(!pair||!pair->color)throw failure("pairing");
        if(!transport){
            const auto* upload=pipeline::captureUploadFrame(pair->color.get());
            if(!pair->normal||capture.locked()||upload->g6Pair||upload->g6Data||upload->g6PairId||
               (frame==1&&upload->g6Marker))throw failure("system menu retained protocol metadata");
        }
        retained.push_back(pair->color);pipeline::EnhanceGraph::FrameOutputs out;
        if(!graph.process(pair->color.get(),frame*1000./30,frame==0,out,frame*2+1)||!ctx.waitForFenceValue(out.videoFenceValue))throw failure("native graph process");
        if(graph.packedStereo(out.videoSlot))throw failure("native DLSS forced stereo packing");
        if(graph.nativeDlssEvaluations()!=(count+=transport))throw failure("NGX evaluate count / normal fallback");
        if(graph.metrics().stereoDepthEvaluations)throw failure("depth inference ran");
        if(frame==0){
            pipeline::EnhanceGraph::FrameOutputs repeated;
            if(!graph.process(pair->color.get(),1.,false,repeated,2)||!ctx.waitForFenceValue(repeated.videoFenceValue))throw failure("duplicate mono source");
            if(graph.nativeDlssEvaluations()!=count)throw failure("duplicate mono source evaluated NGX twice");
            std::cout<<"PASS duplicate mono source preserves its first NGX observation\n";
        }
        if(transport&&!corrupt&&frame<5){
            checkOriginal(ctx,ring,graph.sourceReference(out.videoSlot));
            auto extracted=readHalf(ctx,ring,graph.nativeUiColor());
            auto original=readHalf(ctx,ring,graph.sourceReference(out.videoSlot));
            if(extracted.size()!=1920*1080)throw failure("UI extraction extent");
            for(unsigned y=0;y<1080;++y)for(unsigned x=0;x<1920;++x){
                const unsigned i=y*1920+x,src=(y*2)*3840+x*2;
                const uint64_t expected=ui[i]?((original[src]&0xffffffffffffull)|(0x3c00ull<<48)):0;
                if(extracted[i]!=expected)throw failure("UI RGBA differs from paired coverage/native color");
            }
            std::cout<<"UI extraction: 2073600 exact coverage/color samples\n";
        }
        if(transport){
            auto* state=graph.nativeDlssDiagnosticState();if(!state)throw failure("no native state");
            D3D12_RESOURCE_DESC desc=state->GetDesc();D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};UINT64 bytes=0;
            ctx.device()->GetCopyableFootprints(&desc,0,1,0,&fp,nullptr,nullptr,&bytes);
            desc={};desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;desc.Width=bytes;desc.Height=desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_READBACK;Microsoft::WRL::ComPtr<ID3D12Resource> read;
            winrt::check_hresult(ctx.device()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
            unsigned slot=0;auto* list=ring.acquireNext(slot,status);if(!list)throw failure("test readback list");
            pipeline::StateTracker tracker;tracker.set(state,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);tracker.transition(list,state,D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION dst{},src{};dst.pResource=read.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;dst.PlacedFootprint=fp;
            src.pResource=state;src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            tracker.transition(list,state,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            if(!ring.submitAndSignal(slot)||!ring.drainQueue())throw failure("test readback submit");
            void* data=nullptr;winrt::check_hresult(read->Map(0,nullptr,&data));const auto rejected=*static_cast<unsigned*>(data);read->Unmap(0,nullptr);
            if(rejected!=unsigned(bulk))throw failure("isolated loss rejected or widespread corruption used by DLSS");
            std::cout<<"GPU whole-frame rejection="<<rejected<<" expected="<<bulk<<"\n";
        }
        sink::RgbaImage result;if(!sink::readRgba8(ctx,ring,graph.videoFrameResource(out.videoSlot),result))throw failure("read result");
        unsigned bright=0;for(size_t k=0;k<result.pixels.size();k+=4)bright+=result.pixels[k]>4;
        if(bright<10000)throw failure("black native result");
        std::cout<<"frame="<<frame<<" paired="<<transport<<" corrupt="<<corrupt<<" ngx="<<count<<" litPixels="<<bright<<"\n";
    }
    graph.setNativeDlss({false,0});
    graph.shutdown();retained.clear();capture.reset();ring.shutdown();
    Microsoft::WRL::ComPtr<ID3D12InfoQueue> info;ctx.device()->QueryInterface(IID_PPV_ARGS(&info));
    if(info)for(UINT64 i=0;i<info->GetNumStoredMessagesAllowedByRetrievalFilter();++i){SIZE_T n=0;info->GetMessage(i,nullptr,&n);std::vector<uint8_t> b(n);auto* m=reinterpret_cast<D3D12_MESSAGE*>(b.data());info->GetMessage(i,m,&n);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<"\n";return 1;}}
    if(repeatOnly)std::cout<<"PASS native mono NGX duplicate identity, UI/source preservation; D3D12 errors=0\n";
    else std::cout<<"PASS native NGX / raw P010 pair / stereo off / normal fallback / isolated block repair / widespread corruption rejection / reacquisition; D3D12 errors=0\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
