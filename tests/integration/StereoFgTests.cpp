// Exercise NR -> real-frame stereo -> DLSS 2x before any presentation code runs.
#include "veyra/pipeline/EnhanceGraph.h"
#include "veyra/gfx/D3D12DeviceContext.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/sink/ImageExportSink.h"
#include "veyra/RuntimePaths.h"
#include <d3d12sdklayers.h>
#include <winrt/base.h>
#include <array>
#include <cmath>
#include <iostream>
extern "C" {
#include <libavutil/frame.h>
}

using namespace veyra;
constexpr unsigned W=960, H=540, Count=32;

std::array<double,2> eyeCenters(const sink::RgbaImage& im) {
    std::array<double,2> centers{};
    for(unsigned eye=0;eye<2;++eye){
        double sum=0, samples=0;
        for(unsigned x=0;x<W/2;++x){
            const auto* rgb=&im.pixels[(H/2*W+eye*W/2+x)*4];
            if(int(rgb[0])-rgb[1]>90){sum+=x; ++samples;}
        }
        if(samples<16 || samples>80) throw std::runtime_error("missing or malformed foreground in an eye");
        centers[eye]=sum/samples;
    }
    return centers;
}

int main() try {
    winrt::init_apartment();
    gfx::D3D12DeviceContext ctx; gfx::CommandSlotRing ring; Status st{};
    gfx::DeviceContextDesc dd{}; dd.enableDebugLayer=true;
    if(!ctx.initialize(dd,st)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),6,st)) return 2;
    pipeline::EnhanceGraph graph(ctx,ring);
    pipeline::EnhanceGraphDesc gd{};
    gd.sourceWidth=gd.workWidth=W; gd.sourceHeight=gd.workHeight=H;
    gd.nrWidth=gd.flowWidth=480; gd.nrHeight=gd.flowHeight=270;
    gd.rgbInput=true; gd.enableNr=true; gd.enableSr=false; gd.enableFg=true; gd.fgMultiplier=2;
    gd.frameGenerationBackend=engine::FrameGenerationBackend::Dlss;
    gd.fgMotion=engine::MotionSource::OpticalFlow;
    gd.runtimeAbsPath=runtime::localRuntimeDirectory().wstring();
    if(!graph.initialize(gd)||!graph.createViews()) return 2;
    graph.setStereo({1,0,30,45});
    AVFrame* f=av_frame_alloc();
    if(!f)return 2;
    f->format=AV_PIX_FMT_RGBA; f->width=W; f->height=H; f->color_range=AVCOL_RANGE_JPEG;
    f->color_trc=AVCOL_TRC_IEC61966_2_1; f->colorspace=AVCOL_SPC_RGB;
    if(av_frame_get_buffer(f,32)<0)return 2;
    unsigned checked=0;
    double midpointError=0, disparity=0;
    std::array<double,2> prev{};
    for(unsigned i=0;i<Count;++i){
        unsigned x0=100+8*i;
        for(unsigned y=0;y<H;++y) for(unsigned x=0;x<W;++x) {
            auto* rgb=f->data[0]+y*f->linesize[0]+4*x;
            bool bar=x>=x0 && x<x0+96 && y>H/4 && y<3*H/4;
            rgb[0]=bar?230:25; rgb[1]=bar?36:65; rgb[2]=bar?64:80+(x/24%2)*35; rgb[3]=255;
        }
        pipeline::EnhanceGraph::FrameOutputs out;
        if(!graph.process(f,i*1000./30,i==0,out,i+1) ||
           !ctx.waitForFenceValue(std::max(out.videoFenceValue,out.genFenceValue)) || !graph.resolveGeneration(out))return 2;
        sink::RgbaImage real;
        if(!graph.packedStereo(out.videoSlot)||!sink::readRgba8(ctx,ring,graph.videoFrameResource(out.videoSlot),real))return 2;
        auto current=eyeCenters(real);
        if(i>=4 && out.hasGenerated){
            sink::RgbaImage gen;
            if(!sink::readRgba8(ctx,ring,graph.generatedFrameResource(out.genSlot),gen))return 2;
            auto centers=eyeCenters(gen);
            for(unsigned eye=0;eye<2;++eye){
                midpointError+=std::abs(centers[eye]-(prev[eye]+current[eye])*.5);
            }
            disparity+=std::abs(centers[0]-centers[1]);
            ++checked;
        }
        prev=current;
    }
    const auto nr=graph.metrics().nrEvaluateCount, depth=graph.metrics().stereoDepthEvaluations;
    for(unsigned toggle=0;toggle<2;++toggle){
        graph.setStereo({toggle,0,30,45});
        pipeline::EnhanceGraph::FrameOutputs out;
        if(!graph.process(f,(Count+toggle)*1000./30,false,out,Count+toggle+1) ||
           !ctx.waitForFenceValue(std::max(out.videoFenceValue,out.genFenceValue)) || !graph.resolveGeneration(out))return 2;
        if(graph.packedStereo(out.videoSlot)!=bool(toggle) || out.hasGenerated ||
           graph.metrics().stereoDepthEvaluations!=depth+toggle) {
            throw std::runtime_error("mixed FG layouts or unexpected depth call on stereo toggle");
        }
    }
    av_frame_free(&f);
    std::cout<<"source="<<Count<<" nr="<<nr<<" depth="<<depth<<" checkedGenerated="<<checked
             <<" meanMidpointErrorPx="<<midpointError/(2*std::max(1u,checked))
             <<" meanDisparityPx="<<disparity/std::max(1u,checked)<<"\n";
    graph.shutdown();ring.shutdown();
    unsigned errors=0;
    Microsoft::WRL::ComPtr<ID3D12InfoQueue> info;
    if(SUCCEEDED(ctx.device()->QueryInterface(IID_PPV_ARGS(&info)))) {
        for(UINT64 i=0;i<info->GetNumStoredMessagesAllowedByRetrievalFilter();++i){
            SIZE_T n=0;info->GetMessage(i,nullptr,&n);std::vector<uint8_t> bytes(n);
            auto* msg=reinterpret_cast<D3D12_MESSAGE*>(bytes.data());info->GetMessage(i,msg,&n);
            if(msg->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<msg->pDescription<<"\n";++errors;}
        }
    }
    return errors==0 && nr==Count && depth==Count && checked>=Count-6 &&
           midpointError<3.0*checked && disparity>0.1*checked ? 0:1;
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
