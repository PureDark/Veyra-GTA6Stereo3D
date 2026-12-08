    if(alternating){
        pipeline::ComputePass fill;std::vector<uint8_t> code;
        check(fill.loadShader("G6AfwHoleFill.dxil",code)&&fill.create(device.Get(),code,9,5,4,4),"fill shader");
        const DXGI_FORMAT fmt[]={DXGI_FORMAT_R32G32B32A32_FLOAT,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R32G32_FLOAT,DXGI_FORMAT_R32G32B32A32_FLOAT,DXGI_FORMAT_R32G32_UINT,
            DXGI_FORMAT_R32G32B32A32_FLOAT,DXGI_FORMAT_R32_FLOAT,DXGI_FORMAT_R32G32_FLOAT,DXGI_FORMAT_R32G32B32A32_FLOAT};
        ComPtr<ID3D12Resource> tex[9];auto upload=buffer(2560);
        for(unsigned i=0;i<9;i++){
            tex[i]=pipeline::makeTexture(device.Get(),8,8,fmt[i],true);
            auto h=fill.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=i*fill.increment;
            if(i<5){D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=fmt[i];d.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;d.Texture2D.MipLevels=1;device->CreateShaderResourceView(tex[i].Get(),&d,h);}
            else{D3D12_UNORDERED_ACCESS_VIEW_DESC d{};d.Format=fmt[i];d.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;device->CreateUnorderedAccessView(tex[i].Get(),nullptr,&d,h);}
        }
        uint8_t* bytes;upload->Map(0,nullptr,reinterpret_cast<void**>(&bytes));std::memset(bytes,0,10240);
        float c[]={.3f,.4f,.5f,1},m[]={.1f,-.05f},a[]={.2f,.1f,-.05f,9};
        std::memcpy(bytes+2*256+3*16,c,16);*reinterpret_cast<float*>(bytes+2048+2*256+3*4)=.2f;
        std::memcpy(bytes+4096+2*256+3*8,m,8);std::memcpy(bytes+6144+2*256+3*16,a,16);upload->Unmap(0,nullptr);
        list=ring.acquireNext(slot,status);pipeline::StateTracker states;
        for(unsigned i=0;i<5;i++){
            states.transition(list,tex[i].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            D3D12_TEXTURE_COPY_LOCATION dst{tex[i].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},src{upload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};src.PlacedFootprint={i*2048u,{fmt[i],8,8,1,256}};list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            states.transition(list,tex[i].Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        }
        for(unsigned i=5;i<9;i++)states.transition(list,tex[i].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        uint32_t args[]={8,8,1,1};auto gpu=fill.heap->GetGPUDescriptorHandleForHeapStart();fill.bind(list,reinterpret_cast<float*>(args),gpu.ptr,gpu.ptr+5*fill.increment);list->Dispatch(1,1,1);
        for(unsigned i=5;i<9;i++){
            states.uavBarrier(list,tex[i].Get());states.transition(list,tex[i].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION src{tex[i].Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},dst{readback.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};dst.PlacedFootprint={(i-5)*512u,{fmt[i],1,1,1,256}};D3D12_BOX box{2,2,0,3,3,1};list->CopyTextureRegion(&dst,0,0,0,&src,&box);
        }
        check(ring.submitAndSignal(slot)&&ring.drainQueue(),"fill submit");readback->Map(0,nullptr,reinterpret_cast<void**>(&bytes));
        auto* rgb=reinterpret_cast<float*>(bytes);auto z=*reinterpret_cast<float*>(bytes+512);auto* mv=reinterpret_cast<float*>(bytes+1024);auto* aux=reinterpret_cast<float*>(bytes+1536);
        check(std::abs(rgb[0]-.3f)<1e-6&&std::abs(z-.2f)<1e-6,"fill color/depth donor mismatch");
        check(std::abs(mv[0]-.1f)<1e-6&&std::abs(mv[1]+.05f)<1e-6&&aux[3]==25,"fill added spatial donor offset to local velocity");
        readback->Unmap(0,nullptr);std::cout<<"PASS fill matched color/depth, local donor velocity and repaired provenance\n";
    }
