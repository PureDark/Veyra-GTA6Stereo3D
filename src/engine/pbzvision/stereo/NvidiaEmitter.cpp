#include "NvidiaEmitter.h"
#ifdef PBZ_VISION_NVIDIA240_TEST
#include "NvidiaCadence.h"
#endif
#include <setupapi.h>
#include <algorithm>
#include <cwctype>
#include <cstring>
#include <bcrypt.h>
#include <winusb.h>
#include <atomic>
#include <mutex>

namespace pbz::stereo::vision {
namespace {
constexpr GUID CustomInterface{0x84977721,0x606f,0x4af8,{0x8d,0x84,0xb7,0x78,0x6f,0xf2,0xbc,0x7c}};
std::vector<std::wstring> CustomPaths(){
    std::vector<std::wstring> paths;
    auto devices=SetupDiGetClassDevsW(&CustomInterface,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(devices==INVALID_HANDLE_VALUE)return paths;
    for(DWORD i=0;;++i){
        SP_DEVICE_INTERFACE_DATA entry{sizeof(entry)};
        if(!SetupDiEnumDeviceInterfaces(devices,nullptr,&CustomInterface,i,&entry))break;
        DWORD size{};SetupDiGetDeviceInterfaceDetailW(devices,&entry,nullptr,0,&size,nullptr);
        if(size<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))continue;
        std::vector<uint8_t> memory(size);auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(memory.data());detail->cbSize=sizeof(*detail);
        if(!SetupDiGetDeviceInterfaceDetailW(devices,&entry,detail,size,nullptr,nullptr))continue;
        auto path=std::wstring(detail->DevicePath),lower=path;
        std::transform(lower.begin(),lower.end(),lower.begin(),[](wchar_t c){return wchar_t(towlower(c));});
        if(lower.find(L"usb#vid_0955&pid_0007#")!=std::wstring::npos)paths.push_back(std::move(path));
    }
    SetupDiDestroyDeviceInfoList(devices);return paths;
}
}
struct CustomEmitterTransport {
    HANDLE file{INVALID_HANDLE_VALUE};WINUSB_INTERFACE_HANDLE usb{};
    std::mutex controlMutex,syncMutex;
    std::atomic<bool> healthy{true},allowAA{};
    unsigned abi{};
    uint64_t pendingAt{};
    ~CustomEmitterTransport(){if(usb)WinUsb_Free(usb);if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
    bool Fail(DWORD& error,DWORD value){error=value?value:ERROR_GEN_FAILURE;healthy=false;return false;}
    bool WritePipe(UCHAR pipe,std::span<const uint8_t> bytes,DWORD& error){
        ULONG written{};
        if(!WinUsb_WritePipe(usb,pipe,const_cast<PUCHAR>(bytes.data()),ULONG(bytes.size()),&written,nullptr))return Fail(error,GetLastError());
        if(written!=bytes.size())return Fail(error,ERROR_WRITE_FAULT);return true;
    }
    bool DrainReplies(DWORD& error){
        // EP4 can retain replies across handle close/reopen after a failed
        // transaction. Drain before issuing the first request, not after it.
        std::array<uint8_t,512> packet{};
        for(unsigned i=0;i<8;++i){ULONG read{};
            if(WinUsb_ReadPipe(usb,0x84,packet.data(),ULONG(packet.size()),&read,nullptr))continue;
            const auto code=GetLastError();
            if(code==ERROR_SEM_TIMEOUT){error=ERROR_SUCCESS;return true;}
            return Fail(error,code);
        }
        return Fail(error,ERROR_INVALID_DATA);
    }
    bool ReadReply(std::span<const uint8_t> request,std::span<uint8_t> reply,DWORD& error){
        // Read the whole USB packet: a four-byte read of an old 36-byte state
        // reply leaves 32 cached bytes that poison the next transaction.
        std::array<uint8_t,512> packet{};
        for(unsigned i=0;i<8;++i){ULONG read{};
            if(!WinUsb_ReadPipe(usb,0x84,packet.data(),ULONG(packet.size()),&read,nullptr))return Fail(error,GetLastError());
            if(read!=size_t(request[2])+4||packet[0]!=request[1]||packet[1]!=request[2])continue;
            if(!reply.empty())std::copy_n(packet.begin(),reply.size(),reply.begin());
            return true;
        }
        return Fail(error,ERROR_INVALID_DATA);
    }
    bool Control(std::span<const uint8_t> bytes,std::span<uint8_t> reply,DWORD& error){
        std::lock_guard lock(controlMutex);error=ERROR_SUCCESS;
        if(!healthy)return Fail(error,ERROR_DEVICE_NOT_CONNECTED);
        if(!WritePipe(0x02,bytes,error))return false;
        // Match the echoed address and length, including Configuration()'s
        // zero-length reply. Never interpret an older status packet as its ACK.
        if(bytes.size()>=4&&(bytes[0]&2)){
            const auto length=size_t(bytes[2])+4;
            if(!reply.empty()&&reply.size()!=length)return Fail(error,ERROR_INVALID_PARAMETER);
            return ReadReply(bytes,reply,error);
        }
        return true;
    }
    bool Sync(std::span<const uint8_t> bytes,DWORD& error){
        std::lock_guard lock(syncMutex);error=ERROR_SUCCESS;
        if(!healthy)return Fail(error,ERROR_DEVICE_NOT_CONNECTED);
        // Firmware also checks this gate. Retire stale scheduled opens during
        // a physical off/mode transition; explicit old-protocol closes pass.
        if(!bytes.empty()&&bytes[0]==0xaa&&!allowAA)return true;
        return WritePipe(0x01,bytes,error);
    }
    bool ReadState(EmitterControlState& state,DWORD& error){
        std::array<uint8_t,36> bytes{};
        if(!Control(EmitterControlRead,bytes,error))return false;
        if(bytes[0]==0x91&&bytes[1]==0x20&&bytes[4]=='P'&&bytes[5]=='B'&&bytes[6]=='Z'&&(bytes[7]==3||bytes[7]==4)&&(bytes[35]&1)){
            error=ERROR_RETRY;return false;
        }
        if(!ParseEmitterControlState(bytes,state))return Fail(error,ERROR_NOT_SUPPORTED);
        allowAA=state.enabled&&!state.modePending;
        if(state.modePending){
            const auto now=GetTickCount64();if(!pendingAt)pendingAt=now;
            if(now-pendingAt>100)return Fail(error,ERROR_TIMEOUT);
        }else pendingAt=0;
        return true;
    }
};
namespace {
struct CustomConnection {std::mutex mutex;std::shared_ptr<CustomEmitterTransport> current;uint64_t nextAttempt{};};
CustomConnection& Custom(){static auto* state=new CustomConnection;return *state;}
std::shared_ptr<CustomEmitterTransport> OpenCustom(DWORD& error){
    auto& connection=Custom();std::lock_guard lock(connection.mutex);error=ERROR_NOT_FOUND;
    if(connection.current&&connection.current->healthy)return connection.current;
    connection.current.reset();const auto now=GetTickCount64();
    if(now<connection.nextAttempt)return {};connection.nextAttempt=now+2000;
    for(const auto& path:CustomPaths()){
        auto candidate=std::make_shared<CustomEmitterTransport>();
        // All in-process users share this handle. An external diagnostics
        // process must not interleave EP2 requests and consume our EP4 reply.
        candidate->file=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr);
        if(candidate->file==INVALID_HANDLE_VALUE){error=GetLastError();continue;}
        if(!WinUsb_Initialize(candidate->file,&candidate->usb)){error=GetLastError();continue;}
        USB_DEVICE_DESCRIPTOR descriptor{};ULONG read{};
        if(!WinUsb_GetDescriptor(candidate->usb,USB_DEVICE_DESCRIPTOR_TYPE,0,0,reinterpret_cast<PUCHAR>(&descriptor),sizeof(descriptor),&read)||
           read!=sizeof(descriptor)||descriptor.idVendor!=0x0955||descriptor.idProduct!=0x0007){error=ERROR_NOT_SUPPORTED;continue;}
        ULONG timeout=50;bool policies=true;
        for(UCHAR pipe:{UCHAR(0x01),UCHAR(0x02),UCHAR(0x84)})
            policies=WinUsb_SetPipePolicy(candidate->usb,pipe,PIPE_TRANSFER_TIMEOUT,sizeof(timeout),&timeout)&&policies;
        if(!policies){error=GetLastError();continue;}
        if(!candidate->DrainReplies(error))continue;
        EmitterControlState state{};bool known=false;
        for(unsigned retry=0;retry<8;++retry){if(candidate->ReadState(state,error)){known=true;break;}if(error!=ERROR_RETRY)break;Sleep(1);}
        if(!known)continue;
        candidate->abi=state.abi;connection.current=candidate;error=ERROR_SUCCESS;return candidate;
    }
    return {};
}
}
bool Emitter::ReadControls(EmitterControlState& state,DWORD& error){
    auto custom=OpenCustom(error);return custom&&custom->ReadState(state,error);
}
bool Emitter::SetControlEnabled(bool enabled,DWORD& error){
    auto custom=OpenCustom(error);const uint8_t bytes[]{1,0xa1,1,0,uint8_t(enabled?2:1)};
    return custom&&custom->Control(bytes,{},error);
}
bool Emitter::SetControlProtocol(unsigned protocol,DWORD& error){
    if(protocol>1){error=ERROR_INVALID_PARAMETER;return false;}
    auto custom=OpenCustom(error);const uint8_t bytes[]{1,0xa2,1,0,uint8_t(protocol+1)};
    return custom&&custom->Control(bytes,{},error);
}
std::vector<std::wstring> Emitter::Devices(){
    // Verified against the installed controller interface and Beta12 emitter.
    const unsigned char bytes[]{0x10,0xbf,0xdc,0xa5,0x30,0x65,0xd2,0x11,0x90,0x1f,0,0xc0,0x4f,0xb9,0x51,0xed};
    GUID guid{};std::memcpy(&guid,bytes,sizeof(guid));
    std::vector<std::wstring> result;
    const auto devices=SetupDiGetClassDevsW(&guid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if(devices==INVALID_HANDLE_VALUE)return result;
    for(DWORD i=0;;++i){
        SP_DEVICE_INTERFACE_DATA entry{};entry.cbSize=sizeof(entry);
        if(!SetupDiEnumDeviceInterfaces(devices,nullptr,&guid,i,&entry))break;
        DWORD size{};SetupDiGetDeviceInterfaceDetailW(devices,&entry,nullptr,0,&size,nullptr);
        if(size<sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))continue;
        std::vector<unsigned char> memory(size);
        auto* detail=reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(memory.data());detail->cbSize=sizeof(*detail);
        if(!SetupDiGetDeviceInterfaceDetailW(devices,&entry,detail,size,nullptr,nullptr))continue;
        std::wstring path=detail->DevicePath,lower=path;
        std::transform(lower.begin(),lower.end(),lower.begin(),[](wchar_t c){return wchar_t(std::towlower(c));});
        constexpr const wchar_t* ids[]{L"0007",L"7001",L"7002",L"7003",L"7004",L"7008",L"7009",L"700a",L"700c",L"700d&mi_00",L"700e&mi_00"};
        for(auto id:ids)if(lower.find(std::wstring(L"usb#vid_0955&pid_")+id+L"#")!=std::wstring::npos){result.push_back(path);break;}
    }
    SetupDiDestroyDeviceInfoList(devices);return result;
}
std::vector<std::vector<uint8_t>> Emitter::Configuration(float hz){
    // Wire packing is little endian. Do not use compiler struct padding.
    const auto encode=[](std::initializer_list<int32_t> values,size_t size){
        std::vector<uint8_t> bytes;for(auto value:values)for(unsigned b=0;b<4;++b)bytes.push_back(uint8_t(uint32_t(value)>>(b*8)));
        bytes.resize(size);return bytes;
    };
    const float period=1000000.f/hz;
    return {encode({202816},4),encode({1572865,1,1,int32_t(1.f-OpenDurationMicroseconds*4.f),572794928,67438602,int32_t(1.f-period*12.f)},28),
        encode({138241,2},6),encode({138753,int32_t(hz*4.f)},6),encode({72449,7},5),encode({7},4)};
}
bool Emitter::Write(HANDLE pipe,const void* bytes,DWORD size){
    if(custom_){
        const auto packet=std::span(static_cast<const uint8_t*>(bytes),size);
        if(!(pipe==sync_?custom_->Sync(packet,error_):custom_->Control(packet,{},error_)))return false;
        ++writes_;return true;
    }
    DWORD written{};if(!WriteFile(pipe,bytes,size,&written,nullptr)){error_=GetLastError();return false;}
    if(written!=size){error_=ERROR_WRITE_FAULT;return false;}++writes_;return true;
}
bool Emitter::Open(unsigned protocol,unsigned syncHz){
    Close();error_=ERROR_NOT_FOUND;
#ifdef PBZ_VISION_NVIDIA240_TEST
    if(!syncHz)syncHz=NvidiaTestSyncHz;
#endif
    if(!syncHz)syncHz=protocol==1?240u:120u;
    if(protocol>1||syncHz<120||syncHz>240){error_=ERROR_INVALID_PARAMETER;return false;}
    custom_=OpenCustom(error_);
    if(custom_){
        if((protocol==1||syncHz!=120)&&custom_->abi<4){error_=ERROR_REVISION_MISMATCH;Close();return false;}
        protocolTag_=custom_->abi>=4?int(protocol):-1;
        // Endpoint IDs are only tags on this path; they are not Win32 handles.
        control_=reinterpret_cast<HANDLE>(uintptr_t(0x02));sync_=reinterpret_cast<HANDLE>(uintptr_t(0x01));
#ifdef PBZ_VISION_NVIDIA240_TEST
        if(protocol!=0||custom_->abi<4){error_=ERROR_NOT_SUPPORTED;Close();return false;}
#endif
        bool good=true;for(const auto& packet:Configuration(float(syncHz)))if(!Write(control_,packet.data(),DWORD(packet.size()))){good=false;break;}
        if(good){pid0007_=true;error_=ERROR_SUCCESS;return true;}Close();return false;
    }
#ifdef PBZ_VISION_NVIDIA240_TEST
    return false; // Do not silently fall back to an unmodified 120 Hz driver.
#endif
    if(protocol==1||syncHz!=120){error_=ERROR_NOT_SUPPORTED;return false;}
    const auto devices=Devices();
    for(const auto& path:devices){
        const auto open=[&](const wchar_t* name){return CreateFileW((path+L"\\"+name).c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);};
        auto wake=open(L"PIPE02");if(wake==INVALID_HANDLE_VALUE){error_=GetLastError();continue;}
        Sleep(100);CloseHandle(wake);Sleep(100);
        control_=open(L"PIPE02");sync_=open(L"PIPE00");
        if(control_==INVALID_HANDLE_VALUE||sync_==INVALID_HANDLE_VALUE){error_=GetLastError();Close();continue;}
        bool good=true;for(const auto& packet:Configuration())if(!Write(control_,packet.data(),DWORD(packet.size()))){good=false;break;}
        if(good){pid0007_=path.find(L"pid_0007#")!=std::wstring::npos;error_=ERROR_SUCCESS;return true;}Close();
    }
    return false;
}
bool Emitter::SetSyncRate(unsigned syncHz){
    if(syncHz<120||syncHz>240){error_=ERROR_INVALID_PARAMETER;return false;}
    // Only update the period at register 0x14. Replaying Configuration() would
    // overwrite the confirmed-exposure timeout, waveforms and shutter width.
    const auto ticks=uint32_t(1-int32_t(1000000.f/float(syncHz)*12.f));
    const uint8_t bytes[]{1,0x14,4,0,uint8_t(ticks),uint8_t(ticks>>8),uint8_t(ticks>>16),uint8_t(ticks>>24)};
    return Write(control_,bytes,sizeof(bytes));
}
bool Emitter::SyncEnabled(){
    if(!custom_)return true;
    EmitterControlState state{};
    if(!custom_->ReadState(state,error_))return false;
    if(!state.enabled||state.modePending||state.activeProtocol!=unsigned(protocolTag_)){
        error_=ERROR_RETRY;return false;
    }
    return true;
}
bool Emitter::Eye(unsigned eye){
    const uint8_t bytes[]{0xaa,uint8_t(eye?0xfe:0xff),uint8_t(protocolTag_<0?0:protocolTag_+1),uint8_t(protocolTag_<0?0:0xa4),0,0,0xff,0xff};
    return Write(sync_,bytes,sizeof(bytes));
}
std::array<uint8_t,8> Emitter::Waveforms(bool blank){
    // Installed 0007 firmware: TF0 emits table[eye*2] at exposure start,
    // waits the configured duration, then emits table[eye*2+1] at exposure end
    // (0x0211..0x024b / 0x01ce..0x01fb). Thus 0x28/0x22 CLOSE the lenses.
    // The legacy library's 'eye off/on' labels are NOT lens closed/open.
    return {0x01,0x0c,0x04,0x00,uint8_t(blank?0x28:0x30),0x28,uint8_t(blank?0x22:0x24),0x22};
}
bool Emitter::SetBlanked(bool blank){
    const auto bytes=Waveforms(blank);if(!Write(control_,bytes.data(),DWORD(bytes.size())))return false;
    if(blank){
        // USB ISR 0x14cb accepts BE + waveform and calls the IR sender 0x181
        // immediately. Its sender reuses one timer/state block, so consecutive
        // requests must not overwrite an unfinished IR waveform. The six timer
        // intervals at 0x188b total 744 ticks at 4 MHz (186 us); allow 500 us.
        // Scheduled waveforms also remain closed afterwards. USB completion is
        // not an acknowledgement that either lens has physically closed.
        const uint8_t left[]{0xbe,0x28,0,0,0,0,0,0},right[]{0xbe,0x22,0,0,0,0,0,0};
        const auto settle=[](){LARGE_INTEGER frequency{},start{},now{};QueryPerformanceFrequency(&frequency);QueryPerformanceCounter(&start);
            do{YieldProcessor();QueryPerformanceCounter(&now);}while(now.QuadPart-start.QuadPart<frequency.QuadPart/2000);};
        if(!Write(sync_,left,sizeof(left)))return false;settle();
        if(!Write(sync_,right,sizeof(right)))return false;settle();
    }
    return true;
}
void Emitter::Close(){
    protocolTag_=-1;
    if(custom_){custom_.reset();sync_=control_=INVALID_HANDLE_VALUE;pid0007_=false;return;}
    if(sync_!=INVALID_HANDLE_VALUE)CloseHandle(sync_);sync_=INVALID_HANDLE_VALUE;
    if(control_!=INVALID_HANDLE_VALUE)CloseHandle(control_);control_=INVALID_HANDLE_VALUE;
    pid0007_=false;
}
bool Emitter::SupportsConfirmedExposure(){
    if(custom_)return custom_->healthy; // ABI3 retains the qualified AA/timeout interface; optical qualification is separate.
    // The one-exposure timeout and PLL reset were verified in this installed
    // firmware image. Do not apply that interpretation to another controller.
    wchar_t directory[MAX_PATH]{};
    if(!pid0007_||!GetSystemDirectoryW(directory,MAX_PATH)){error_=ERROR_NOT_SUPPORTED;return false;}
    const auto path=std::wstring(directory)+L"\\drivers\\nvstusb.sys";
    const auto file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE){error_=GetLastError();return false;}
    LARGE_INTEGER size{};bool ok=GetFileSizeEx(file,&size)&&size.QuadPart>0&&size.QuadPart<8*1024*1024;
    std::vector<uint8_t> bytes(ok?size_t(size.QuadPart):0);DWORD read{};uint8_t hash[32]{};
    if(ok)ok=ReadFile(file,bytes.data(),DWORD(bytes.size()),&read,nullptr)&&read==bytes.size();
    CloseHandle(file);
    if(ok)ok=BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,bytes.data(),ULONG(bytes.size()),hash,sizeof(hash))>=0;
    constexpr uint8_t expected[]{0x41,0x98,0x72,0x60,0xf7,0x46,0x51,0xc9,0xba,0xc9,0x7b,0xbb,0x31,0xba,0xa9,0x91,
        0xc5,0xf8,0x6c,0x96,0xe5,0xda,0xb1,0xf1,0xf7,0xae,0xbc,0x9b,0xd4,0xbe,0xb5,0x02};
    ok=ok&&std::memcmp(hash,expected,sizeof(hash))==0;
    if(!ok)error_=ERROR_NOT_SUPPORTED;
    return ok;
}
bool Emitter::ConfigureConfirmedExposure(){
    // Firmware 0x0393..0x03a9 compares the 16-bit missing-AA count against
    // uint16_t(timeout+40), BEFORE starting another exposure. 0xffd9 makes
    // that threshold one. TF0 finishes the first exposure; TF2 then stops
    // before opening the other eye unless another confirmed AA arrives.
    // These are volatile configuration writes, not a firmware upload.
    const auto exposure=ExposurePacket(float(ConfirmedDurationMicroseconds));
    const uint8_t timeout[]{1,0x1e,2,0,0xd9,0xff};
    if(!Write(control_,exposure.data(),DWORD(exposure.size()))||!Write(control_,timeout,sizeof(timeout)))return false;
    Sleep(25); // Let any previous free-running period stop while still blanked.
    return SetBlanked(false);
}
std::array<uint8_t,8> Emitter::ExposurePacket(float durationUs){
    const uint32_t value=uint32_t(1-int32_t(ExposureTiming::Duration(durationUs)*4.f));
    return {1,8,4,0,uint8_t(value),uint8_t(value>>8),uint8_t(value>>16),uint8_t(value>>24)};
}
std::array<uint8_t,8> Emitter::ConfirmedPacket(unsigned eye,double remainingUs,int protocolTag){
    // The firmware uses a wrapping 32-bit 12 MHz timer. Encode it explicitly
    // without an overflowing signed conversion for large manual offsets.
    const auto ticks=uint32_t(std::fmod(std::max(200.,remainingUs)*12.,4294967296.));
    const uint32_t timer=1u-ticks;
    return {0xaa,uint8_t(eye?0xfe:0xff),uint8_t(protocolTag<0?0:protocolTag+1),uint8_t(protocolTag<0?0:0xa4),uint8_t(timer),uint8_t(timer>>8),uint8_t(timer>>16),uint8_t(timer>>24)};
}
HRESULT Emitter::ConfirmedEye(unsigned eye,int64_t displayedQpc,float offsetUs,float durationUs){
    LARGE_INTEGER commandBegin{};QueryPerformanceCounter(&commandBegin);
    commandTiming_={};commandTiming_.begin=commandBegin.QuadPart;
    durationUs=ExposureTiming::Duration(durationUs);
    if(durationUs!=confirmedDuration_){
        const auto exposure=ExposurePacket(durationUs);
        if(!Write(control_,exposure.data(),DWORD(exposure.size())))return HRESULT_FROM_WIN32(error_);
        confirmedDuration_=durationUs;
    }
    // Reset the firmware PLL's eye-correction hysteresis for this individual
    // authorization. A stale eye must never wait twenty periods to realign.
    const uint8_t timeout[]{1,0x1e,2,0,0xd9,0xff};
    if(!Write(control_,timeout,sizeof(timeout)))return HRESULT_FROM_WIN32(error_);
    LARGE_INTEGER frequency{},now{};QueryPerformanceFrequency(&frequency);QueryPerformanceCounter(&now);
    const auto ageUs=double(now.QuadPart-displayedQpc)*1e6/double(frequency.QuadPart);
    const auto remainingUs=double(ExposureTiming::Offset(offsetUs))-ageUs;
    commandTiming_.packet=now.QuadPart;commandTiming_.remainingUs=remainingUs;
    // Unlocked 0x0424 + 0x0690 installs this relative Timer2 target. The
    // manual start/duration are not limited by the next eye's display time.
    const auto packet=ConfirmedPacket(eye,remainingUs,protocolTag_);
    const auto result=Write(sync_,packet.data(),DWORD(packet.size()))?S_OK:HRESULT_FROM_WIN32(error_);
    LARGE_INTEGER commandEnd{};QueryPerformanceCounter(&commandEnd);commandTiming_.end=commandEnd.QuadPart;
    return result;
}
}
