#include "veyra/pipeline/SharpenPass.h"
#include "reshade/reshade_api.hpp"
#include <atomic>
#include <bit>
#include <fstream>
#include <chrono>
#include <thread>
namespace veyra::pipeline {
struct SharpenPass::Runtime {
    HMODULE module=nullptr;
    void* host=nullptr;
    reshade::api::effect_runtime* api=nullptr;
    void* (*create)(ID3D12Device*,ID3D12CommandQueue*,ID3D12Resource*,const wchar_t*,reshade::api::effect_runtime**)=nullptr;
    bool (*update)(void*)=nullptr;
    void (*render)(void*,ID3D12GraphicsCommandList*)=nullptr;
    void (*destroy)(void*)=nullptr;
    std::filesystem::path config;
    std::array<reshade::api::effect_uniform_variable,16> uniforms{};
    ~Runtime(){
        if(host&&destroy)destroy(host);
        if(module)FreeLibrary(module);
        std::error_code ec;if(!config.empty())std::filesystem::remove(config,ec);
    }
};
SharpenPass::SharpenPass()=default;
SharpenPass::~SharpenPass() { runtime_.reset(); }
bool SharpenPass::initialize(ID3D12Device* device,ID3D12CommandQueue* queue,const engine::SharpenSettings& settings,uint32_t width,uint32_t height){
    if(!settings.enabled||!settings.validate().empty()||!width||!height)return false;
    settings_=settings;width_=width;height_=height;
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;desc.Width=width;desc.Height=height;
    desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;desc.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET|D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    if(FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&encoded_))))return false;
    reference_=makeTexture(device,width,height,desc.Format,false);
    std::vector<uint8_t> shader;
    if(!reference_||!prepare_.loadShader("SharpenPrepare.dxil",shader)||!prepare_.create(device,shader,2,1,1,4)||
        !restore_.loadShader("SharpenRestore.dxil",shader)||!restore_.create(device,shader,4,3,1,4))return false;
    runtime_=std::make_unique<Runtime>();auto& r=*runtime_;
    const auto dll=runtime::applicationRoot()/L"veyra_reshade_runtime.dll";
    r.module=LoadLibraryExW(dll.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!r.module){veyra::log::error("sharpen",std::format("ReShade runtime load failed error={}",GetLastError()));return false;}
    r.create=reinterpret_cast<decltype(r.create)>(GetProcAddress(r.module,"VeyraReShadeCreate"));
    r.update=reinterpret_cast<decltype(r.update)>(GetProcAddress(r.module,"VeyraReShadeUpdate"));
    r.render=reinterpret_cast<decltype(r.render)>(GetProcAddress(r.module,"VeyraReShadeRender"));
    r.destroy=reinterpret_cast<decltype(r.destroy)>(GetProcAddress(r.module,"VeyraReShadeDestroy"));
    if(!r.create||!r.update||!r.render||!r.destroy)return false;
    static std::atomic_uint instance{0};
    const auto cache=runtime::localDataDirectory()/L"reshade-cache";
    std::error_code ec;std::filesystem::create_directories(cache,ec);if(ec)return false;
    r.config=cache/(L"runtime-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(instance++)+L".ini");
    const auto utf8=[](const auto& path){const auto s=path.u8string();return std::string(s.begin(),s.end());};
    {
        std::ofstream out(r.config,std::ios::binary);
        out<<"[GENERAL]\nEffectSearchPaths="<<utf8(runtime::applicationRoot()/L"reshade-effects")
           <<"\nIntermediateCachePath="<<utf8(cache)<<"\nNoDebugInfo=1\nPerformanceMode=0\nSkipLoadingDisabledEffects=0\n"
           <<"PresetPath="<<utf8(cache/L"defaults.ini")<<"\n[INPUT]\nKeyOverlay=0,0,0,0\nKeyScreenshot=0,0,0,0\nKeyEffects=0,0,0,0\n";
        if(!out)return false;
    }
    r.host=r.create(device,queue,encoded_.Get(),r.config.c_str(),&r.api);
    if(!r.host||!r.api)return false;
    // Compilation is bounded and confined to graph creation. No per-frame fence
    // waits, CPU pixel copies, Present or runtime overlay are used.
    const auto ready=[&]{
        const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(30);
        do { if(r.update(r.host))return true;std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        while(std::chrono::steady_clock::now()<limit);
        return false;
    };
    if(!ready())return false;
    r.api->enumerate_techniques(nullptr,[](auto* api,auto technique,void*){api->set_technique_state(technique,false);},nullptr);
    uint32_t techniques=0;
    const auto& effect=engine::kSharpenEffects[size_t(settings.method)];
    r.api->enumerate_techniques(effect.file,[](auto* api,auto technique,void* count){
        ++*static_cast<uint32_t*>(count);api->set_technique_state(technique,true);
    },&techniques);
    if(!techniques||!ready()){veyra::log::error("sharpen",std::format("ReShade effect failed: {}",effect.file));return false;}
    bool enabled=true;
    r.api->enumerate_techniques(effect.file,[](auto* api,auto technique,void* result){
        *static_cast<bool*>(result)&=api->get_technique_state(technique);
    },&enabled);
    if(!enabled){veyra::log::error("sharpen",std::format("ReShade technique unavailable: {}",effect.file));return false;}
    for(size_t p=0;p<effect.count;++p){
        r.uniforms[p]=r.api->find_uniform_variable(effect.file,effect.parameters[p].name);
        if(!r.uniforms[p].handle){veyra::log::error("sharpen",std::format("missing ReShade uniform {}::{}",effect.file,effect.parameters[p].name));return false;}
    }
    refresh(settings);
    veyra::log::info("sharpen",std::format("native ReShade effect={} extent={}x{} position={}",effect.file,width,height,int(settings.position)));
    return true;
}
void SharpenPass::refresh(const engine::SharpenSettings& settings){
    if(!settings_.sameStructure(settings)||!runtime_||!runtime_->api)return;
    settings_=settings;
    auto& r=*runtime_;const auto m=size_t(settings.method);const auto& effect=engine::kSharpenEffects[m];
    for(size_t p=0;p<effect.count;++p){
        const auto u=r.uniforms[p];const float v=settings.values[m][p];
        // ReShade represents boolean uniforms using its integer base type too;
        // passing 0/1 through set_uniform_value_int preserves that representation.
        if(effect.parameters[p].integral)r.api->set_uniform_value_int(u,int(v));
        else r.api->set_uniform_value_float(u,v);
    }
}
void SharpenPass::createViews(ID3D12Device* device,DescriptorStager& stager,ID3D12Resource* input,ID3D12Resource* output){
    input_=input;output_=output;
    stager.stageSrv(input,nullptr,prepare_.heap.Get(),0);
    makeUav(device,encoded_.Get(),DXGI_FORMAT_R16G16B16A16_FLOAT,cpuHandleOf(prepare_,1));
    stager.stageSrv(input,nullptr,restore_.heap.Get(),0);
    stager.stageSrv(encoded_.Get(),nullptr,restore_.heap.Get(),1);
    stager.stageSrv(reference_.Get(),nullptr,restore_.heap.Get(),2);
    makeUav(device,output,DXGI_FORMAT_R16G16B16A16_FLOAT,cpuHandleOf(restore_,3));
}
bool SharpenPass::dispatch(ID3D12GraphicsCommandList* list,StateTracker& tracker,bool hdrWorking){
    if(!input_||!output_||!runtime_||!runtime_->host)return false;
    const float c[]={std::bit_cast<float>(width_),std::bit_cast<float>(height_),std::bit_cast<float>(hdrWorking?1u:0u),std::bit_cast<float>(settings_.method==engine::SharpenMethod::Cas?0u:1u)};
    tracker.transition(list,input_,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker.transition(list,encoded_.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    prepare_.bind(list,c,gpuHandleOf(prepare_,0).ptr,gpuHandleOf(prepare_,1).ptr);
    list->Dispatch((width_+7)/8,(height_+7)/8,1);tracker.uavBarrier(list,encoded_.Get());
    tracker.transition(list,encoded_.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
    tracker.transition(list,reference_.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyResource(reference_.Get(),encoded_.Get());
    tracker.transition(list,encoded_.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET);
    runtime_->update(runtime_->host);
    runtime_->render(runtime_->host,list);
    // render_effects restores its target to RENDER_TARGET. All following
    // Veyra compute bindings are rebound by ComputePass::bind.
    tracker.transition(list,encoded_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker.transition(list,reference_.Get(),D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    tracker.transition(list,output_,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    restore_.bind(list,c,gpuHandleOf(restore_,0).ptr,gpuHandleOf(restore_,3).ptr);
    list->Dispatch((width_+7)/8,(height_+7)/8,1);tracker.uavBarrier(list,output_);
    tracker.transition(list,output_,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    return true;
}
}
