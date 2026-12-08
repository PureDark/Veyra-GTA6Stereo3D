#pragma once
#include <algorithm>
#include <cstdint>

namespace pbz::stereo {
// QPC of the two inputs actually used by FG, not callback/USB/GPU completion time.
// All providers return chronological, evenly spaced complete pairs in this interval.
struct PairContentTiming {
    int64_t previous{},current{};
    bool reset{true};
    bool Interpolated()const{return previous>0&&current>previous&&!reset;}
    int64_t Generated(unsigned index,unsigned count)const{
        return Interpolated()&&index<count?previous+(current-previous)*int64_t(index+1)/int64_t(count+1):0;
    }
};

// Map display time to content time once, rather than restarting for every FG
// batch. The interpolation interval plus one display pair absorbs burst delivery
// and up to one pair of completion jitter. No image warp or unbounded queue.
struct PairTimeline {
    bool initialized{};
    uint64_t generation{},resyncs{};
    int64_t displayAnchor{},contentAnchor{},lastDisplay{},selected{},target{};
    int64_t observedNewest{};
    struct ArrivalPressure {
        unsigned lateBatches{}, arrivals{};
        int64_t firstLateDisplay{}, addedDelay{}, surplusSince{}, recoveryAge{};
    } pressure;

    int64_t BufferAdjustment(int64_t display,int64_t period,int64_t newest,int64_t lead,
        unsigned arrivals,bool generatedArrival){
        if(newest>observedNewest){
            // Count distinct completed batches. A late observation, a held
            // surface, or insufficient throughput alone should not add delay.
            if(!generatedArrival||target<newest){
                pressure.lateBatches=0;
            }else{
                if(!pressure.lateBatches){
                    pressure.firstLateDisplay=display;
                    pressure.arrivals=0;
                }else pressure.arrivals+=arrivals;
                if(++pressure.lateBatches==3){
                    pressure.lateBatches=0;
                    const auto room=period*8-pressure.addedDelay;
                    if(room>0&&int64_t(pressure.arrivals)*period>=display-pressure.firstLateDisplay){
                        // Restore the ordinary ready reserve in whole display
                        // periods to preserve sample phase. Bound extra delay
                        // even if a producer cannot catch up over the long run.
                        const auto deficit=target-newest+lead;
                        const auto delay=std::min(room,((deficit+period-1)/period)*period);
                        pressure.addedDelay+=delay;
                        pressure.recoveryAge=display-newest;
                        pressure.surplusSince=0;
                        return -delay;
                    }
                }
            }
        }
        // Release one added period after 60 consecutive windows of surplus.
        // A single fast burst after a stall must not undo the correction.
        const bool readyEarlier=display-newest<=pressure.recoveryAge-period/2;
        if(!pressure.addedDelay||!readyEarlier||newest-target<lead||display-lastDisplay>period*2){
            pressure.surplusSince=0;
            return 0;
        }
        if(!pressure.surplusSince)pressure.surplusSince=display;
        if(display-pressure.surplusSince<period*60)return 0;
        pressure.surplusSince=display;
        pressure.addedDelay-=period;
        return period;
    }

    // 'arrivals' counts newly observed GPU-complete samples. Include the real
    // endpoint, but only count a burst toward recovery if it actually contains FG.
    int64_t Target(int64_t display,int64_t period,int64_t oldest,int64_t newest,int64_t interval,uint64_t domain,
        unsigned arrivals=0,bool generatedArrival=false){
        const auto window=std::clamp(interval,period,period*3);
        const auto lead=period+window;
        const auto anchor=std::max(oldest,newest-lead);
        const bool changed=!initialized||generation!=domain;
        const bool restart=changed||display<lastDisplay||display-lastDisplay>period*8;
        if(restart){
            if(initialized)++resyncs;
            if(changed)selected=0;
            // On startup/cut, allow a short prefill even if no older sample
            // exists yet. Clamping to oldest here would consume the whole lead
            // immediately and turn small GPU completion jitter into repeats.
            initialized=true;generation=domain;displayAnchor=display;contentAnchor=changed?std::max<int64_t>(1,newest-lead):anchor;
            pressure={};observedNewest=0;
        }
        target=contentAnchor+(display-displayAnchor);
        // Skip a backlog after a hitch; never replay every stale batch or move
        // content backwards. Ordinary producer bursts leave the clock untouched.
        if(newest-target>std::max(period*4,window*3)){
            ++resyncs;displayAnchor=display;contentAnchor=anchor;target=anchor;
            pressure={};
        }else if(!restart){
            const auto adjustment=BufferAdjustment(display,period,newest,lead,arrivals,generatedArrival);
            if(adjustment){contentAnchor+=adjustment;target+=adjustment;++resyncs;}
        }
        observedNewest=std::max(observedNewest,newest);
        lastDisplay=display;return target;
    }
    static uint64_t Distance(int64_t a,int64_t b){return uint64_t(a>b?a-b:b-a);}
    bool Better(int64_t candidate,int64_t best,int64_t period)const{
        if(candidate<=selected||candidate>target+period/2)return false;
        return !best||Distance(candidate,target)<Distance(best,target)||
            (Distance(candidate,target)==Distance(best,target)&&candidate<best);
    }
};
}
