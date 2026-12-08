#include "veyra/pipeline/EnvironmentPreview.h"
// Replay physical capture bytes and the exact camera packets on a loopback
// channel. The capture and graph are the same production entry points as live.
#include "veyra/pipeline/G6CameraProtocol.h"
#include "veyra/pipeline/G6CameraChannel.h"
using Microsoft::WRL::ComPtr;
static int surfaceGraphReplay(const std::filesystem::path& clip,bool mono){
    auto fail=[](const char* what){throw std::runtime_error(what);};
    auto output=std::filesystem::path(std::getenv("PDAFW_AB_OUTPUT"));
    bool inspect=std::getenv("PDAFW_AB_INSPECT")!=nullptr;
    bool counters=inspect||std::getenv("PDDIBR_AB_COUNTERS")!=nullptr;
    winrt::init_apartment();gfx::D3D12DeviceContext ctx;gfx::CommandSlotRing ring;Status st{};
    gfx::DeviceContextDesc dd{};dd.enableDebugLayer=inspect;
    if(!ctx.initialize(dd,st)||!ring.initialize(ctx.device(),ctx.directQueue(),ctx.fence(),ctx.fenceEvent(),1,st))fail("GPU initialization");
    ngx::NgxCoreCache cachedCore; pipeline::EnhanceGraph graph(ctx,ring,&cachedCore);pipeline::EnhanceGraphDesc gd{};
    gd.sourceWidth=gd.workWidth=W;gd.sourceHeight=gd.workHeight=H;gd.nrWidth=gd.flowWidth=960;gd.nrHeight=gd.flowHeight=540;
    gd.captureBitDepth=8;gd.packedInput=1;gd.enableSr=gd.enableNr=gd.enableFg=false;gd.runtimeAbsPath=std::getenv("VEYRA_TEST_NGX_RUNTIME")?std::filesystem::path(std::getenv("VEYRA_TEST_NGX_RUNTIME")).wstring():runtime::localRuntimeDirectory().wstring();
    if(!graph.initialize(gd)||!graph.createViews())fail("replay graph initialization");
    engine::StereoSettings settings{1,7,40,50};settings.cameraAddress="127.0.0.1";settings.cameraPort=unsigned(std::stoul(std::getenv("PDAFW_AB_PORT")));
    settings.cameraEnabled=true;settings.afwHighQuality=true;settings.afwClearBeforeWarp=true;settings.afwMode=mono?5:4;
    settings.physicalParameters=true;settings.eyeSeparationMm=64;settings.convergenceMm=3000;settings.monoMeasure=mono&&counters;
    graph.setStereo(settings);
    if(std::getenv("PDDIBR_AB_DUAL")){
        graph.setNativeDlss({true,1});
    }

    pipeline::g6::Capture capture,prime;
    ComPtr<ID3D12Resource> maskRead;
    if(inspect&&!mono){
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_READBACK;D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=W*H;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        winrt::check_hresult(ctx.device()->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&maskRead)));
    }
    std::vector<uint8_t> raw(size_t(W)*H*3);
    std::ofstream csv(output/"graph.csv");csv<<"index,render,eye,ms,missing,backup,history\n";
    const bool toggle=std::getenv("PDDIBR_AB_STEREO_TOGGLE")!=nullptr;
    unsigned monoEvaluations=0;
    for(int frame=-1;;frame++){
        if(toggle&&(frame==5||frame==15||frame==20)){
            settings.output=frame==15?1:0;
            graph.setStereo(settings);
        }
        if(!mono && std::getenv("PDAFW_AB_SWITCH_COMBINED") && (frame==8 || frame==24)){
            settings.afwMode=frame==8?engine::AlternateEyeFirstMode:4;
            graph.setStereo(settings);
        }
        int index=std::max(0,frame);
        auto filename=clip/(std::to_string(index)+".bgr");
        if(!std::filesystem::exists(filename)){if(index<2)fail("short replay");break;}
        std::ifstream data(filename,std::ios::binary);if(!data.read((char*)raw.data(),raw.size()))fail("truncated replay");
        auto tag=pipeline::g6::readTag(raw.data(),W*3,W,H,true);if(!tag)fail("RGB capture tag");
        auto pair=(frame<0?prime:capture).push(tag,int64_t(index+1)*333333,ctx.device(),[&](AVFrame& f){
            pipeline::selectCaptureUploadTarget(f);
            for(unsigned y=0;y<H;y++)memcpy(f.data[0]+y*f.linesize[0],raw.data()+size_t(y)*W*3,W*3);
            f.color_range=AVCOL_RANGE_JPEG;f.color_trc=AVCOL_TRC_IEC61966_2_1;f.colorspace=AVCOL_SPC_RGB;f.color_primaries=AVCOL_PRI_BT709;return true;
        },AV_PIX_FMT_BGR24);if(!pair)fail("capture pairing");
        g6a_frame fact{};std::ifstream cf(clip/(std::to_string(index)+".cam"),std::ios::binary);
        if(!cf.read((char*)&fact,sizeof(fact))||!pipeline::g6::validCameraFrame(fact))fail("camera record");
        if(frame>=0){
            {std::ofstream request(output/"want");request<<index;}
            bool ready=false;for(int t=0;t<400&&!ready;t++){int sent=-1;std::ifstream(output/"ack")>>sent;ready=sent==index;if(!ready)Sleep(5);}
            if(!ready)fail("replay camera handshake");Sleep(12);
        }
        if(std::getenv("PDDIBR_AB_PREVIEW"))pipeline::environmentPreviewEnabled.store(frame>=4&&frame<=10);
        pipeline::EnhanceGraph::FrameOutputs out;auto before=ring.submitCount();
        if(!graph.process(pair->color.get(),(frame+2)*1000./30,frame<=0,out,frame+2)||!ctx.waitForFenceValue(out.videoFenceValue))fail("graph processing");
        if(inspect){ComPtr<ID3D12InfoQueue> q;ctx.device()->QueryInterface(IID_PPV_ARGS(&q));for(UINT64 j=0;q&&j<q->GetNumStoredMessages();++j){SIZE_T n=0;q->GetMessage(j,nullptr,&n);std::vector<uint8_t> msg(n);auto* m=reinterpret_cast<D3D12_MESSAGE*>(msg.data());q->GetMessage(j,m,&n);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<"frame="<<frame<<" "<<m->pDescription<<std::endl;fail("frame validation");}}}if(frame<0)continue;
        if(toggle&&!settings.output){
            auto extents=graph.nativeDlssExtents();
            auto count=graph.nativeDlssEvaluations();
            if(graph.packedStereo(out.videoSlot)||extents!=std::array<uint32_t,4>{1920,1080,3840,2160}||
                count<=monoEvaluations)fail("single-view DLSS missing after stereo off");
            monoEvaluations=count;
            std::cout<<"stereo off render="<<index<<" monoEval="<<count<<" 1920x1080 -> 3840x2160"<<std::endl;
        }else if(!graph.packedStereo(out.videoSlot))fail("source camera did not reach stereo graph");
        if(ring.submitCount()!=before+1)fail("unexpected extra graph command lists");
        // Reacquiring the single completed slot collects this exact graph
        // list's GPU start/end timestamps; all measurement copies follow it.
        auto* cl=ring.acquire(0,st);if(!cl||ring.gpuCommandTimesMs().empty())fail("missing GPU command time");
        double ms=ring.gpuCommandTimesMs().back();uint64_t missing=0,backup=0,hits=0;auto render=g6a_u64(fact.camera+G6A_RENDER);
        if(inspect&&!mono){
            using Query=uint64_t(__stdcall*)(uint64_t);
            auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"PDAFWPlugin.dll"),"GetVeyraHistoryCoverage"));
            auto* tex=query?reinterpret_cast<ID3D12Resource*>(query(render)):nullptr;if(!tex)fail("frame-matched coverage missing");
            D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={tex,0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};cl->ResourceBarrier(1,&b);
            D3D12_TEXTURE_COPY_LOCATION src{tex,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},dst{maskRead.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
            dst.PlacedFootprint={0,{DXGI_FORMAT_R8_UINT,W,H,1,W}};cl->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            std::swap(b.Transition.StateBefore,b.Transition.StateAfter);cl->ResourceBarrier(1,&b);
            if(!ring.submitAndSignal(0)||!ctx.waitForFenceValue(ring.lastSignaledValue()))fail("coverage readback failed");
            uint8_t* bytes=nullptr;winrt::check_hresult(maskRead->Map(0,nullptr,(void**)&bytes));
            for(unsigned i=0;i<W*H;i++){missing+=bytes[i]==0;backup+=bytes[i]==3;hits+=bytes[i]==5;}
            if(index%10==0){std::ofstream f(output/(std::to_string(index)+".pgm"),std::ios::binary);f<<"P5\n"<<W<<" "<<H<<"\n255\n";f.write((char*)bytes,W*H);}
            maskRead->Unmap(0,nullptr);
        }else if(!ring.discardRecording())fail("discard empty inspection list");
        csv<<index<<","<<render<<","<<fact.camera[G6A_EYE]<<","<<ms<<","<<missing<<","<<backup<<","<<hits<<"\n";
        if(inspect&&index%10==0){
            sink::RgbaImage image;if(!sink::readRgba8(ctx,ring,graph.videoFrameResource(out.videoSlot),image)||
                !sink::saveImage((output/(std::to_string(index)+".png")).wstring(),image,false,sink::ImageAlpha::Opaque))fail("image export");
        }
        if(toggle&&index==23)break;
        if(std::getenv("PDDIBR_AB_PREVIEW")&&index==14)break;
        if(counters&&mono)Sleep(505); // Product measurement export is rate limited. Outside all GPU intervals.
    }
    graph.shutdown();capture.reset();prime.reset();ring.shutdown();
    ComPtr<ID3D12InfoQueue> info;ctx.device()->QueryInterface(IID_PPV_ARGS(&info));if(info)for(UINT64 i=0;i<info->GetNumStoredMessages();i++){
        SIZE_T size=0;info->GetMessage(i,nullptr,&size);std::vector<uint8_t> data(size);auto* msg=(D3D12_MESSAGE*)data.data();info->GetMessage(i,msg,&size);
        if(msg->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<msg->pDescription<<"\n";fail("replay GPU validation");}
    }
    return 0;
}
