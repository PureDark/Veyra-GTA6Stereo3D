#pragma once
#include <array>
#include <cstdint>
#include <algorithm>
#include <dxgi.h>

namespace pbz::stereo::vision {
enum class OutputPoint : unsigned {
    AdmissionBegin,AdmissionEnd,FenceBegin,FenceEnd,ObserveBeforeBegin,ObserveBeforeEnd,
    SourceBegin,SourceEnd,RecordBegin,RecordEnd,ExecuteBegin,ExecuteEnd,SignalBegin,SignalEnd,
    PresentBegin,PresentEnd,CountBegin,CountEnd,ObserveAfterBegin,ObserveAfterEnd,
    PredictionBegin,PredictionEnd,Finish,Count
};
struct OutputPresentStamp{UINT count{},phase{};bool blank{},generated{};uint64_t image{},sequence{};};
enum class ObserveDecision {NotCalled,Accepted,Disjoint,Failed,ZeroCount,ZeroQpc,SameRefresh,NoMatchingStamp};
inline const char* ObserveDecisionName(ObserveDecision decision)noexcept{
    switch(decision){
    case ObserveDecision::Accepted:return "accepted";case ObserveDecision::Disjoint:return "disjoint";
    case ObserveDecision::Failed:return "failed";case ObserveDecision::ZeroCount:return "zero-count";
    case ObserveDecision::ZeroQpc:return "zero-qpc";case ObserveDecision::SameRefresh:return "same-refresh";
    case ObserveDecision::NoMatchingStamp:return "no-matching-stamp";default:return "not-called";
    }
}
struct OutputObservation {
    DXGI_FRAME_STATISTICS stats{};HRESULT result{};ObserveDecision decision{};
    bool found{},accepted{};OutputPresentStamp stamp;
};
template<class Stamps>
auto CaptureOutputObservation(OutputObservation& out,HRESULT result,const DXGI_FRAME_STATISTICS& stats,UINT lastRefresh,UINT lastPresent,const Stamps& stamps){
    out={};out.stats=stats;out.result=result;
    const auto found=stats.PresentCount?std::find_if(stamps.begin(),stamps.end(),[&](const auto& entry){return entry.count==stats.PresentCount;}):stamps.end();
    out.found=found!=stamps.end();if(out.found)out.stamp=*found;
    // Mirror the existing acceptance predicates in their existing order. The
    // caller still owns every clock/recovery/accounting branch and update.
    if(result==DXGI_ERROR_FRAME_STATISTICS_DISJOINT)out.decision=ObserveDecision::Disjoint;
    else if(FAILED(result))out.decision=ObserveDecision::Failed;
    else if(!stats.PresentCount)out.decision=ObserveDecision::ZeroCount;
    else if(!stats.SyncQPCTime.QuadPart)out.decision=ObserveDecision::ZeroQpc;
    // DXGI can correct PresentCount in a second sample without changing the
    // refresh/QPC tuple. Accept forward corrections, including uint32 wrap;
    // retain duplicate/backward rejection for the same refresh.
    else if(stats.PresentRefreshCount==lastRefresh&&int32_t(stats.PresentCount-lastPresent)<=0)out.decision=ObserveDecision::SameRefresh;
    else if(!out.found)out.decision=ObserveDecision::NoMatchingStamp;
    else{out.decision=ObserveDecision::Accepted;out.accepted=true;}
    return found;
}
struct OutputStageRow {
    std::array<int64_t,unsigned(OutputPoint::Count)> qpc{};
    uint64_t iteration{},sequence{},requestedFence{},completedFence{},signalFence{};
    uint32_t valid{},presentCount{},phase{},admissionResult{},fenceResult{};
    int32_t fenceArmResult{},signalResult{},presentResult{},countResult{};
    bool waitedFence{},cached{};
    OutputObservation before,after;
    void Mark(OutputPoint point,int64_t now)noexcept{qpc[unsigned(point)]=now;valid|=1u<<unsigned(point);}
    bool Has(OutputPoint point)const noexcept{return (valid&(1u<<unsigned(point)))!=0;}
    uint32_t StallReasons(int64_t frequency)const noexcept{
        if(frequency<=0)return 0;const auto threshold=frequency/125+(frequency%125!=0); // ceil(8 ms)
        const auto longSpan=[&](OutputPoint begin,OutputPoint end){return Has(begin)&&Has(end)&&qpc[unsigned(end)]>=qpc[unsigned(begin)]&&qpc[unsigned(end)]-qpc[unsigned(begin)]>=threshold;};
        return (longSpan(OutputPoint::AdmissionBegin,OutputPoint::AdmissionEnd)?1u:0u)|
            (longSpan(OutputPoint::PresentBegin,OutputPoint::PresentEnd)?2u:0u)|
            (longSpan(OutputPoint::ExecuteBegin,OutputPoint::ExecuteEnd)?4u:0u)|
            (longSpan(OutputPoint::FenceBegin,OutputPoint::FenceEnd)?8u:0u)|
            (longSpan(OutputPoint::AdmissionBegin,OutputPoint::Finish)?16u:0u);
    }
};
struct OutputGapSnapshot {
    uint64_t incident{},suppressed{};unsigned count{},reasons{};
    std::array<OutputStageRow,7> rows{};
};
// OutputWorker owns this history. No timestamps are sampled here: callers pass
// actual QPC readings, and the valid mask distinguishes unvisited stages.
class OutputHistory {
    std::array<OutputStageRow,32> history_{};
    uint64_t completed_{},iterations_{},observedGaps_{},observedStallIteration_{};
    int64_t lastIncident_{},lastStall_{};bool active_{};
    void CopyRows(OutputGapSnapshot& out)const noexcept{
        const auto count=std::min<uint64_t>(6,completed_);
        for(uint64_t i=completed_-count;i<completed_;++i)out.rows[out.count++]=history_[i%history_.size()];
        if(active_)out.rows[out.count++]=current;
    }
public:
    OutputStageRow current;
    OutputObservation previousAccepted;
    uint64_t incidents{},suppressed{},droppedRows{};
    uint64_t stallIncidents{},stallSuppressed{},stallDroppedRows{};
    void Accepted(const OutputObservation& observation)noexcept{if(observation.accepted)previousAccepted=observation;}
    void Begin(uint64_t sequence,uint32_t phase,int64_t now)noexcept{
        current={};current.iteration=++iterations_;current.sequence=sequence;current.phase=phase;
        current.Mark(OutputPoint::AdmissionBegin,now);active_=true;
    }
    void Finish(int64_t now)noexcept{
        if(!active_)return;current.Mark(OutputPoint::Finish,now);
        history_[completed_++%history_.size()]=current;active_=false;
    }
    bool SnapshotOnGap(uint64_t totalGaps,int64_t now,int64_t frequency,OutputGapSnapshot& out)noexcept{
        if(totalGaps<=observedGaps_)return false;observedGaps_=totalGaps;
        if(incidents&&now-lastIncident_<frequency){++suppressed;return false;}
        lastIncident_=now;out={};out.incident=++incidents;out.suppressed=suppressed;
        CopyRows(out);return true;
    }
    bool SnapshotOnStall(int64_t now,int64_t frequency,OutputGapSnapshot& out)noexcept{
        if(!active_||current.iteration==observedStallIteration_)return false;
        const auto reasons=current.StallReasons(frequency);if(!reasons)return false;
        observedStallIteration_=current.iteration;
        if(stallIncidents&&now-lastStall_<frequency){++stallSuppressed;return false;}
        lastStall_=now;out={};out.incident=++stallIncidents;out.suppressed=stallSuppressed;out.reasons=reasons;
        CopyRows(out);return true;
    }
};
// Every exit (including wait timeout, occlusion or HRESULT unwind) completes
// the diagnostic row; the output loop retains its original control flow.
class OutputIteration {
    OutputHistory& history_;int64_t(*clock_)();
    void(*finished_)(void*,OutputHistory&,int64_t)noexcept;void* context_{};
public:
    OutputIteration(OutputHistory& history,int64_t(*clock)(),uint64_t sequence,uint32_t phase,void(*finished)(void*,OutputHistory&,int64_t)noexcept=nullptr,void* context=nullptr):history_(history),clock_(clock),finished_(finished),context_(context){history_.Begin(sequence,phase,clock_());}
    ~OutputIteration(){const auto now=clock_();history_.current.Mark(OutputPoint::Finish,now);if(finished_)finished_(context_,history_,now);history_.Finish(now);}
};
}
