#include "veyra/pipeline/G6Capture.h"
#include "veyra/ngx/NgxCoreCache.h"
// Exercise raw RGB24 transport through the production graph without model inference.
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/sink/ImageExportSink.h"
#include "veyra/RuntimePaths.h"
#include "veyra/source/CaptureMediaType.h"
#include <d3d12sdklayers.h>
#include <winrt/base.h>
#include <array>
#include <fstream>
#include <filesystem>
#include <cmath>
#include <iostream>
extern "C" {
#include <libavutil/frame.h>
}

using namespace veyra;

constexpr unsigned W=3840,H=2160;
static int nativeFrameGen(const std::filesystem::path& directory,bool sr,unsigned backend,const std::vector<unsigned>& factors){
    winrt::init_apartment();
    gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status status{};
    gfx::DeviceContextDesc dd{};dd.enableDebugLayer=true;
    if(!ctx.initialize(dd,status)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),6,status))return 2;
    ngx::NgxCoreCache coreCache;
    pipeline::g6::Capture capture;
    unsigned offset=0;
    for(unsigned multiplier:factors){
        std::cout<<"Starting FG backend "<<backend<<" at "<<multiplier<<"x"<<std::endl;
        pipeline::EnhanceGraph graph(ctx,ring,&coreCache);pipeline::EnhanceGraphDesc gd{};
        gd.sourceWidth=W;gd.sourceHeight=H;gd.workWidth=1280;gd.workHeight=720;
        gd.nrWidth=gd.flowWidth=960;gd.nrHeight=gd.flowHeight=540;
        gd.captureBitDepth=8;gd.packedInput=1;gd.enableSr=gd.enableNr=gd.enableFg=false;
        gd.pdFrameGeneration=true;gd.pdFgBackend=backend;gd.pdFgMultiplier=multiplier;gd.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
        if(!graph.initialize(gd)||!graph.createViews())return 2;
        engine::StereoSettings settings{};settings.output=0;settings.cameraAddress="127.0.0.1";
        graph.setStereo(settings);graph.setNativeDlss({sr,0});
        std::vector<uint8_t> bytes(size_t(W)*H*3);
        for(unsigned n=0;n<9;++n){
            std::ifstream input(directory/("frame-"+std::to_string(offset+n)+".bgr24"),std::ios::binary);
            if(!input.read(reinterpret_cast<char*>(bytes.data()),bytes.size()))throw std::runtime_error("mono fixture missing");
            auto tag=pipeline::g6::readTag(bytes.data(),W*3,W,H,true);
            if(!tag)throw std::runtime_error("invalid test tag");
            if(n==6)tag=pipeline::g6::Tag{pipeline::g6::Normal,0};
            auto pair=capture.push(tag,(offset+n)*333333,ctx.device(),[&](AVFrame& f){
                pipeline::selectCaptureUploadTarget(f);
                for(unsigned y=0;y<H;++y)memcpy(f.data[0]+y*f.linesize[0],bytes.data()+y*W*3,W*3);
                f.color_range=AVCOL_RANGE_JPEG;f.color_trc=AVCOL_TRC_IEC61966_2_1;f.colorspace=AVCOL_SPC_RGB;f.color_primaries=AVCOL_PRI_BT709;
                return true;
            },AV_PIX_FMT_BGR24);
            if(!pair)throw std::runtime_error("capture pair");
            pipeline::EnhanceGraph::FrameOutputs out;
            if(!graph.process(pair->color.get(),(offset+n)*1000./30,n==0,out,offset+n+1)||!ring.drainQueue()||!graph.resolveGeneration(out))
                throw std::runtime_error("mono graph processing");
            const bool valid=n==1||n==2||n==5||n==8;
            std::cout<<"mono sr="<<sr<<" frame="<<n<<" candidate="<<out.fgCandidates<<" evaluated="<<out.fgEvaluated<<" valid="<<out.hasGenerated<<" expected="<<valid<<" ngx="<<graph.nativeDlssEvaluations()<<std::endl;
            if(graph.packedStereo(out.videoSlot)||out.hasGenerated!=valid||graph.nativeDlssEvaluations()!=(sr?n+1-(n>=6):0)){
                std::cerr<<"FG status: "<<winrt::to_string(graph.pdFrameGenerationStatus())<<std::endl;
                throw std::runtime_error("mono output, validation or shared NGX evaluation count");
            }
            if(out.fgEvaluated){
                if(out.fgCandidates!=multiplier-1||out.fgEvaluated!=multiplier-1||out.batch.count!=multiplier)
                    throw std::runtime_error("incomplete frame generation batch");
                for(unsigned i=0;i<multiplier-1;++i){
                    const auto& m=out.batch.frames[i];
                    const auto pts=out.batch.a100ns+(out.batch.b100ns-out.batch.a100ns)*(i+1)/multiplier;
                    if(m.kind!=pipeline::FrameKind::Generated||m.subframe!=i+1||!m.lease||
                       m.pts100ns!=pts||m.lease->slot!=out.genSlot+2*i||
                       (m.validity==pipeline::GenerationValidity::Valid)!=valid)
                        throw std::runtime_error("phase slot, timestamp or validity");
                }
            }
            if((n==3||n==4)&&graph.metrics().fgDisabledFrames!=(n-2)*(multiplier-1))throw std::runtime_error("damaged A/B admitted");
        }
        graph.shutdown();offset+=9;
    }
    if(!coreCache.close("test-complete"))throw std::runtime_error("shared NGX teardown");
    capture.reset();ring.shutdown();
    Microsoft::WRL::ComPtr<ID3D12InfoQueue> info;ctx.device()->QueryInterface(IID_PPV_ARGS(&info));
    if(info)for(UINT64 i=0;i<info->GetNumStoredMessagesAllowedByRetrievalFilter();++i){
        SIZE_T n=0;info->GetMessage(i,nullptr,&n);std::vector<uint8_t> bytes(n);
        auto* msg=reinterpret_cast<D3D12_MESSAGE*>(bytes.data());info->GetMessage(i,msg,&n);
        if(msg->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<msg->pDescription<<std::endl;return 1;}
    }
    std::cout<<"PASS shared mono FG through RGB capture, bad endpoints, ordinary input, recovery, D3D12 errors=0"<<std::endl;
    return 0;
}
#include "G6SurfaceGraphReplay.inl"
int main(int argc,char** argv) try {
    if(argc==3&&(std::string(argv[2])=="surface-afw"||std::string(argv[2])=="surface-mono"))return surfaceGraphReplay(argv[1],std::string(argv[2])=="surface-mono");
    if((argc==3||argc==4)&&std::string(argv[2])=="pd-switch"){
        const unsigned backend=argc==4?unsigned(std::stoul(argv[3])):1u;
        if(backend==3)return nativeFrameGen(argv[1],true,backend,{3,2,3,4});
        return nativeFrameGen(argv[1],true,backend,{2,3,6,2});
    }
    if((argc>=3&&argc<=5)&&(std::string(argv[2])=="pd-mono"||std::string(argv[2])=="pd-sr"))
        return nativeFrameGen(argv[1],std::string(argv[2])=="pd-sr",argc>=4?unsigned(std::stoul(argv[3])):2u,{argc==5?unsigned(std::stoul(argv[4])):2u});
    if(argc!=2&&argc!=3)throw std::runtime_error("expected fixture directory and optional mask-mono or mask-sbs");
    const std::string mode=argc==3?argv[2]:"";
    const bool preview=!mode.empty();
    if(preview&&mode!="mask-mono"&&mode!="mask-sbs")throw std::runtime_error("invalid preview mode");
    const bool stereo=mode!="mask-mono";
    std::vector<uint8_t> expected(1920*1080/8);
    std::vector<uint8_t> vehicles(expected.size(),0);
    const bool checkVehicles=preview&&std::filesystem::exists(std::filesystem::path(argv[1])/"vehicle-bytes.bin");
    if(checkVehicles){
        std::ifstream vehicleBits(std::filesystem::path(argv[1])/"vehicle-bytes.bin",std::ios::binary);
        if(!vehicleBits.read(reinterpret_cast<char*>(vehicles.data()),vehicles.size()))throw std::runtime_error("vehicle reference missing");
    }
    if(preview){
        std::ifstream bits(std::filesystem::path(argv[1])/"ped-bytes.bin",std::ios::binary);
        if(!bits.read(reinterpret_cast<char*>(expected.data()),expected.size()))throw std::runtime_error("PED reference missing");
    }
    std::vector<uint8_t> fixture(3840*2160*3);
    std::ifstream input(std::filesystem::path(argv[1])/(preview?"ped.bgr24":"single.bgr24"),std::ios::binary);
    if(!input.read(reinterpret_cast<char*>(fixture.data()),fixture.size()))throw std::runtime_error("RGB fixture missing");
    const auto tag=pipeline::g6::readTag(fixture.data(),3840*3,3840,2160,true);
    if(!tag||tag->kind!=pipeline::g6::Single)throw std::runtime_error("RGB tag");
    constexpr unsigned stride=W*3;
    std::vector<uint8_t> bottomUpFixture(fixture.size());
    for(unsigned y=0;y<H;++y)
        std::memcpy(bottomUpFixture.data()+size_t(H-1-y)*stride,fixture.data()+size_t(y)*stride,stride);
    source::CaptureMediaLayout layout{};
    layout.width=W;
    layout.height=H;
    layout.stride=layout.rowBytes=stride;
    layout.sampleBytes=fixture.size();
    layout.bottomUp=false; // Simulate the GC573 reporting top-down for bottom-up bytes.
    layout.format=AV_PIX_FMT_BGR24;
    layout.packing=source::CapturePacking::Bgr24;
    winrt::init_apartment();gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status st{};
    gfx::DeviceContextDesc dd{};dd.enableDebugLayer=true;
    if(!ctx.initialize(dd,st)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),6,st))return 2;
    pipeline::EnhanceGraph graph(ctx,ring);pipeline::EnhanceGraphDesc gd{};
    gd.sourceWidth=3840;gd.sourceHeight=2160;gd.workWidth=W;gd.workHeight=H;
    gd.nrWidth=gd.flowWidth=960;gd.nrHeight=gd.flowHeight=540;
    gd.captureBitDepth=8;gd.packedInput=1;gd.enableNr=false;gd.enableSr=false;gd.enableFg=false;
    gd.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
    if(!graph.initialize(gd)||!graph.createViews())return 2;
    engine::StereoSettings settings{1,7,40,50};settings.cameraAddress="127.0.0.1";
    settings.pedMaskPreview=preview;
    if(!stereo){settings.output=0;settings.model=0;}
    graph.setStereo(settings);
    pipeline::g6::Capture capture;
    std::vector<pipeline::g6::FramePtr> retained;
    for(unsigned frame=0;frame<5;++frame){
        const bool transport=frame%2==0;
        const bool bottomUp=transport&&frame!=0;
        const bool preferredFlipRows=frame==2;
        const auto& sample=bottomUp?bottomUpFixture:fixture;
        const auto oriented=pipeline::g6::readOrientedTag(sample.data(),stride,W,H,true,layout.bottomUp,preferredFlipRows);
        if(oriented.tag!=tag||oriented.flipRows!=bottomUp)throw std::runtime_error("RGB wire orientation");
        auto write=[&](AVFrame& f){
            pipeline::selectCaptureUploadTarget(f);
            f.color_range=AVCOL_RANGE_JPEG;f.color_trc=AVCOL_TRC_IEC61966_2_1;f.colorspace=AVCOL_SPC_RGB;f.color_primaries=AVCOL_PRI_BT709;
            if(!source::copyCaptureSample(layout,sample.data(),sample.size(),f,oriented.flipRows))return false;
            for(unsigned y=0;y<2160;++y){auto* row=f.data[0]+y*f.linesize[0];
                for(unsigned x=0;x<3840;++x)if(!transport||(x<1924&&y<1082))for(unsigned c=0;c<3;++c)row[x*3+c]=x%600<300?220:70;
            }
            pipeline::sampleCaptureUploadProxy(f,f.data[0],f.linesize[0],false);return true;
        };
        auto paired=capture.push(transport?oriented.tag:std::optional<pipeline::g6::Tag>(pipeline::g6::Tag{pipeline::g6::Normal,42}),frame*166667,ctx.device(),write,AV_PIX_FMT_BGR24);
        if(!paired||!paired->color)throw std::runtime_error("capture pairing");
        retained.push_back(paired->color);auto* f=paired->color.get();
        if(preview&&frame==2)pipeline::captureUploadFrame(f)->g6Identity[8]^=1u;
        pipeline::EnhanceGraph::FrameOutputs out;
        if(!graph.process(f,frame*1000./30,frame==0,out,frame+1)||!ctx.waitForFenceValue(out.videoFenceValue))throw std::runtime_error("graph process");
        sink::RgbaImage result;
        if(graph.packedStereo(out.videoSlot)!=stereo||!sink::readRgba8(ctx,ring,graph.videoFrameResource(out.videoSlot),result))throw std::runtime_error("graph readback");
        if(preview){
            const bool known=transport&&frame!=2;
            for(unsigned y=0;y<H;y+=7)for(unsigned x=0;x<W;x+=11){
                const unsigned i=(y/2)*1920+(stereo?x%1920:x/2);
                const auto* rgb=&result.pixels[(size_t(y)*W+x)*4];
                const unsigned expectedColor=((expected[i/8]>>(i%8))&1u)?255:0;
                const bool car=((vehicles[i/8]>>(i%8))&1u)!=0;
                const unsigned greenBlue=car?255:expectedColor;
                const bool valid=known&&!(checkVehicles&&i/256==17)?(rgb[0]==expectedColor&&rgb[1]==greenBlue&&rgb[2]==greenBlue):
                                       (rgb[0]>0&&rgb[1]==0&&rgb[2]==rgb[0]);
                if(!valid)throw std::runtime_error("incorrect mask at frame "+std::to_string(frame)+" x "+std::to_string(x)+" y "+std::to_string(y));
            }
            std::cout<<mode<<" frame="<<frame<<" valid="<<known<<"\n";
            continue;
        }
        unsigned differences=0;for(unsigned y=20;y<H-20;++y)for(unsigned x=20;x<W/2-20;++x)if(std::abs(int(result.pixels[(y*W+x)*4])-int(result.pixels[(y*W+x+W/2)*4]))>2)++differences;
        if(transport?differences<100:differences!=0)throw std::runtime_error("graph stereo/fallback");
        if(transport){
            unsigned tinted=0;
            for(unsigned y=10;y<H-10;y+=8)for(unsigned x=10;x<W-10;x+=8){unsigned k=(y*W+x)*4;
                if(std::abs(int(result.pixels[k])-int(result.pixels[k+1]))>4||std::abs(int(result.pixels[k])-int(result.pixels[k+2]))>4)++tinted;}
            if(tinted)throw std::runtime_error("transport data leaked into cropped color");
        }
        if(graph.metrics().stereoDepthEvaluations)throw std::runtime_error("native input ran depth inference");
        std::cout<<"frame="<<frame<<" transport="<<transport<<" bottomUp="<<bottomUp
                 <<" preferredFlipRows="<<preferredFlipRows<<" wireFlipRows="<<oriented.flipRows
                 <<" differences="<<differences<<" modelEvaluations=0\n";
    }
    graph.shutdown();retained.clear();capture.reset();ring.shutdown();
    Microsoft::WRL::ComPtr<ID3D12InfoQueue> info;ctx.device()->QueryInterface(IID_PPV_ARGS(&info));
    if(info)for(UINT64 i=0;i<info->GetNumStoredMessagesAllowedByRetrievalFilter();++i){SIZE_T n=0;info->GetMessage(i,nullptr,&n);std::vector<uint8_t> bytes(n);auto* msg=reinterpret_cast<D3D12_MESSAGE*>(bytes.data());info->GetMessage(i,msg,&n);if(msg->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<msg->pDescription<<"\n";return 1;}}
    std::cout<<"PASS RGB single production graph: BGR24 upload -> raw data decode -> cropped color -> SBS -> ordinary fallback -> recovery\n";return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
