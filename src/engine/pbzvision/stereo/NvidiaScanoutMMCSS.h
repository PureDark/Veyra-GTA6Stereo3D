#pragma once
#include <Windows.h>
#include <avrt.h>

namespace pbz::stereo::vision {
// SDK-typed function table permits lifecycle tests without registering MMCSS or
// changing the test process's scheduling. Production resolves only System32.
struct ScanoutMMCSSApi {
    decltype(&LoadLibraryExW) load=LoadLibraryExW;
    decltype(&GetProcAddress) resolve=GetProcAddress;
    decltype(&FreeLibrary) unload=FreeLibrary;
    decltype(&SetThreadPriority) setBaseline=SetThreadPriority;
};
struct ScanoutMMCSSStatus {
    bool requested{},baselineSet{},baselineRestored{},registered{},prioritySet{};
    bool revertAttempted{},reverted{},unloadAttempted{},unloaded{},moduleRetained{},wrongThread{};
    DWORD threadId{},taskIndex{},processClass{},baselineError{},restoreError{},loadError{},resolveError{},registrationError{},priorityError{},revertError{},unloadError{};
    int baselineReadback{};const char* missingExport="none";
};
class ScanoutMMCSS {
public:
    using Logger=void(*)(const ScanoutMMCSSStatus&,bool stopping);
private:
    ScanoutMMCSSApi api_;Logger logger_{};ScanoutMMCSSStatus status_;
    HMODULE module_{};HANDLE task_{};bool stopped_{};
    decltype(&AvSetMmThreadCharacteristicsW) register_{};
    decltype(&AvSetMmThreadPriority) priority_{};
    decltype(&AvRevertMmThreadCharacteristics) revert_{};
    void Log(bool stopping)noexcept{if(logger_)try{logger_(status_,stopping);}catch(...) {}}
    void Unload()noexcept{
        if(!module_)return;status_.unloadAttempted=true;
        status_.unloaded=api_.unload(module_)!=FALSE;
        if(!status_.unloaded){status_.unloadError=GetLastError();status_.moduleRetained=true;}
        module_=nullptr;
    }
    void Revert()noexcept{
        if(!task_)return;status_.revertAttempted=true;status_.revertError=0;
        status_.reverted=revert_(task_)!=FALSE;
        if(status_.reverted){status_.registered=false;task_=nullptr;Unload();}
        else{
            status_.revertError=GetLastError();status_.moduleRetained=true;
            // AvRt still owns a registration. Never CloseHandle it or unload
            // its DLL on an unsuccessful revert; retain the module reference
            // until process teardown and report the unresolved registration.
            task_=nullptr;module_=nullptr;
        }
    }
    FARPROC Resolve(const char* name)noexcept{
        const auto function=api_.resolve(module_,name);
        if(!function){status_.resolveError=GetLastError();status_.missingExport=name;}
        return function;
    }
public:
    explicit ScanoutMMCSS(bool enabled,Logger logger=nullptr,ScanoutMMCSSApi api={}):api_(api),logger_(logger){
        status_.requested=enabled;status_.threadId=GetCurrentThreadId();status_.processClass=GetPriorityClass(GetCurrentProcess());
        // This is OutputWorker's existing HIGHEST request, including when the
        // experiment is disabled. Do not repeat it over an active registration.
        status_.baselineSet=api_.setBaseline(GetCurrentThread(),THREAD_PRIORITY_HIGHEST)!=FALSE;
        if(!status_.baselineSet)status_.baselineError=GetLastError();
        status_.baselineReadback=GetThreadPriority(GetCurrentThread());
        if(!enabled){Log(false);return;}
        module_=api_.load(L"avrt.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!module_){status_.loadError=GetLastError();Log(false);return;}
        register_=reinterpret_cast<decltype(register_)>(Resolve("AvSetMmThreadCharacteristicsW"));
        if(register_)priority_=reinterpret_cast<decltype(priority_)>(Resolve("AvSetMmThreadPriority"));
        if(priority_)revert_=reinterpret_cast<decltype(revert_)>(Resolve("AvRevertMmThreadCharacteristics"));
        if(!register_||!priority_||!revert_){Unload();Log(false);return;}
        task_=register_(L"Games",&status_.taskIndex);
        if(!task_){status_.registrationError=GetLastError();Unload();Log(false);return;}
        status_.registered=true;status_.prioritySet=priority_(task_,AVRT_PRIORITY_HIGH)!=FALSE;
        if(!status_.prioritySet){
            status_.priorityError=GetLastError();Revert();
            if(status_.reverted){
                status_.baselineRestored=api_.setBaseline(GetCurrentThread(),THREAD_PRIORITY_HIGHEST)!=FALSE;
                if(!status_.baselineRestored)status_.restoreError=GetLastError();
                status_.baselineReadback=GetThreadPriority(GetCurrentThread());
            }
        }
        Log(false);
    }
    ~ScanoutMMCSS(){Stop();}
    ScanoutMMCSS(const ScanoutMMCSS&)=delete;ScanoutMMCSS& operator=(const ScanoutMMCSS&)=delete;
    const ScanoutMMCSSStatus& Status()const noexcept{return status_;}
    void Stop()noexcept{
        if(stopped_)return;
        if(GetCurrentThreadId()!=status_.threadId){status_.wrongThread=true;status_.revertError=ERROR_INVALID_THREAD_ID;Log(true);return;}
        stopped_=true;Revert();Unload();Log(true);
    }
};
}
