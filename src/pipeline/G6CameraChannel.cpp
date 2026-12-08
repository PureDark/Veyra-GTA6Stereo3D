#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include "veyra/pipeline/G6CameraChannel.h"
#include "veyra/Log.h"
#include <format>
#include <chrono>
#include <mutex>
#include <thread>
#include <atomic>
#include <cstring>
#include <deque>
#include <map>
#pragma comment(lib,"ws2_32.lib")
#pragma comment(lib,"bcrypt.lib")
#include "veyra/pipeline/SimulatedVrik.h"
#include "veyra/pipeline/OpenXrHandCalibration.h"
namespace veyra::pipeline::g6 {
static uint64_t nowUs(){return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());}
struct CameraChannel::Impl {
    SOCKET socket=INVALID_SOCKET;bool winsock=false;std::jthread worker;
    mutable std::mutex mutex;CameraFrames frames;Status state;g6a_control desired{};
    uint64_t nonce=0,sequence=0,lastReceive=0,welcomeSequence=0;
    std::function<HeadSample()> head;bool trackHead=false;
    std::function<std::optional<XrCameraPair>()> xr;
    std::array<int,6> gripPosition{},gripRotation{};
    SimulatedHmdSettings simulation{};SimulatedHmd simulator;bool xrVrik=false;
    struct Sent {uint64_t session=0,sequence=0;XrCameraPair views{};unsigned projection=0;};
    std::array<Sent,256> sent{};
    uint64_t dataRevision=0,dataSequence=0,dataStatusSequence=0,dataReceived=0;g6d_request dataRequest{};
    unsigned graphOwners=0;
    int proDesired=-1;
    uint64_t proCommand=0,proRetryAfter=0;
    uint64_t sensorFrame=0,sensorTime=0,sensorReceived=0;
    uint64_t matched=0,missing=0,reportAt=0;
    g6s_control surfaceControl{};
    g6s_hints holeHints{};uint64_t holeHintsAt=0;
    std::deque<g6s_packet> surfacePackets;
    uint64_t surfaceReceived=0,surfaceDropped=0,surfaceRequested=0,surfaceReport=0;
    ~Impl(){if(worker.joinable()){worker.request_stop();worker.join();}if(socket!=INVALID_SOCKET)closesocket(socket);if(winsock)WSACleanup();}
    void send(unsigned type,const void* body,unsigned size,uint64_t seq){
        std::array<unsigned char,G6A_MAX_PACKET> p{};std::memcpy(p.data()+24,body,size);g6a_packet_seal(p.data(),size+24,type,seq);
        ::send(socket,reinterpret_cast<const char*>(p.data()),int(size+24),0);
    }
    void run(std::stop_token stop){
        uint64_t helloAt=0,controlAt=0,surfaceAt=0,dataAt=0;
        while(!stop.stop_requested()){
            const uint64_t now=nowUs();
            if(now>=dataAt){
                std::lock_guard lock(mutex);
                if(proDesired>=0&&(state.capabilities&G6RT_CAPABILITY)&&state.presetAck!=0){
                    if(state.presetAck==1 && now>=proRetryAfter){
                        proCommand=0;state.presetAck=-1;
                    }
                    if(state.presetAck<0){
                        if(!proCommand)proCommand=++sequence;
                        g6rt_request request{nonce,proCommand,uint32_t(proDesired),0};
                        send(G6A_RT_PRESET,&request,sizeof(request),proCommand);
                    }
                }
                if(graphOwners&&state.dataPending&&state.session&&(state.capabilities&G6D_CAPABILITY)){
                    if(!dataSequence)dataSequence=++sequence;
                    dataRequest.session=state.session;dataRequest.client=nonce;dataRequest.command=dataSequence;
                    send(G6A_DATA_MODE,&dataRequest,sizeof(dataRequest),dataSequence);
                }
                dataAt=now+100000;
                if(dataReceived&&now-dataReceived>500000){state.dataMode=-1;state.dataReady=false;}
            }
            if(now>=surfaceAt){
                g6s_control c;g6s_hints hints{};uint32_t caps;
                {std::lock_guard lock(mutex);c=surfaceControl;c.session=graphOwners?state.session:0;caps=state.capabilities;if(now>=holeHintsAt&&now-holeHintsAt<=500000)hints=holeHints;if(now-surfaceRequested>500000)c.enabled=0;}
                if(c.session&&(caps&G6S_CAPABILITY)){c.client_nonce=nonce;c.sequence=++sequence;send(G6S_CONTROL_TYPE,&c,sizeof(c),c.sequence);
                    if(c.enabled&&(caps&G6S_HINT_CAPABILITY)&&hints.session==c.session&&hints.count){
                        hints.client_nonce=nonce;hints.sequence=++sequence;send(G6S_HINTS_TYPE,&hints,sizeof(hints),hints.sequence);
                    }}
                surfaceAt=now+100000;
            }
            if(now>=helloAt){g6a_hello h{nonce};send(G6A_HELLO,&h,sizeof(h),++sequence);helloAt=now+100000;}
            if(now>=controlAt){
                g6a_control c;std::function<HeadSample()> provider;bool track=false;
                std::function<std::optional<XrCameraPair>()> locate;uint32_t capabilities;bool realBody=false;
                std::optional<XrCameraPair> views;SimulatedHmdSettings mock;std::array<int,6> position{},rotation{};
                {std::lock_guard lock(mutex);locate=xr;mock=simulation;position=gripPosition;rotation=gripRotation;realBody=xrVrik&&desired.enabled;capabilities=state.capabilities;c=desired;c.session=graphOwners?state.session:0;provider=head;track=trackHead&&(state.capabilities&G6A_CAP_CAMERA);}
                c.head_valid=0;
                if(g6a_xr_fov(c.projection)){
                    if(c.enabled&&(capabilities&(c.projection==G6A_OPENXR_MONO?G6A_CAP_OPENXR_MONO:G6A_CAP_OPENXR_FOV))){
                        if(mock.enabled)views=simulator.locate(mock,now);
                        else {simulator.locate({},now);if(locate)views=locate();}
                    }
                    g6a_vr_fov wire{};
                    const auto source=views?(c.projection==G6A_OPENXR_MONO?xrMonoSource(*views):views):std::nullopt;
                    if(source&&xrWireCamera(*source,wire)){
                        memcpy(reinterpret_cast<unsigned char*>(&c)+offsetof(g6a_control,eyes),&wire,sizeof(wire));c.sensor_time=views->time;c.sensor_frame=views->sample;c.head_valid=1;
                    }else c.enabled=0;
                }else if(track&&provider){
                    const auto h=provider();
                    if(h.valid&&(h.frame!=sensorFrame||h.time!=sensorTime)){
                        sensorFrame=h.frame;sensorTime=h.time;sensorReceived=now;
                    }
                    if(h.valid&&sensorReceived&&now-sensorReceived<=250000){
                        c.head_valid=1;c.sensor_frame=h.frame;c.sensor_time=h.time;std::copy(h.eyes.begin(),h.eyes.end(),c.eyes);
                    }
                }else sensorReceived=0;
                if(!g6a_xr_fov(c.projection)||!c.enabled)simulator.locate({},now);
                if(c.session){c.client_nonce=nonce;c.sequence=++sequence;c.client_time=now;
                    if(views&&c.head_valid){std::lock_guard lock(mutex);sent[c.sequence%sent.size()]={c.session,c.sequence,*views,c.projection};}
                    send(G6A_CONTROL,&c,sizeof(c),c.sequence);
                    if(capabilities&G6P_CAPABILITY){
                        g6p_input pad{};pad.session=c.session;pad.client_nonce=nonce;pad.sequence=c.sequence;pad.settings=c.settings;
                        for(auto& axis:pad.sticks)axis=128;
                        if(!mock.enabled&&c.enabled&&views&&views->controls){
                            pad=xrMapControllerInput(*views->controls);pad.session=c.session;pad.client_nonce=nonce;
                            pad.sequence=c.sequence;pad.settings=c.settings;pad.sensor_frame=views->sample;
                        }
                        send(G6P_PACKET,&pad,sizeof(pad),c.sequence);
                    }
                    if(capabilities&G6V_CAPABILITY){
                        auto body=mock.enabled?std::optional<g6v_tracking>(simulatedBody(c,views,mock)):xrTrackedBody(c,views,realBody);
                        if(body&&!mock.enabled)xrCalibrateHands(*body,position,rotation);
                        if(body&&g6v_tracking_valid(&*body))send(G6A_BODY,&*body,sizeof(*body),c.sequence);
                    }}
                controlAt=now+8000;
            }
            for(unsigned n=0;n<32;++n){
                std::array<unsigned char,G6A_MAX_PACKET+1> p{};
                const int size=recv(socket,reinterpret_cast<char*>(p.data()),int(p.size()),0);
                if(size<0)break;
                std::lock_guard lock(mutex);
                if(!g6a_packet_valid(p.data(),unsigned(size))){++state.rejected;continue;}
                g6a_header h;std::memcpy(&h,p.data(),sizeof(h));
                if(h.type==G6A_WELCOME&&size==24+sizeof(g6a_welcome)){
                    g6a_welcome w;std::memcpy(&w,p.data()+24,sizeof(w));if(w.client_nonce!=nonce||h.sequence<=welcomeSequence)continue;welcomeSequence=h.sequence;
                    if(state.session!=w.session){dataStatusSequence=dataReceived=0;state.dataMode=-1;state.dataReady=false;frames.reset(w.session);state.session=w.session;surfacePackets.clear();surfaceControl.enabled=0;holeHints={};holeHintsAt=0;}
                    if(!(w.capabilities&G6RT_CAPABILITY)){proCommand=0;state.presetAck=-1;state.presetActive=2;}
                    state.capabilities=w.capabilities;state.connected=true;lastReceive=now;
                }else if(h.type==G6A_RT_STATUS&&size==24+sizeof(g6rt_status)){
                    g6rt_status reply;std::memcpy(&reply,p.data()+24,sizeof(reply));
                    if(!(state.capabilities&G6RT_CAPABILITY)||reply.client!=nonce||reply.command!=h.sequence||
                       reply.reserved||reply.active>2||reply.status>1||reply.desired>1)continue;
                    if(!reply.command){
                        // A restarted ELF sends its initial status before it knows our command.
                        if(state.presetAck==0){proCommand=0;state.presetAck=-1;state.presetActive=2;}
                        continue;
                    }
                    if(reply.command!=proCommand||(!reply.status&&int(reply.desired)!=proDesired))continue;
                    if(reply.status&&state.presetAck!=1)proRetryAfter=now+3000000;
                    state.presetAck=int(reply.status);state.presetActive=int(reply.active);
                }else if(h.type==G6A_DATA_STATUS&&size==24+sizeof(g6d_status)){
                    g6d_status s;std::memcpy(&s,p.data()+24,sizeof(s));
                    if(!state.session||s.session!=state.session||h.sequence<=dataStatusSequence||s.mode>2||s.ready>1||s.reserved){++state.rejected;continue;}
                    dataStatusSequence=h.sequence;dataReceived=now;
                    state.dataMode=int(s.mode);state.dataReady=s.ready!=0;state.dataError=s.error;state.dataEncoded=s.encoded;
                    if(state.dataPending&&s.client==nonce&&s.command==dataSequence){
                        state.dataPending=false;
                        log::info("g6-data-mode",std::format("ack={} requested={} actual={} ready={} errors={} encoded={}",s.command,dataRequest.mode,s.mode,s.ready,s.error,s.encoded));
                    }
                }else if(h.type==G6S_FACES_TYPE&&size>=56){
                    g6s_packet packet{};const unsigned bytes=unsigned(size)-24;
                    if(bytes>sizeof(packet)){++state.rejected;continue;}
                    memcpy(&packet,p.data()+24,bytes);
                    if(packet.session!=state.session||!packet.render||!packet.batch||packet.count>G6S_PACKET_FACES||bytes!=32+packet.count*sizeof(g6s_face)){
                        ++state.rejected;continue;
                    }
                    if(surfacePackets.size()==64){surfacePackets.pop_front();++surfaceDropped;}
                    surfacePackets.push_back(packet);surfaceReceived+=packet.count;
                }else if(h.type==G6A_FRAME&&size==24+sizeof(g6a_frame)){
                    g6a_frame f;std::memcpy(&f,p.data()+24,sizeof(f));
                    if(frames.insert(f,now)){
                        ++state.received;lastReceive=now;state.vrikReason=f.camera[246];state.vrikApplied=f.camera[247];
                        const auto applied=g6a_u64(f.camera+G6A_APPLIED);const auto& pose=sent[applied%sent.size()];
                        state.xrApplied=f.camera[G6A_STATUS]==1&&(f.camera[G6A_EYE]<2||validTrackedMonoCameraFrame(f))&&applied&&pose.sequence==applied&&pose.projection==desired.projection&&
                            pose.session==state.session&&g6a_u64(f.camera+142)==nonce;
                    }else ++state.rejected;
                }
            }
            {std::lock_guard lock(mutex);if(lastReceive&&now-lastReceive>500000){frames.reset();surfacePackets.clear();surfaceControl.enabled=0;holeHints={};holeHintsAt=0;state.session=0;state.capabilities=0;state.xrApplied=false;state.dataMode=-1;state.dataReady=false;state.connected=false;proCommand=0;state.presetAck=-1;state.presetActive=2;lastReceive=0;welcomeSequence=0;}}
            // Dedicated network worker only; rendering never waits for a packet.
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
};
CameraChannel::CameraChannel()=default;
CameraChannel::~CameraChannel(){stop();}
bool CameraChannel::start(const std::string& ipv4,unsigned port,bool standby){
    stop();if(!port||port>65535)return false;
    // The ELF tracks one UDP peer. Capture and the idle settings UI must share its nonce.
    static std::mutex registryMutex;
    static std::map<std::pair<std::string,unsigned>,std::weak_ptr<Impl>> endpoints;
    std::lock_guard registryLock(registryMutex);
    std::erase_if(endpoints,[](const auto& entry){return entry.second.expired();});
    const auto key=std::make_pair(ipv4,port);
    standby_=standby;
    if(auto found=endpoints.find(key);found!=endpoints.end()){
        if(auto existing=found->second.lock()){
            impl_=std::move(existing);
            std::lock_guard lock(impl_->mutex);
            if(!standby_)++impl_->graphOwners;
            return true;
        }
    }
    auto p=std::make_shared<Impl>();
    sockaddr_in peer{};peer.sin_family=AF_INET;peer.sin_port=htons(u_short(port));
    if(inet_pton(AF_INET,ipv4.c_str(),&peer.sin_addr)!=1)return false;
    WSADATA data{};if(WSAStartup(MAKEWORD(2,2),&data))return false;p->winsock=true;
    p->socket=::socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);if(p->socket==INVALID_SOCKET)return false;
    u_long nonblocking=1;if(ioctlsocket(p->socket,FIONBIO,&nonblocking)||::connect(p->socket,reinterpret_cast<sockaddr*>(&peer),sizeof(peer)))return false;
    if(BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&p->nonce),sizeof(p->nonce),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0||!p->nonce)return false;
    p->graphOwners=standby_?0:1;endpoints[key]=p;
    auto* raw=p.get();p->worker=std::jthread([raw](std::stop_token token){raw->run(token);});impl_=std::move(p);return true;
}
void CameraChannel::stop(){
    auto p=std::move(impl_);
    if(p&&!standby_){
        std::lock_guard lock(p->mutex);
        if(--p->graphOwners==0){
            p->desired={};p->trackHead=false;p->head={};p->xr={};p->simulation={};p->xrVrik=false;
            p->surfaceControl={};p->holeHints={};p->surfacePackets.clear();p->state.dataPending=false;
            p->dataRevision=0;
        }
    }
}
void CameraChannel::requestProPreset(bool enabled){
    if(!impl_)return;
    std::lock_guard lock(impl_->mutex);
    if(impl_->proDesired==int(enabled))return;
    impl_->proDesired=int(enabled);impl_->proCommand=0;impl_->state.presetAck=-1;
}
void CameraChannel::xrProvider(std::function<std::optional<XrCameraPair>()> provider){
    if(impl_){std::lock_guard lock(impl_->mutex);impl_->xr=std::move(provider);}
}
std::optional<XrCameraPair> CameraChannel::appliedXr(const g6a_frame& f)const{
    if(!impl_||f.camera[G6A_STATUS]!=1||(f.camera[G6A_EYE]>=2&&!validTrackedMonoCameraFrame(f)))return {};
    std::lock_guard lock(impl_->mutex);const auto sequence=g6a_u64(f.camera+G6A_APPLIED);
    const auto& sent=impl_->sent[sequence%impl_->sent.size()];
    if(!sequence||sent.sequence!=sequence||sent.session!=g6a_u64(f.camera+G6A_SESSION)||g6a_u64(f.camera+142)!=impl_->nonce)return {};
    if(f.camera[G6A_EYE]==G6A_MONO&&sent.projection!=G6A_OPENXR_MONO)return {};
    return sent.views;
}
void CameraChannel::headProvider(std::function<HeadSample()> provider){if(impl_){std::lock_guard lock(impl_->mutex);impl_->head=std::move(provider);}}
void CameraChannel::control(const g6a_control& state,bool trackHead,const SimulatedHmdSettings& simulation,bool xrVrik,const std::array<int,6>& gripPosition,const std::array<int,6>& gripRotation){if(impl_){std::lock_guard lock(impl_->mutex);impl_->desired=state;impl_->trackHead=trackHead;impl_->simulation=simulation;impl_->xrVrik=xrVrik;impl_->gripPosition=gripPosition;impl_->gripRotation=gripRotation;}}
void CameraChannel::surfaceHints(const g6s_hints& hints){
    if(!impl_||hints.count>G6S_MAX_HINTS)return;
    std::lock_guard lock(impl_->mutex);
    if(hints.session!=impl_->state.session)return;
    impl_->holeHints=hints;impl_->holeHintsAt=nowUs();
}
void CameraChannel::dataMode(uint64_t command,bool enabled){
    if(!impl_||!command)return;
    std::lock_guard lock(impl_->mutex);
    if(command==impl_->dataRevision)return;
    impl_->dataRevision=command;impl_->dataSequence=0;impl_->dataRequest={};impl_->dataRequest.mode=enabled?1u:0u;impl_->state.dataPending=true;
}
CameraChannel::Status CameraChannel::status() const {if(!impl_)return {};std::lock_guard lock(impl_->mutex);return impl_->state;}
std::vector<g6s_packet> CameraChannel::surfaces(const g6a_frame& frame,bool enabled,const std::array<float,2>& offsets,float convergence){
    if(!impl_)return {};std::lock_guard lock(impl_->mutex);auto& p=*impl_;
    p.surfaceRequested=nowUs();
    p.surfaceControl.enabled=enabled?1u:0u;p.surfaceControl.rays=256;
    p.surfaceControl.eye_offsets[0]=offsets[0];p.surfaceControl.eye_offsets[1]=offsets[1];
    p.surfaceControl.convergence=convergence;p.surfaceControl.tmax=150;
    std::vector<g6s_packet> result;const auto session=g6a_u64(frame.camera+G6A_SESSION),render=g6a_u64(frame.camera+G6A_RENDER);
    const auto history=frame.camera[G6A_HISTORY];
    for(auto i=p.surfacePackets.begin();i!=p.surfacePackets.end();){
        if(!enabled||i->session!=session||i->history!=history){i=p.surfacePackets.erase(i);continue;}
        if(i->render>render){++i;continue;}
        result.push_back(*i);i=p.surfacePackets.erase(i);
    }
    if(p.surfaceRequested>=p.surfaceReport){
        log::info("mono-dibr-surfaces",std::format("enabled={} capability={} receivedFaces={} droppedPackets={} queuedPackets={} acceptedPackets={} render={}",
            enabled,(p.state.capabilities&G6S_CAPABILITY)!=0,p.surfaceReceived,p.surfaceDropped,p.surfacePackets.size(),result.size(),render));
        p.surfaceReport=p.surfaceRequested+2000000;
    }
    return result;
}
std::optional<g6a_frame> CameraChannel::find(uint32_t pair,const std::array<uint32_t,12>& info,const std::array<uint32_t,16>& identity) const {
    if(!impl_)return {};std::lock_guard lock(impl_->mutex);const auto now=nowUs();
    auto frame=impl_->frames.find(pair,info,identity,now);if(frame)++impl_->matched;else ++impl_->missing;
    if(impl_->desired.enabled&&now>=impl_->reportAt){
        const auto& s=impl_->state;
        log::info("g6-camera",std::format("session={} capabilities={} received={} rejected={} matched={} missing={} pair={} eye={} status={}",
            s.session,s.capabilities,s.received,s.rejected,impl_->matched,impl_->missing,pair,
            frame?frame->camera[G6A_EYE]:G6A_MONO,frame?frame->camera[G6A_STATUS]:0));
        impl_->reportAt=now+2000000;
    }
    return frame;
}
}
