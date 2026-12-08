// Included inside namespace veyra::pipeline after G6AfwPass::Impl.
bool G6AfwPass::Impl::upscaleAlternating(ID3D12GraphicsCommandList* list,StateTracker& states,unsigned slot,unsigned realEye,
    const pd::CameraData& cam,pd::FrameBufferDesc& generated,bool reset,bool adjacent,glm::vec2 jitter,uint64_t render,uint64_t timestamp){
    auto native=[](const pd::TextureDesc& t){return reinterpret_cast<ID3D12Resource*>(t.native.resource.value);};
    auto shaderRead=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    uint64_t address=0;auto coverageKind=pairCoverage(false,&address);
    if(coverageKind!=2&&coverageKind!=3)address=0; // Only float4 auxiliary outputs carry provenance.
    auto* coverage=reinterpret_cast<ID3D12Resource*>(address);
    auto* generatedColor=native(generated.color);auto* generatedDepth=native(generated.depth);auto* generatedMotion=native(generated.motionVectors);
    if(!generatedColor||!generatedDepth||!generatedMotion)return false;
    for(auto* r:{generatedColor,generatedDepth,generatedMotion})states.set(r,shaderRead);
    if(coverage){states.set(coverage,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);states.transition(list,coverage,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);}
    else coverage=generatedColor;
    if(reset){afwGuideValid=false;afwRealFrame[0]=afwRealFrame[1]=0;}
    const unsigned historyEye=adjacent?1-realEye:realEye;
    const bool validHistory=afwGuideValid&&!reset&&srFrame+1==render&&
        afwRealFrame[historyEye]+(adjacent?1:2)==render;
    for(auto& previousDepth:afwPreviousDepth)states.transition(list,previousDepth.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    const bool srReset=!validHistory;
    ComPtr<ID3D12Device> device;srOutput[0]->GetDevice(IID_PPV_ARGS(&device));
    // Finish residual hole repair at native resolution BEFORE temporal guides/SR.
    auto desc=[&](ComputePass& pass,unsigned i){auto h=pass.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(i)*pass.increment;return h;};
    auto bindSrv=[&](ComputePass& pass,unsigned i,ID3D12Resource* r){D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=r->GetDesc().Format;if(d.Format==DXGI_FORMAT_R32_TYPELESS)d.Format=DXGI_FORMAT_R32_FLOAT;d.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;d.Texture2D.MipLevels=1;device->CreateShaderResourceView(r,&d,desc(pass,i));};
    auto bindUav=[&](ComputePass& pass,unsigned i,ID3D12Resource* r){makeUav(device.Get(),r,r->GetDesc().Format,desc(pass,i));};
    uint32_t fillArgs[4]={1920,1080,120,68};unsigned seedBase=(slot%2)*3;
    for(auto* r:{generatedColor,generatedDepth,generatedMotion})states.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    bindSrv(afwSeed,seedBase,generatedDepth);bindSrv(afwSeed,seedBase+1,coverage);bindUav(afwSeed,seedBase+2,afwSeeds[0].Get());
    states.transition(list,afwSeeds[0].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    afwSeed.bind(list,reinterpret_cast<float*>(fillArgs),gpuHandleOf(afwSeed,seedBase).ptr,gpuHandleOf(afwSeed,seedBase+2).ptr);list->Dispatch(15,9,1);states.uavBarrier(list,afwSeeds[0].Get());
    for(unsigned read=0;read<2;read++){bindSrv(afwNearest,read*2,afwSeeds[read].Get());bindUav(afwNearest,read*2+1,afwSeeds[1-read].Get());}
    unsigned seedRead=0;
    for(unsigned step=64;step;step/=2){
        uint32_t a[4]={120,68,step,0};states.transition(list,afwSeeds[seedRead].Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);states.transition(list,afwSeeds[1-seedRead].Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        afwNearest.bind(list,reinterpret_cast<float*>(a),gpuHandleOf(afwNearest,seedRead*2).ptr,gpuHandleOf(afwNearest,seedRead*2+1).ptr);list->Dispatch(15,9,1);states.uavBarrier(list,afwSeeds[1-seedRead].Get());seedRead=1-seedRead;
    }
    unsigned fillBase=(slot%2)*9;states.transition(list,afwSeeds[seedRead].Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    bindSrv(afwFill,fillBase,generatedColor);bindSrv(afwFill,fillBase+1,generatedDepth);bindSrv(afwFill,fillBase+2,generatedMotion);bindSrv(afwFill,fillBase+3,coverage);bindSrv(afwFill,fillBase+4,afwSeeds[seedRead].Get());
    ID3D12Resource* filled[]={afwFilledColor.Get(),afwFilledDepth.Get(),afwFilledMotion.Get(),afwFilledCoverage.Get()};
    for(unsigned i=0;i<4;i++){bindUav(afwFill,fillBase+5+i,filled[i]);states.transition(list,filled[i],D3D12_RESOURCE_STATE_UNORDERED_ACCESS);}
    afwFill.bind(list,reinterpret_cast<float*>(fillArgs),gpuHandleOf(afwFill,fillBase).ptr,gpuHandleOf(afwFill,fillBase+5).ptr);list->Dispatch(240,135,1);
    for(auto* r:filled){states.uavBarrier(list,r);states.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);}
    auto descriptor=[&](unsigned i){auto h=afwTemporal.heap->GetCPUDescriptorHandleForHeapStart();h.ptr+=SIZE_T(i)*afwTemporal.increment;return h;};
    auto srv=[&](unsigned i,ID3D12Resource* r){D3D12_SHADER_RESOURCE_VIEW_DESC d{};d.Format=r->GetDesc().Format;if(d.Format==DXGI_FORMAT_R32_TYPELESS)d.Format=DXGI_FORMAT_R32_FLOAT;d.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;d.Texture2D.MipLevels=1;device->CreateShaderResourceView(r,&d,descriptor(i));};
    auto unjitter=[&](glm::mat4 projection){projection[2][0]+=2*jitter.x/1920;projection[2][1]-=2*jitter.y/1080;return projection;};
    glm::mat4 currentVP[2],currentOutputVP[2];
    currentVP[realEye]=cam.srcViewToClipMatrix*cam.srcWorldToViewMatrix;
    currentVP[1-realEye]=cam.destViewToClipMatrix*cam.destWorldToViewMatrix;
    currentOutputVP[realEye]=unjitter(cam.srcViewToClipMatrix)*cam.srcWorldToViewMatrix;
    currentOutputVP[1-realEye]=unjitter(cam.destViewToClipMatrix)*cam.destWorldToViewMatrix;
    if(timer)timer->mark(list,diagnostics::GpuStage::Sr);
    for(unsigned eye=0;eye<2;eye++){
        const bool real=eye==realEye;
        auto* colorInput=real?color.Get():afwFilledColor.Get();
        auto* depthInput=real?depth.Get():afwFilledDepth.Get();
        auto* motionInput=real?motion.Get():afwFilledMotion.Get();
        for(auto* r:{colorInput,depthInput,motionInput})states.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        const unsigned base=(slot%2)*12+eye*6;
        srv(base,depthInput);srv(base+1,motionInput);const unsigned donorEye=real?historyEye:eye;
        srv(base+2,afwPreviousDepth[donorEye].Get());srv(base+3,afwFilledCoverage.Get());
        makeUav(device.Get(),afwMotion[eye].Get(),DXGI_FORMAT_R32G32_FLOAT,descriptor(base+4));
        makeUav(device.Get(),afwReject[eye].Get(),DXGI_FORMAT_R8_UNORM,descriptor(base+5));
        struct alignas(16) Args{glm::mat4 currentToPrevious,previousRealToPrevious;glm::vec4 jitter;glm::uvec4 info;glm::vec4 currentWorldW,previousWorldW,blend,oldZ,oldW;} args;
        static_assert(sizeof(Args)==240);
        args.currentToPrevious=glm::mat4(glm::dmat4(afwPreviousOutputVP[eye])*glm::inverse(glm::dmat4(currentVP[eye])));
        args.previousRealToPrevious=glm::mat4(glm::dmat4(afwPreviousOutputVP[eye])*glm::inverse(glm::dmat4(afwPreviousActualVP[historyEye])));
        args.jitter={jitter.x,jitter.y,afwPreviousJitter.x,afwPreviousJitter.y};args.info={1920,1080,real?1u:0u,validHistory?(adjacent?1u:2u):0u};
        const auto donorTransform=glm::transpose(glm::mat4(glm::dmat4(afwPreviousActualVP[donorEye])*glm::inverse(glm::dmat4(currentVP[eye]))));
        args.oldZ=donorTransform[2];args.oldW=donorTransform[3];
        args.currentWorldW=glm::transpose(glm::inverse(currentVP[eye]))[3];
        args.previousWorldW=glm::transpose(glm::inverse(afwPreviousActualVP[historyEye]))[3];
        const double interval=timestamp>afwRealTime[historyEye]?double(timestamp-afwRealTime[historyEye]):0;
        float fraction=interval>0&&timestamp>=afwOutputTime?float(double(timestamp-afwOutputTime)/interval):.5f;
        args.blend={std::clamp(fraction,0.f,1.f),0,0,0};
        for(auto* r:{afwMotion[eye].Get(),afwReject[eye].Get()})states.transition(list,r,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        afwTemporal.bind(list,reinterpret_cast<const float*>(&args),gpuHandleOf(afwTemporal,base).ptr,gpuHandleOf(afwTemporal,base+4).ptr);
        list->Dispatch(240,135,1);
        for(auto* r:{afwMotion[eye].Get(),afwReject[eye].Get()}){states.uavBarrier(list,r);states.transition(list,r,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);}
        Status status=Status::Ok;
        if(!sr[eye].created()){
            srParams[eye]=srCore->allocateParameters(status);if(!srParams[eye])return false;
            ngx::DlssSrBackend::CreateDesc d{};d.inputWidth=1920;d.inputHeight=1080;d.outputWidth=width;d.outputHeight=height;
            d.perfQuality=0;d.model=srModel;d.lowResolutionMotion=true;d.depthInverted=true;
            if(!sr[eye].create(*srCore,list,srParams[eye],d,status))return false;
        }
        ngx::DlssSrBackend::EvalDesc d{};d.color=colorInput;d.depth=depthInput;d.motionVectors=afwMotion[eye].Get();
        d.output=srOutput[eye].Get();d.biasCurrentColorMask=nullptr;d.reset=srReset;d.jitterOffsetX=jitter.x;d.jitterOffsetY=jitter.y;
        states.transition(list,d.output,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        if(!sr[eye].evaluate(list,srParams[eye],d,status))return false;
        states.uavBarrier(list,d.output);states.transition(list,d.output,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        for(auto* r:{afwMotion[eye].Get(),afwReject[eye].Get()})states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);
    }
    if(timer)timer->mark(list,diagnostics::GpuStage::Sr,true);
    for(auto* r:{generatedColor,generatedDepth,generatedMotion})states.transition(list,r,shaderRead);
    for(auto* r:{afwFilledColor.Get(),afwFilledDepth.Get(),afwFilledMotion.Get(),afwFilledCoverage.Get(),afwSeeds[0].Get(),afwSeeds[1].Get()})states.transition(list,r,D3D12_RESOURCE_STATE_COMMON);
    if(address)states.transition(list,coverage,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    states.transition(list,depth.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);for(auto& previousDepth:afwPreviousDepth)states.transition(list,previousDepth.Get(),D3D12_RESOURCE_STATE_COMMON);states.transition(list,afwPreviousDepth[realEye].Get(),D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(afwPreviousDepth[realEye].Get(),depth.Get());states.transition(list,afwPreviousDepth[realEye].Get(),D3D12_RESOURCE_STATE_COMMON);
    afwPreviousActualVP[realEye]=currentVP[realEye];afwRealFrame[realEye]=render;afwRealTime[realEye]=timestamp;afwRealJitter[realEye]=jitter;afwOutputTime=timestamp;for(unsigned eye=0;eye<2;eye++)afwPreviousOutputVP[eye]=currentOutputVP[eye];
    afwPreviousJitter=jitter;afwGuideValid=true;srPendingFrame=render;srPendingDebug=0;
    if(evaluations<4||evaluations%60==0)log::info("afw-pre-dlss",std::format("order=other-eye->bounded-history-holes->L0->spatial-fill->DLSS native=1920x1080 output={}x{} left={} right={} realEye={} render={} reset={} adjacent={} coverage={} L0=2D L1=disabled mesh=disabled BiasCurrent=none historyPersonMask=source-frame+current-interior repairMotion=matched cars=retained",width,height,sr[0].evaluateCount(),sr[1].evaluateCount(),realEye,render,srReset,adjacent,coverageKind));
    return true;
}
