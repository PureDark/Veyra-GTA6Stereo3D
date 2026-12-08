#include "veyra/engine/StereoVision.h"
#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"
#include "pbzvision/stereo/Nvidia3DVisionOutput.h"
#include "pbzvision/stereo/NvidiaEmitter.h"
#include "pbzvision/stereo/NvidiaDisplayMode.h"
#include "pbzvision/stereo/NvidiaCadence.h"
#include <format>
#include <wrl/client.h>
#include <stdexcept>
namespace pbz {
void Log(const char* text){veyra::log::info("stereo-vision",text);}
std::filesystem::path Directory(){return veyra::runtime::applicationRoot();}
}
namespace veyra::engine {
using Microsoft::WRL::ComPtr;
namespace vision=pbz::stereo::vision;
struct StereoVision::Impl {
    ComPtr<ID3D12CommandQueue> scanout;
    ComPtr<IDXGISwapChain4> chain;
    ComPtr<ID3D12Fence> ticket;
    HWND window{};HMONITOR monitor{};ID3D12Device* device{};
    uint64_t nextTicket=0;ID3D12GraphicsCommandList* recording{};
    StereoSettings settings{};bool attached=false,closedByUser=false,hdr=false,failed=false;
    std::wstring message;
    static LRESULT CALLBACK proc(HWND window,UINT message,WPARAM w,LPARAM l) {
        auto* p=reinterpret_cast<Impl*>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if(message==WM_NCCREATE){p=static_cast<Impl*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));}
        if(p&&(message==WM_CLOSE||(message==WM_KEYDOWN&&w==VK_ESCAPE))){p->closedByUser=true;ShowWindow(window,SW_HIDE);return 0;}
        return DefWindowProcW(window,message,w,l);
    }
    void stop(bool restore=true) {
        if(attached){vision::Callbacks().detach(nullptr);attached=false;}
        recording=nullptr;chain.Reset();scanout.Reset();ticket.Reset();nextTicket=0;
        if(window){DestroyWindow(window);window=nullptr;}
        if(restore)vision::displaymode::Release();
    }
    void poll() {MSG msg;while(window&&PeekMessageW(&msg,window,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}}
};
StereoVision::StereoVision():p_(std::make_unique<Impl>()){}
StereoVision::~StereoVision(){close();}
void StereoVision::close(){if(p_)p_->stop();}
void StereoVision::configure(ID3D12Device* device,HWND parent,const StereoSettings& settings,bool hdr) {
    auto& p=*p_;p.poll();
    const auto monitor=MonitorFromWindow(parent,MONITOR_DEFAULTTONEAREST);
    if(p.device!=device||p.settings.visionProtocol!=settings.visionProtocol||p.settings.visionSyncHz!=settings.visionSyncHz||p.hdr!=hdr||p.monitor!=monitor){p.stop();p.closedByUser=p.failed=false;}
    p.settings=settings;p.device=device;p.hdr=hdr;p.monitor=monitor;
    if(p.closedByUser){p.stop();p.message=L"3D Vision 窗口已关闭；重新选择输出模式可启动";return;}
    const auto profile=settings.visionProfile();
    vision::Settings(settings.visionBlackFrames,float(settings.visionOffsets[profile]),settings.visionSwaps[profile],float(settings.visionExposures[profile]),settings.visionShowRates,settings.visionProtocol,settings.visionSyncHz);
    if(p.attached||p.failed)return;
    const unsigned hz=vision::Cadence{settings.visionProtocol,settings.visionSyncHz}.OutputHz();
    const HRESULT mode=vision::displaymode::Request(parent,hz);
    if(mode==S_FALSE){p.message=L"正在切换 3D Vision 显示刷新率";return;}
    if(FAILED(mode)){p.failed=true;p.message=L"显示器没有所选 3D Vision 刷新率模式";return;}
    auto fail=[&](HRESULT hr){if(FAILED(hr))throw hr;};
    try {
        DWORD error{};
        // Original NVIDIA emitters have no custom control endpoint; their Open handles startup.
        vision::Emitter::SetControlProtocol(settings.visionProtocol,error);
        vision::Emitter::SetControlEnabled(true,error);
        WNDCLASSW wc{};wc.lpfnWndProc=Impl::proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"VeyraStereoVision";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)throw E_FAIL;
        MONITORINFO mi{sizeof(mi)};if(!GetMonitorInfoW(monitor,&mi))throw E_FAIL;
        p.window=CreateWindowExW(WS_EX_APPWINDOW,wc.lpszClassName,L"Veyra Stereo3D — NVIDIA 3D Vision",WS_POPUP,
            mi.rcMonitor.left,mi.rcMonitor.top,mi.rcMonitor.right-mi.rcMonitor.left,mi.rcMonitor.bottom-mi.rcMonitor.top,nullptr,nullptr,wc.hInstance,&p);
        if(!p.window)throw E_FAIL;
        D3D12_COMMAND_QUEUE_DESC q{};q.Type=D3D12_COMMAND_LIST_TYPE_DIRECT;fail(device->CreateCommandQueue(&q,IID_PPV_ARGS(&p.scanout)));
        fail(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&p.ticket)));
        ComPtr<IDXGIFactory4> factory;fail(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        DXGI_SWAP_CHAIN_DESC1 d{};d.Width=mi.rcMonitor.right-mi.rcMonitor.left;d.Height=mi.rcMonitor.bottom-mi.rcMonitor.top;
        d.Format=hdr?DXGI_FORMAT_R10G10B10A2_UNORM:DXGI_FORMAT_R8G8B8A8_UNORM;d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        d.BufferCount=8;d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;d.Flags=DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        ComPtr<IDXGISwapChain1> chain;fail(factory->CreateSwapChainForHwnd(p.scanout.Get(),p.window,&d,nullptr,nullptr,&chain));fail(chain.As(&p.chain));
        factory->MakeWindowAssociation(p.window,DXGI_MWA_NO_ALT_ENTER);
        ShowWindow(p.window,SW_SHOW); // Explicit output selection opens the stereo display.
        fail(vision::Callbacks().attach(nullptr,p.scanout.Get(),p.chain.Get(),p.window));p.attached=true;
    }catch(HRESULT hr){p.failed=true;p.stop();p.message=L"3D Vision 初始化失败，检查显示刷新率与发射器";veyra::log::error("stereo-vision",std::format("attach hr=0x{:08X}",unsigned(hr)));}
}
bool StereoVision::record(ID3D12GraphicsCommandList* list,ID3D12Resource* source,bool hdr,bool hdr10,uint64_t id) {
    auto& p=*p_;p.poll();if(!p.attached||p.closedByUser)return false;
    LARGE_INTEGER now{};QueryPerformanceCounter(&now);
    pbz::Frame f{};f.commands=list;f.color=source;f.hdr=hdr;f.colorSpaceKnown=true;
    f.colorSpace=hdr?(hdr10?DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020:DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709):DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    f.frameId=id;f.sourceQpc=now.QuadPart;f.completionFence=p.ticket.Get();f.completionValue=p.nextTicket+1;
    const auto d=source->GetDesc();vision::Targets targets;
    if(!vision::Acquire(f,UINT(d.Width),d.Height,0u,targets))return false;
    D3D12_RESOURCE_BARRIER b[2]{};
    for(auto& v:b){v.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;v.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;v.Transition.StateBefore=D3D12_RESOURCE_STATE_COMMON;}
    b[0].Transition.pResource=source;b[0].Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
    b[1].Transition.pResource=targets.real.resource;b[1].Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_DEST;
    list->ResourceBarrier(2,b);list->CopyResource(targets.real.resource,source);
    for(auto& v:b)std::swap(v.Transition.StateBefore,v.Transition.StateAfter);list->ResourceBarrier(2,b);
    vision::Commit(list);p.recording=list;++p.nextTicket;return true;
}
void StereoVision::submitted(ID3D12CommandQueue* queue,ID3D12GraphicsCommandList* list) {
    auto& p=*p_;if(p.recording!=list)return;
    vision::Submitted(queue,list);
    const HRESULT hr=queue->Signal(p.ticket.Get(),p.nextTicket);
    if(SUCCEEDED(hr))vision::Publish(list,p.ticket.Get(),p.nextTicket,false);
    else {p.failed=true;p.message=L"3D Vision 帧提交失败";}
    p.recording=nullptr;
}
void StereoVision::reset(ID3D12GraphicsCommandList* list){vision::Reset(list);p_->recording=nullptr;}
std::wstring StereoVision::status()const {
    if(!p_->attached||p_->failed)return p_->message;
    const auto s=vision::ReadSnapshot();
    return std::filesystem::u8path(s.status).wstring();
}
}
