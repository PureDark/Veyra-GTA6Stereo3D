// Deterministic matched input and reference image for the HQ AFW entry point.
// Reference/reductions and readback run after the end timestamp.
{
    constexpr unsigned W=3840,H=2160,NW=1920,NH=1080;
    D3D12_QUERY_HEAP_DESC qd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2,0};ComPtr<ID3D12QueryHeap> times;
    winrt::check_hresult(device->CreateQueryHeap(&qd,IID_PPV_ARGS(&times)));UINT64 hz=0;winrt::check_hresult(queue->GetTimestampFrequency(&hz));
    auto rb=readDesc;rb.Width=UINT64(W)*H*5+512;ComPtr<ID3D12Resource> results;
    winrt::check_hresult(device->CreateCommittedResource(&readHeap,D3D12_HEAP_FLAG_NONE,&rb,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&results)));
    auto transfer=[&](ID3D12GraphicsCommandList* cl,ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
        D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;b.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};cl->ResourceBarrier(1,&b);
    };
    const char* dest=std::getenv("PDAFW_AB_OUTPUT");check(dest,"PDAFW_AB_OUTPUT is required");
    std::filesystem::path dir=dest;std::filesystem::create_directories(dir);
    std::ofstream csv(dir/"frames.csv");csv<<"frame,gpu_ms,coverage0,backup,background_hits,good_fill,wrong_fill,known_background_holes,mae_fill,input_hash\n";
    uint32_t* pixels;float *zs,*vs,*mask;
    winrt::check_hresult(colorUpload->Map(0,nullptr,reinterpret_cast<void**>(&pixels)));
    winrt::check_hresult(depthUpload->Map(0,nullptr,reinterpret_cast<void**>(&zs)));
    winrt::check_hresult(motionUpload->Map(0,nullptr,reinterpret_cast<void**>(&vs)));
    winrt::check_hresult(uiUpload->Map(0,nullptr,reinterpret_cast<void**>(&mask)));
    auto* gpuPixels=pixels;auto* gpuZ=zs;auto* gpuV=vs;auto* gpuMask=mask;
    std::vector<uint32_t> cpuPixels(W*H);
    std::vector<float> cpuZ(nativePixels),cpuV(nativePixels*2),cpuMask(nativePixels+nativePixels/8+2);
    pixels=cpuPixels.data();zs=cpuZ.data();vs=cpuV.data();mask=cpuMask.data();
    std::fill_n(mask,nativePixels,0.f);
    auto eyeX=[](unsigned i,unsigned eye){return float(i)*.008f+(eye?.12f:-.12f);};
    auto eyeZ=[](unsigned i){return float(i)*.027f;};
    auto objectX=[](unsigned i){return -.5f+.016f*float(i);};
    auto sample=[&](float u,float v,unsigned i,unsigned eye,bool* fg=nullptr){
        float ex=eyeX(i,eye),ez=eyeZ(i);
        float x=(u*2-1),y=(1-v*2)*.5625f;
        float ox=ex+x*(2.8f-ez)-objectX(i),oy=y*(2.8f-ez);
        bool front=i>=12&&std::abs(ox)<.42f&&std::abs(oy)<.7f;
        if(fg)*fg=front;
        if(front)return uint32_t(0xff2020da);
        float wx=ex+x*(8-ez),wy=y*(8-ez);
        int check=(int(std::floor(wx*2))^int(std::floor(wy*2)))&1;
        unsigned r=check?85:126,g=check?135:170,b=check?102:135;
        return uint32_t(0xff000000|(b<<16)|(g<<8)|r);
    };
    std::vector<double> elapsed;
    for(unsigned i=0;i<60;i++){
        const unsigned eye=i&1,other=1-eye,id=3200+i;
        f.tag[2]=f.camera[4]=id;f.tag[4]=f.camera[5]=id;
        g6a_put64(f.tag+18,id);g6a_put64(f.camera+G6A_RENDER,id);g6a_put64(f.camera+G6A_PREVIOUS_RENDER,id-1);
        f.tag[24]=f.camera[G6A_EYE]=eye;f.tag[25]=f.camera[G6A_PREVIOUS_EYE]=other;
        f.tag[28]=f.camera[G6A_STATUS]=1;f.tag[13]=f.camera[G6A_MOTION]=2;f.camera[G6A_MOTION_HISTORY]=G6A_MOTION_ADJACENT;
        for(unsigned e=0;e<2;e++){
            unsigned off=e?G6A_RIGHT_VIEW:G6A_LEFT_VIEW;
            memcpy(f.camera+off,identity,64);memcpy(f.camera+off+16,projection,64);
            f.camera[off+12]=std::bit_cast<uint32_t>(-eyeX(i,e));f.camera[off+14]=std::bit_cast<uint32_t>(eyeZ(i));
        }
        memcpy(f.camera+16,f.camera+(eye?G6A_RIGHT_VIEW:G6A_LEFT_VIEW),128);memcpy(f.camera+48,identity,64);
        f.camera[60]=std::bit_cast<uint32_t>(eyeX(i,eye));f.camera[62]=std::bit_cast<uint32_t>(-eyeZ(i));
        f.camera[127]=g6a_crc(f.camera,508);f.tag[23]=f.camera[G6A_CRC]=g6a_crc(f.camera,1020);f.tag[31]=g6a_crc(f.tag,124);
        check(pipeline::g6::validCameraFrame(f),"A/B camera packet validation");
        uint64_t inputHash=1469598103934665603ull;
        auto hash=[&](const void* data,size_t bytes){ // Deterministic per-frame input fingerprint.
            auto v=static_cast<const uint8_t*>(data);for(size_t n=0;n<bytes;n++){inputHash^=v[n];inputHash*=1099511628211ull;}
        };
        for(unsigned y=0;y<H;y++)for(unsigned x=0;x<W;x++)pixels[y*W+x]=sample((x+.5f)/W,(y+.5f)/H,i,eye);
        for(unsigned y=0;y<NH;y++)for(unsigned bx=0;bx<NW;bx+=8){
            unsigned vehicle=0;
            for(unsigned j=0;j<8;j++){
                unsigned x=bx+j,at=y*NW+x;float u=(x+.5f)/NW,v=(y+.5f)/NH;bool fg;
                sample(u,v,i,eye,&fg);if(fg)vehicle|=1u<<j;
                float distance=(fg?2.8f:8.f)-eyeZ(i);zs[at]=.1f/distance;
                unsigned prev=i?i-1:0;float prevDist=(fg?2.8f:8.f)-eyeZ(prev);
                float worldX=eyeX(i,eye)+(2*u-1)*distance;
                if(fg)worldX+=objectX(prev)-objectX(i);
                vs[at*2]=i?(.5f+(worldX-eyeX(prev,other))/(2*prevDist))-u:0;
                vs[at*2+1]=i?(.5f+(v-.5f)*distance/prevDist)-v:0;
            }
            mask[nativePixels+(y*NW+bx)/8]=1.f+(vehicle+1)/512.f;
        }
        mask[nativePixels+nativePixels/8]=float(f.camera[G6A_CRC]&65535);mask[nativePixels+nativePixels/8+1]=float(f.camera[G6A_CRC]>>16);
        hash(f.camera,sizeof(f.camera));hash(pixels,W*H*4);hash(zs,NW*NH*4);hash(vs,NW*NH*8);hash(mask,(nativePixels+nativePixels/8+2)*4);
        memcpy(gpuPixels,pixels,W*H*4);memcpy(gpuZ,zs,nativePixels*4);memcpy(gpuV,vs,nativePixels*8);memcpy(gpuMask,mask,cpuMask.size()*4);
        list=ring.acquireNext(slot,status);pipeline::StateTracker states;
        for(auto pair:{std::pair{depth.Get(),depthUpload.Get()},std::pair{motion.Get(),motionUpload.Get()},std::pair{ui.Get(),uiUpload.Get()}}){
            states.transition(list,pair.first,D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(pair.first,pair.second);
            states.transition(list,pair.first,D3D12_RESOURCE_STATE_COMMON);
        }
        states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION dst{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{colorUpload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        src.PlacedFootprint={0,{format,W,H,1,W*4}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        pipeline::G6AfwOptions opt{};opt.highQuality=true;opt.clearBeforeWarp=true;pipeline::PdAfwObservation obs{};
        list->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);
        check(afw.record(list,states,fence.Get(),ring.lastSignaledValue()+1,target.Get(),f,4,1,false,true,i==0,opt,0,nullptr,&obs),"matched HQ AFW record");
        list->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);check(obs.coverageKind==3&&obs.coverage,"final coverage");
        list->ResolveQueryData(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,results.Get(),0);
        auto readTex=[&](ID3D12Resource* tex,D3D12_RESOURCE_STATES initial,DXGI_FORMAT fmt,UINT64 offset,UINT pitch){
            transfer(list,tex,initial,D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION dst{results.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},src{tex,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            dst.PlacedFootprint={offset,{fmt,W,H,1,pitch}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            transfer(list,tex,D3D12_RESOURCE_STATE_COPY_SOURCE,initial);
        };
        readTex(obs.coverage,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,DXGI_FORMAT_R8_UINT,512,W);
        readTex(obs.reconstructed,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,format,512+W*H,W*4);
        check(ring.submitAndSignal(slot),"A/B submit");afw.submitted();check(ring.drainQueue(),"A/B completion");
        uint8_t* data;winrt::check_hresult(results->Map(0,nullptr,reinterpret_cast<void**>(&data)));
        auto ticks=reinterpret_cast<UINT64*>(data);double ms=1000.*(ticks[1]-ticks[0])/hz;
        auto cov=data+512;auto out=reinterpret_cast<uint32_t*>(cov+W*H);
        uint64_t holes=0,backup=0,hits=0,good=0,wrong=0,bgHoles=0,errors=0;
        for(unsigned y=0;y<H;y++)for(unsigned x=0;x<W;x++){
            unsigned at=y*W+x;uint8_t kind=cov[at];holes+=kind==0;backup+=kind==3;
            if(kind!=5&&kind!=0&&kind!=3)continue;
            float u=(x+.5f)/W,v=(y+.5f)/H;bool fg;uint32_t ref=sample(u,v,i,other,&fg);
            float worldX=eyeX(i,other)+(u*2-1)*(8-eyeZ(i)),worldY=(1-v*2)*.5625f*(8-eyeZ(i));
            bool previouslySeen=std::abs(worldX-eyeX(0,0))<7.95f && std::abs(worldY)<4.45f;
            if(kind!=5){bgHoles+=!fg&&previouslySeen;continue;}
            int err=0;for(unsigned shift:{0,8,16})err+=std::abs(int((out[at]>>shift)&255)-int((ref>>shift)&255));
            hits++;errors+=err;good+=!fg&&err<=48;wrong+=fg;
        }
        if(i==40){std::ofstream ppm(dir/"reconstructed.ppm",std::ios::binary);ppm<<"P6\n"<<W<<" "<<H<<"\n255\n";
            for(unsigned j=0;j<W*H;j++)ppm.write(reinterpret_cast<const char*>(&out[j]),3);
            std::ofstream maskFile(dir/"coverage.pgm",std::ios::binary);maskFile<<"P5\n"<<W<<" "<<H<<"\n255\n";maskFile.write(reinterpret_cast<const char*>(cov),W*H);}
        results->Unmap(0,nullptr);csv<<i<<","<<ms<<","<<holes<<","<<backup<<","<<hits<<","<<good<<","<<wrong<<","<<bgHoles<<","<<(hits?double(errors)/(hits*3):0)<<","<<inputHash<<"\n";
    }
    for(UINT64 i=0;i<info->GetNumStoredMessages();i++){SIZE_T bytes=0;info->GetMessage(i,nullptr,&bytes);std::vector<uint8_t> data(bytes);auto* msg=reinterpret_cast<D3D12_MESSAGE*>(data.data());info->GetMessage(i,msg,&bytes);if(msg->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<msg->pDescription<<"\n";check(false,"D3D12 validation");}}
    return 0;
}
