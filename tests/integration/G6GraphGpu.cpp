#include "veyra/pipeline/G6Capture.h"
// Exercise raw P010 transport through the production graph without model inference.
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/sink/ImageExportSink.h"
#include "veyra/RuntimePaths.h"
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
int main(int argc,char** argv) try {
    std::array<std::vector<uint16_t>,2> fixture;
    for(unsigned i=0;i<2;++i){fixture[i].resize(3840*3240);std::ifstream input(std::filesystem::path(argc>1?argv[1]:"fixtures")/(i?"data.p010":"mixed.p010"),std::ios::binary);
        if(!input.read(reinterpret_cast<char*>(fixture[i].data()),fixture[i].size()*2))throw std::runtime_error("v6 fixture missing");}
    winrt::init_apartment();gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status st{};
    gfx::DeviceContextDesc dd{};dd.enableDebugLayer=true;
    if(!ctx.initialize(dd,st)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),6,st))return 2;
    pipeline::EnhanceGraph graph(ctx,ring);pipeline::EnhanceGraphDesc gd{};
    gd.sourceWidth=3840;gd.sourceHeight=2160;gd.workWidth=W;gd.workHeight=H;
    gd.nrWidth=gd.flowWidth=960;gd.nrHeight=gd.flowHeight=540;
    gd.captureBitDepth=10;gd.enableNr=false;gd.enableSr=false;gd.enableFg=false;
    gd.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
    if(!graph.initialize(gd)||!graph.createViews())return 2;
    graph.setStereo({1,7,40,50});
    pipeline::g6::Capture capture;
    std::vector<pipeline::g6::FramePtr> retained;
    for(unsigned frame=0;frame<3;++frame){
        bool transport=frame!=1;
        auto write=[&](AVFrame& f,bool data){
            pipeline::selectCaptureUploadTarget(f);
            f.color_range=AVCOL_RANGE_JPEG;f.color_trc=AVCOL_TRC_IEC61966_2_1;f.colorspace=AVCOL_SPC_BT709;f.color_primaries=AVCOL_PRI_BT709;
            const auto& source=fixture[data?1:0];
            for(unsigned y=0;y<2160;++y){auto* row=reinterpret_cast<uint16_t*>(f.data[0]+y*f.linesize[0]);
                std::memcpy(row,source.data()+y*3840,7680);
                for(unsigned x=0;x<3840;++x)if(!transport||(!data&&x<1924&&y<1082))row[x]=uint16_t((x%600<300?700:200)<<6);}
            for(unsigned y=0;y<1080;++y){auto* row=reinterpret_cast<uint16_t*>(f.data[1]+y*f.linesize[1]);
                std::memcpy(row,source.data()+(2160+y)*3840,7680);
                for(unsigned x=0;x<3840;++x)if(!transport||(!data&&x<1924&&y<541))row[x]=512<<6;}
            pipeline::sampleCaptureUploadProxy(f,f.data[0],f.linesize[0],false);return true;
        };
        auto first=capture.push(pipeline::g6::Tag{transport?pipeline::g6::Color:pipeline::g6::Normal,42},frame*333334,ctx.device(),[&](AVFrame& f){return write(f,false);});
        if(transport&&first)throw std::runtime_error("incomplete color was published");
        auto paired=transport?capture.push(pipeline::g6::Tag{pipeline::g6::Data,42},frame*333334+166667,ctx.device(),[&](AVFrame& f){return write(f,true);}):first;
        if(!paired||!paired->color)throw std::runtime_error("capture pairing");
        retained.push_back(paired->color);auto* f=paired->color.get();
        pipeline::EnhanceGraph::FrameOutputs out;
        if(!graph.process(f,frame*1000./30,frame==0,out,frame+1)||!ctx.waitForFenceValue(out.videoFenceValue))throw std::runtime_error("graph process");
        sink::RgbaImage result;
        if(!graph.packedStereo(out.videoSlot)||!sink::readRgba8(ctx,ring,graph.videoFrameResource(out.videoSlot),result))throw std::runtime_error("graph readback");
        unsigned differences=0;for(unsigned y=20;y<H-20;++y)for(unsigned x=20;x<W/2-20;++x)if(std::abs(int(result.pixels[(y*W+x)*4])-int(result.pixels[(y*W+x+W/2)*4]))>2)++differences;
        if(transport?differences<100:differences!=0)throw std::runtime_error("graph stereo/fallback");
        if(transport){
            unsigned tinted=0;
            for(unsigned y=10;y<H-10;y+=8)for(unsigned x=10;x<W-10;x+=8){unsigned k=(y*W+x)*4;
                if(std::abs(int(result.pixels[k])-int(result.pixels[k+1]))>4||std::abs(int(result.pixels[k])-int(result.pixels[k+2]))>4)++tinted;}
            if(tinted)throw std::runtime_error("transport data leaked into cropped color");
        }
        if(graph.metrics().stereoDepthEvaluations)throw std::runtime_error("native input ran depth inference");
        std::cout<<"frame="<<frame<<" transport="<<transport<<" differences="<<differences<<" modelEvaluations=0\n";
    }
    graph.shutdown();retained.clear();capture.reset();ring.shutdown();
    Microsoft::WRL::ComPtr<ID3D12InfoQueue> info;ctx.device()->QueryInterface(IID_PPV_ARGS(&info));
    if(info)for(UINT64 i=0;i<info->GetNumStoredMessagesAllowedByRetrievalFilter();++i){SIZE_T n=0;info->GetMessage(i,nullptr,&n);std::vector<uint8_t> bytes(n);auto* msg=reinterpret_cast<D3D12_MESSAGE*>(bytes.data());info->GetMessage(i,msg,&n);if(msg->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<msg->pDescription<<"\n";return 1;}}
    std::cout<<"PASS v5 graph paired P010 upload -> raw data decode -> full color -> SBS -> ordinary fallback -> recovery\n";return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
