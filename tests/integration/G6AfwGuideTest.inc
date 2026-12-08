    // Read back the actual temporal-guide shader: test time/eye transforms,
    // depth-dependent endpoints, raster jitter, provisional fills and resets.
    if(alternating){
        pipeline::ComputePass guide;std::vector<uint8_t> code;
        check(guide.loadShader("G6AfwTemporal.dxil",code)&&guide.create(device.Get(),code,6,4,2,60),"guide shader");
        const DXGI_FORMAT formats[]={DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R32G32_FLOAT,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R32G32B32A32_FLOAT,DXGI_FORMAT_R32G32_FLOAT,DXGI_FORMAT_R8_UNORM};
        ComPtr<ID3D12Resource> textures[6];auto upload=buffer(2048);
        for(unsigned i=0;i<6;i++){
            textures[i]=pipeline::makeTexture(device.Get(),8,8,formats[i],true);
            auto h=guide.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=i*guide.increment;
            if(i<4){D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=formats[i];d.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;d.Texture2D.MipLevels=1;device->CreateShaderResourceView(textures[i].Get(),&d,h);}
            else {D3D12_UNORDERED_ACCESS_VIEW_DESC d{};d.Format=formats[i];d.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;device->CreateUnorderedAccessView(textures[i].Get(),nullptr,&d,h);}
        }
        for(unsigned test=0;test<10;test++){
            float args[60]{};std::memcpy(args,identity,64);std::memcpy(args+16,identity,64);
            args[32]=.25f;args[33]=-.375f;args[34]=-.125f;args[35]=.25f;
            uint32_t infoArgs[]={8,8,1,1};std::memcpy(args+36,infoArgs,16);args[43]=args[47]=1;args[48]=.5f;args[54]=.5f;args[59]=1;
            float mx=1.5f,my=-.5f,provenance=6,expectedX=1.75f,expectedY=-.875f;unsigned reject=0;
            if(test==1){args[24]=.5f;expectedX=1.95f;}
            if(test==2||test==3){args[38]=std::bit_cast<float>(0u);mx=.125f;my=-.0625f;expectedX=1.375f;expectedY=-1.125f;}
            if(test==3){provenance=17;args[8]=.5f;expectedX=.65f;expectedY=-.375f;reject=255;}
            if(test==4){args[39]=std::bit_cast<float>(0u);expectedX=expectedY=0;reject=255;}
            if(test==5){args[39]=std::bit_cast<float>(2u);expectedX=1.f;expectedY=-.625f;}
            if(test==7){args[38]=std::bit_cast<float>(0u);mx=.125f;my=-.0625f;provenance=25;expectedX=1.375f;expectedY=-1.125f;}
            if(test==8||test==9){if(test==9){args[38]=std::bit_cast<float>(0u);mx=.125f;my=0;}expectedX=.25f;expectedY=-.375f;reject=255;}
            if(test==6){mx=100;expectedX=.25f;expectedY=-.375f;reject=255;}
            uint8_t* bytes;upload->Map(0,nullptr,reinterpret_cast<void**>(&bytes));std::memset(bytes,0,8192);
            for(unsigned y=0;y<8;y++)for(unsigned x=0;x<8;x++){
                *reinterpret_cast<float*>(bytes+y*256+x*4)=.2f;
                auto* m=reinterpret_cast<float*>(bytes+2048+y*256+x*8);m[0]=mx;m[1]=my;
                *reinterpret_cast<float*>(bytes+4096+y*256+x*4)=test>=8?.8f:.1f;
                reinterpret_cast<float*>(bytes+6144+y*256+x*16)[3]=provenance;
            }upload->Unmap(0,nullptr);
            list=ring.acquireNext(slot,status);pipeline::StateTracker states;
            for(unsigned i=0;i<4;i++){
                states.transition(list,textures[i].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
                D3D12_TEXTURE_COPY_LOCATION dst{textures[i].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{upload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};src.PlacedFootprint={i*2048u,{formats[i],8,8,1,256}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
                states.transition(list,textures[i].Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            }
            for(unsigned i=4;i<6;i++)states.transition(list,textures[i].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            auto gpu=guide.heap->GetGPUDescriptorHandleForHeapStart();guide.bind(list,args,gpu.ptr,gpu.ptr+4*guide.increment);list->Dispatch(1,1,1);
            for(unsigned i=4;i<6;i++){
                states.uavBarrier(list,textures[i].Get());states.transition(list,textures[i].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
                D3D12_TEXTURE_COPY_LOCATION src{textures[i].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},dst{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};dst.PlacedFootprint={(i-4)*512u,{formats[i],1,1,1,256}};D3D12_BOX box{2,2,0,3,3,1};list->CopyTextureRegion(&dst,0,0,0,&src,&box);
            }
            for(auto& t:textures)states.transition(list,t.Get(),D3D12_RESOURCE_STATE_COMMON);
            check(ring.submitAndSignal(slot)&&ring.drainQueue(),"guide submit");
            readback->Map(0,nullptr,reinterpret_cast<void**>(&bytes));auto* mv=reinterpret_cast<float*>(bytes);
            std::cout<<"guide case="<<test<<" motion="<<mv[0]<<","<<mv[1]<<" reject="<<unsigned(bytes[512])<<std::endl;
            check(std::abs(mv[0]-expectedX)<.0001f&&std::abs(mv[1]-expectedY)<.0001f&&bytes[512]==reject,"guide numerical motion/rejection");readback->Unmap(0,nullptr);
        }
    }
