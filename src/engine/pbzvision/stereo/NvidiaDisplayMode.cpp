#include "NvidiaDisplayMode.h"
#include "../Runtime.h"
#include <dxgi.h>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>
#include <string>
#include <cmath>

namespace pbz::stereo::vision::displaymode { namespace {
double SignalHz(const wchar_t* device){
    for(unsigned attempt=0;attempt<4;++attempt){
        UINT np{},nm{};if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS,&np,&nm))return 0;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(np);std::vector<DISPLAYCONFIG_MODE_INFO> modes(nm);
        const auto status=QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS,&np,paths.data(),&nm,modes.data(),nullptr);
        if(status==ERROR_INSUFFICIENT_BUFFER)continue;if(status)return 0;
        for(unsigned i=0;i<np;++i){const auto& path=paths[i];
            DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};name.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof(name),path.sourceInfo.adapterId,path.sourceInfo.id};
            if(DisplayConfigGetDeviceInfo(&name.header)||wcscmp(name.viewGdiDeviceName,device))continue;
            const auto at=path.targetInfo.modeInfoIdx;if(at>=nm||modes[at].infoType!=DISPLAYCONFIG_MODE_INFO_TYPE_TARGET)return 0;
            const auto rate=modes[at].targetMode.targetVideoSignalInfo.vSyncFreq;
            return rate.Denominator?double(rate.Numerator)/rate.Denominator:0;
        }
    }return 0;
}
bool Current(const std::wstring& device,DEVMODEW& mode){mode={};mode.dmSize=sizeof(mode);return EnumDisplaySettingsExW(device.c_str(),ENUM_CURRENT_SETTINGS,&mode,0)!=FALSE;}
struct Ownership {
    std::wstring device;DEVMODEW original{};unsigned applied{};bool changed{};
    HRESULT Restore(){
        if(!changed)return S_OK;
        DEVMODEW current{};if(!Current(device,current))return E_FAIL;
        // Preserve a user's later manual display change instead of undoing it.
        if(current.dmDisplayFrequency!=applied){changed=false;Log("Stereo display restore skipped: display mode was changed externally");return S_OK;}
        const auto result=ChangeDisplaySettingsExW(device.c_str(),&original,nullptr,0,nullptr);
        if(result!=DISP_CHANGE_SUCCESSFUL)return E_FAIL;
        if(std::abs(SignalHz(device.c_str())-original.dmDisplayFrequency)>1.)return E_FAIL;
        changed=false;Log("Stereo display mode restored");return S_OK;
    }
    HRESULT Apply(HWND window,unsigned hz){
        if(!hz)return Restore();
        MONITORINFOEXW monitor{};monitor.cbSize=sizeof(monitor);
        if(!IsWindow(window)||!GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor))return E_INVALIDARG;
        if(changed&&device!=monitor.szDevice){const auto hr=Restore();if(FAILED(hr))return hr;}
        DEVMODEW current{};if(!Current(monitor.szDevice,current))return E_FAIL;
        if(std::abs(SignalHz(monitor.szDevice)-hz)<.5)return S_OK;
        DEVMODEW target{};bool found{};
        // Custom NVAPI modes are present in RAWMODE even when Windows hides
        // them from its EDID-filtered list. Never synthesize new timings here.
        for(DWORD n=0;n<10000;++n){target={};target.dmSize=sizeof(target);
            if(!EnumDisplaySettingsExW(monitor.szDevice,n,&target,EDS_RAWMODE))break;
            if(target.dmPelsWidth==current.dmPelsWidth&&target.dmPelsHeight==current.dmPelsHeight&&target.dmBitsPerPel==current.dmBitsPerPel&&target.dmDisplayFrequency==hz&&!(target.dmDisplayFlags&DM_INTERLACED)){found=true;break;}}
        if(!found)return DXGI_ERROR_UNSUPPORTED;
        target.dmFields=DM_PELSWIDTH|DM_PELSHEIGHT|DM_BITSPERPEL|DM_DISPLAYFREQUENCY|DM_DISPLAYFLAGS;
        if(ChangeDisplaySettingsExW(monitor.szDevice,&target,nullptr,CDS_TEST,nullptr)!=DISP_CHANGE_SUCCESSFUL)return DXGI_ERROR_UNSUPPORTED;
        if(!changed){device=monitor.szDevice;original=current;}
        if(ChangeDisplaySettingsExW(monitor.szDevice,&target,nullptr,CDS_FULLSCREEN,nullptr)!=DISP_CHANGE_SUCCESSFUL)return E_FAIL;
        changed=true;applied=hz;
        const auto actual=SignalHz(monitor.szDevice);
        char row[192]{};sprintf_s(row,"Stereo display mode: requested=%u actual=%.6f Hz size=%lux%lu",hz,actual,target.dmPelsWidth,target.dmPelsHeight);Log(row);
        if(std::abs(actual-hz)>.5){Restore();return DXGI_ERROR_UNSUPPORTED;}
        return S_OK;
    }
};
struct Controller {
    std::mutex mutex;std::condition_variable wake;HWND window{};unsigned hz{};
    uint64_t requested{},completed{};HRESULT result=S_OK;
    Controller(){std::thread([this]{
        SetThreadDescription(GetCurrentThread(),L"PBZ stereo display mode");Ownership owner;
        std::unique_lock lock(mutex);
        for(;;){wake.wait(lock,[&]{return completed!=requested;});const auto serial=requested;const auto target=window;const auto rate=hz;
            lock.unlock();HRESULT hr=E_FAIL;try{hr=owner.Apply(target,rate);}catch(...){hr=E_FAIL;}
            if(FAILED(hr)){char row[160]{};sprintf_s(row,"Stereo display mode unavailable: requested=%u hr=0x%08x",rate,unsigned(hr));Log(row);}
            lock.lock();completed=serial;result=hr;wake.notify_all();
        }
    }).detach();}
    void RestoreAndWait(){
        std::unique_lock lock(mutex);
        if(hz){window=nullptr;hz=0;++requested;wake.notify_all();}
        wake.wait_for(lock,std::chrono::seconds(5),[&]{return requested==completed;});
    }
    HRESULT Request(HWND target,unsigned rate){
        std::lock_guard lock(mutex);
        if(rate!=hz||(rate&&target!=window)){window=target;hz=rate;++requested;wake.notify_one();}
        return requested==completed?result:S_FALSE;
    }
};
Controller& State(){static auto* controller=new Controller;return *controller;}
}
HRESULT Request(HWND window,unsigned outputHz){return State().Request(window,outputHz);}
void Release(){State().RestoreAndWait();}
}
