    if(alternating){
        D3D12_QUERY_HEAP_DESC qd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2,0};ComPtr<ID3D12QueryHeap> times;
        winrt::check_hresult(device->CreateQueryHeap(&qd,IID_PPV_ARGS(&times)));UINT64 hz;queue->GetTimestampFrequency(&hz);
        float oldEyeX[2]{};float previousX=0,previousJitterX=0,previousJitterY=0;float previousView[16],previousProjection[16];
        std::memcpy(previousView,identity,64);std::memcpy(previousProjection,projection,64);
        engine::StereoSettings settings;settings.cameraEnabled=true;settings.afwMode=engine::AlternateEyeFirstMode;settings.monoStatic=false;
        for(unsigned frame=0;frame<8;frame++){
            unsigned eye=frame&1,id=2000+frame;float commonX=frame*.02f;
            float jitterX=frame&1?.25f:-.25f,jitterY=frame%3?.125f:-.375f;
            float jx=-jitterX/960,jy=jitterY/540;
            float views[2][16],projections[2][16];
            for(unsigned e=0;e<2;e++){
                std::memcpy(views[e],identity,64);views[e][12]=-(commonX+(e?.15f:-.15f));
                std::memcpy(projections[e],projection,64);projections[e][8]=jx;projections[e][9]=jy;
                std::memcpy(f.camera+(e?G6A_RIGHT_VIEW:G6A_LEFT_VIEW),views[e],64);
                std::memcpy(f.camera+(e?G6A_RIGHT_VIEW:G6A_LEFT_VIEW)+16,projections[e],64);
            }
            float cameraX=commonX+(eye?.15f:-.15f);
            f.tag[2]=f.camera[4]=id;f.tag[4]=f.camera[5]=id;
            g6a_put64(f.tag+18,id);g6a_put64(f.camera+G6A_RENDER,id);g6a_put64(f.camera+G6A_PREVIOUS_RENDER,id-1);
            g6a_put64(f.tag+6,1000000+frame*33333);g6a_put64(f.camera+12,1000000+frame*33333);
            f.tag[24]=f.camera[G6A_EYE]=eye;f.tag[28]=f.camera[G6A_STATUS]=1;f.tag[13]=f.camera[G6A_MOTION]=1;
            f.camera[G6A_MOTION_HISTORY]=sameEye?G6A_MOTION_SAME_EYE_COMPOSED:G6A_MOTION_ADJACENT;f.camera[2]|=2;if(rawAdjacent)f.camera[2]|=G6A_RASTER_MOTION;f.tag[3]=f.camera[2];
            std::memcpy(f.camera+16,views[eye],64);std::memcpy(f.camera+32,projections[eye],64);
            float inverse[16];std::memcpy(inverse,identity,64);inverse[12]=cameraX;std::memcpy(f.camera+48,inverse,64);
            std::memcpy(f.camera+64,previousView,64);std::memcpy(f.camera+80,previousProjection,64);
            f.camera[112]=std::bit_cast<uint32_t>(jx);f.camera[113]=std::bit_cast<uint32_t>(jy);
            f.camera[114]=std::bit_cast<uint32_t>(-previousJitterX/960);f.camera[115]=std::bit_cast<uint32_t>(previousJitterY/540);
            f.camera[127]=g6a_crc(f.camera,508);f.tag[23]=f.camera[255]=g6a_crc(f.camera,1020);f.tag[31]=g6a_crc(f.tag,124);
            check(pipeline::g6::validCameraFrame(f),"valid alternating fixture");
            float* z;depthUpload->Map(0,nullptr,reinterpret_cast<void**>(&z));std::fill_n(z,nativePixels,.01f);depthUpload->Unmap(0,nullptr);
            motionUpload->Map(0,nullptr,reinterpret_cast<void**>(&z));for(unsigned i=0;i<nativePixels;i++){z[2*i]=frame?(cameraX-(sameEye?oldEyeX[eye]:previousX))*96:0;z[2*i+1]=0;if(rawAdjacent&&frame){z[2*i]+=previousJitterX-jitterX;z[2*i+1]=previousJitterY-jitterY;}}motionUpload->Unmap(0,nullptr);
            uiUpload->Map(0,nullptr,reinterpret_cast<void**>(&z));std::fill_n(z,nativePixels,0.f);std::fill_n(z+nativePixels,nativePixels/8,1.f+1.f/512);
            z[nativePixels+nativePixels/8]=float(f.camera[G6A_CRC]&65535);z[nativePixels+nativePixels/8+1]=float(f.camera[G6A_CRC]>>16);uiUpload->Unmap(0,nullptr);
            uint16_t* colors;colorUpload->Map(0,nullptr,reinterpret_cast<void**>(&colors));
            for(unsigned y=0;y<1080;y++)for(unsigned x=0;x<1920;x++){
                auto* px=colors+4*(y*1920+x);float r=(x+.5f-jitterX)/1920+cameraX/20;
                // A moving shadow crosses the same visible receiver in both eyes.
                // Only its illumination changes; its motion and depth stay geometric.
                if(shadowProbe){
                    const float edge=(frame&1)?.62f:.38f;
                    const float visibility=std::clamp((r-edge)*32.f+.5f,0.f,1.f);
                    r*=.2f+.8f*visibility;
                }
                px[0]=DirectX::PackedVector::XMConvertFloatToHalf(std::clamp(r,0.f,1.f));px[1]=0x3400;px[2]=0x3800;px[3]=0x3c00;
            }colorUpload->Unmap(0,nullptr);
            list=ring.acquireNext(slot,status);pipeline::StateTracker states;
            for(auto pair:{std::pair{depth.Get(),depthUpload.Get()},std::pair{motion.Get(),motionUpload.Get()},std::pair{ui.Get(),uiUpload.Get()}}){states.transition(list,pair.first,D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(pair.first,pair.second);states.transition(list,pair.first,D3D12_RESOURCE_STATE_COMMON);}
            states.transition(list,nativeColor.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{nativeColor.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{colorUpload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};src.PlacedFootprint={0,{DXGI_FORMAT_R16G16B16A16_FLOAT,1920,1080,1,15360}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            list->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);
            pipeline::PdAfwObservation observation;
            bool recorded=afw.record(list,states,fence.Get(),ring.lastSignaledValue()+1,target.Get(),f,settings.afwMode,1,frame==7,false,frame==0,{},slot,&settings,&observation);
            if(!recorded){
                std::cerr<<"AFW record failed; device reason="<<unsigned(device->GetDeviceRemovedReason())<<std::endl;
                for(UINT64 i=0;i<info->GetNumStoredMessages();i++){SIZE_T bytes=0;info->GetMessage(i,nullptr,&bytes);std::vector<uint8_t> data(bytes);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());info->GetMessage(i,m,&bytes);std::cerr<<m->pDescription<<std::endl;}
                list->Close();afw.cancel();check(false,"alternating AFW+DLSS record");
            }
            {
                check(observation.dual&&observation.realEye==2&&observation.coverageKind==5,"common stereo observation");
                check(observation.borrowedCombinedRead==false,"guide resource ownership");
                for(unsigned e=0;e<2;++e){check(observation.eyeDepth[e]&&observation.eyeMotion[e]&&observation.eyeReject[e],"per-eye guidance available");
                    check(observation.eyeDepth[e]->GetDesc().Width==1920&&observation.eyeMotion[e]->GetDesc().Format==DXGI_FORMAT_R32G32_FLOAT,"native guide dimensions and units");}
                check(observation.eyeDepth[0]!=observation.eyeDepth[1]&&observation.eyeMotion[0]!=observation.eyeMotion[1],"independent per-eye guides");
            }
            list->EndQuery(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);list->ResolveQueryData(times.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,readback.Get(),1024);
            states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);D3D12_TEXTURE_COPY_LOCATION output{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            for(unsigned e=0;e<2;e++){D3D12_TEXTURE_COPY_LOCATION read{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};read.PlacedFootprint={e*512u,{format,1,1,1,256}};unsigned x=960+e*1920;D3D12_BOX box{x,1080,0,x+1,1081,1};list->CopyTextureRegion(&read,0,0,0,&output,&box);}
            states.transition(list,target.Get(),D3D12_RESOURCE_STATE_COMMON);check(ring.submitAndSignal(slot),"AFW SR submit");afw.submitted();check(ring.drainQueue(),"AFW SR drain");
            uint32_t* result;D3D12_RANGE range{0,1040};readback->Map(0,&range,reinterpret_cast<void**>(&result));int left=red(result[0]),right=red(result[128]);auto* ticks=reinterpret_cast<uint64_t*>(result+256);
            std::cout<<"AFW frame="<<frame<<" realEye="<<eye<<" jitter="<<jitterX<<","<<jitterY<<" left="<<left<<" right="<<right<<" GPUms="<<double(ticks[1]-ticks[0])*1000/hz<<std::endl;
            if(shadowProbe && frame>=2){
                const bool shadowed=(frame&1)!=0;
                check(shadowed?(left<145&&right<145):(left>165&&right>165),"both eyes follow current-frame shadow on a visible receiver");
            }else if(!shadowProbe && frame>0){check(left>180&&left<200&&right>180&&right<200,"AFW native color encoded once");check(frame==7?left>=right:right>=left,"alternating eyes preserve stereo ordering/swap");}
            readback->Unmap(0,nullptr);oldEyeX[eye]=cameraX;previousX=cameraX;previousJitterX=jitterX;previousJitterY=jitterY;std::memcpy(previousView,views[eye],64);std::memcpy(previousProjection,projections[eye],64);
        }
        for(UINT64 i=0;i<info->GetNumStoredMessages();i++){SIZE_T bytes=0;info->GetMessage(i,nullptr,&bytes);std::vector<uint8_t> data(bytes);auto* m=reinterpret_cast<D3D12_MESSAGE*>(data.data());info->GetMessage(i,m,&bytes);if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<"\n";check(false,"AFW dual SR D3D12 validation");}}
        std::cout<<"PASS native alternating-eye AFW, hole fill before dual NGX, jitter, motion, eye ordering and swap\n";return 0;
    }
