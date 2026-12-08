#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "NvidiaCadence.h"

namespace pbz::stereo::vision {
// Authorize only an actually displayed first (colored) refresh of an eye.
// The first refresh supplies the eye and timestamp for manual shutter timing.
// The user's delay and duration may extend beyond that eye's display interval.
struct ExposureConfirmation {
    uint32_t present{},refresh{},exposurePresent{};
    unsigned phase{},eye{};
    uint64_t image{},serial{};
    int64_t displayed{};
    bool valid{};
    bool Observe(uint32_t p,uint32_t r,unsigned nextPhase,bool blank,uint64_t nextImage,int64_t time,Cadence cadence={}){
        const bool confirm=cadence.First(nextPhase)&&!blank&&nextImage!=0&&p!=present;
        valid=confirm;
        present=p;refresh=r;phase=nextPhase;image=nextImage;
        if(confirm){++serial;exposurePresent=p;eye=cadence.Eye(nextPhase);displayed=time;}
        return confirm;
    }
};
// Present(1) queues one refresh per submitted image. Predict a queued eye from
// the last actual PresentCount/QPC correspondence, preserving its own eye ID.
// This is a prediction, not proof that GPU work will meet the next VSync.
struct ExposurePrediction {
    uint32_t present{};
    int64_t displayed{};
    bool initialized{};
    void Observe(uint32_t count,int64_t time){present=count;displayed=time;initialized=true;}
    bool Submit(uint32_t count,unsigned phase,bool blank,uint64_t image,double frequency,ExposureConfirmation& result,Cadence cadence={})const{
        const auto pending=uint32_t(count-present);
        if(!initialized||pending>=64||!cadence.First(phase)||blank||!image)return false;
        return result.Observe(count,0,phase,false,image,displayed+int64_t(std::llround(double(pending)*frequency/cadence.OutputHz())),cadence);
    }
};
// A sign change can select an older confirmation after its queued prediction
// was already sent. Never issue that same/older eye command a second time.
struct ExposureCommands {
    uint32_t present{};
    bool sent{};
    bool New(const ExposureConfirmation& request)const{return request.serial&&(!sent||int32_t(request.exposurePresent-present)>0);}
    bool Take(const ExposureConfirmation& request){
        if(!New(request))return false;
        sent=true;present=request.exposurePresent;return true;
    }
};
// Caller holds timingGate. Keep every predicted first-eye refresh across a
// burst of Presents; no heap work or replacement of an unread request here.
struct ExposurePredictions {
    static constexpr unsigned Capacity=16;
    using Batch=std::array<ExposureConfirmation,Capacity>;
    struct Counts {uint64_t published{},drained{},cleared{},overflow{};unsigned maxDepth{},depth{};};
    Batch rows{};
    unsigned head{},count{};
    Counts counts;
    bool Push(const ExposureConfirmation& request){
        if(count==Capacity){++counts.overflow;return false;}
        rows[(head+count)%Capacity]=request;++count;++counts.published;
        counts.maxDepth=std::max(counts.maxDepth,count);return true;
    }
    unsigned Take(bool predicted,Batch& result){
        const auto size=count;
        if(predicted){for(unsigned i=0;i<size;++i)result[i]=rows[(head+i)%Capacity];counts.drained+=size;}
        else counts.cleared+=size;
        head=(head+size)%Capacity;count=0;return predicted?size:0;
    }
    Counts Read()const{auto result=counts;result.depth=count;return result;}
};
// Keep queued predictions until their own send deadline. Sending all of them
// immediately could overwrite the emitter's single pending hardware timer.
struct ExposureSchedule {
    static constexpr unsigned Capacity=16;
    struct Counts {uint64_t queued{},dispatched{},cleared{},obsolete{},overflow{};unsigned maxDepth{},pending{};};
    std::array<ExposureConfirmation,Capacity> pending;
    unsigned head{},count{};
    Counts counts;
    ExposureCommands queued,sent;
    bool Queue(const ExposureConfirmation& request){
        if(counts.overflow)return false;
        if(!queued.New(request))return true;
        if(count==Capacity){++counts.overflow;return false;}
        queued.Take(request);pending[(head+count)%Capacity]=request;++count;++counts.queued;
        counts.maxDepth=std::max(counts.maxDepth,count);return true;
    }
    void Pop(){head=(head+1)%Capacity;--count;}
    Counts Read()const{auto result=counts;result.pending=count;return result;}
    bool Next(const ExposureConfirmation& latest,bool predicted,float offset,int64_t now,int64_t frequency,
        ExposureConfirmation& result,int64_t& wake){
        wake=0;
        if(counts.overflow)return false; // sticky until a new session; never dispatch a failed backlog
        if(predicted){
            if(!Queue(latest))return false;
            while(count&&!sent.New(pending[head])){Pop();++counts.obsolete;}
            if(!count)return false;
            // Reserve 4 ms for host wake/configuration/USB transport. The AA
            // packet is recalculated at send time and the firmware Timer2
            // still targets the original opening, not this earlier deadline.
            // This lead is shorter than both 8.333 ms and 4.167 ms eye periods;
            // do not drain future requests immediately into its single timer.
            wake=pending[head].displayed+int64_t(std::llround(double(offset)*double(frequency)/1e6))-frequency/250;
            if(now<wake)return false;
            result=pending[head];Pop();++counts.dispatched;
        }else{counts.cleared+=count;head=(head+count)%Capacity;count=0;queued={};result=latest;}
        return sent.Take(result);
    }
};
// Unwrapped display-refresh timeline, shared by presentation and the emitter.
// A held/dropped picture advances the refresh slot, never the stereo epoch.
struct RefreshClock {
    double period{},origin{};
    int64_t slot{};
    uint32_t lastRefresh{};
    bool initialized{};
    void Observe(uint32_t refresh,double displayed,unsigned initialPhase,double ticksPerSecond,unsigned outputHz=240){
        if(!initialized){period=ticksPerSecond/outputHz;slot=initialPhase;initialized=true;}
        else if(uint32_t(refresh-lastRefresh)<2400)slot+=uint32_t(refresh-lastRefresh);
        // A statistics reset must not move the eye epoch or add 2^32 slots.
        // Keep the physical QPC timeline and rebase only the counter mapping.
        else slot=int64_t(std::llround((displayed-origin)/period));
        lastRefresh=refresh;origin=displayed-double(slot)*period;
    }
    int64_t Next(double now,unsigned pending)const{
        return std::max(slot+int64_t(pending)+1,int64_t(std::floor((now-origin)/period))+1);
    }
    static unsigned Phase(int64_t slot){return unsigned(uint64_t(slot)&3);}
};

// While the emitter sends OFF waveforms, verify a complete consecutive display
// sequence before acquiring its new phase. Never slew the old shutter timeline
// toward a late picture while the lenses are enabled. Caller holds timingGate.
struct ScanoutRecovery {
    bool active=true;
    unsigned consecutive{},lastPhase{};
    int64_t lastSlot=-1;
    uint64_t entries{},resumes{};
    void Trip(){if(!active)++entries;active=true;consecutive=0;lastSlot=-1;}
    void Observe(int64_t slot,unsigned phase,bool missed){
        const bool aligned=phase==RefreshClock::Phase(slot);
        if(missed||(!active&&!aligned))Trip();
        if(!active)return;
        consecutive=slot==lastSlot+1&&phase==((lastPhase+1)&3)?consecutive+1:1;
        lastSlot=slot;lastPhase=phase;
    }
    bool Resume(){
        if(!active||consecutive<8||lastPhase!=3)return false;
        active=false;++resumes;return true;
    }
};

// Continuous 120 Hz timeline. Display feedback may slew its phase, but must
// never create a second eye command inside the current sync period.
struct SyncClock {
    double period{},next{};
    unsigned eye{};
    bool initialized{};
    void Start(double now,double anchor,double ticksPerSecond){
        period=ticksPerSecond/120.;
        const auto slot=int64_t(std::floor((now-anchor)/period))+1;
        next=anchor+double(slot)*period;eye=unsigned(slot&1);initialized=true;
    }
    void Adjust(double anchor,double maxSlew){
        const auto error=std::remainder(anchor+double(eye)*period-next,2.*period);
        next+=std::clamp(error,-maxSlew,maxSlew);
    }
    uint64_t SkipLate(double now){
        if(now-next<=period*.5)return 0;
        const auto skipped=uint64_t(std::floor((now-next)/period))+1;
        next+=double(skipped)*period;eye^=unsigned(skipped&1);return skipped;
    }
    void Advance(){next+=period;eye^=1;}
};
}
