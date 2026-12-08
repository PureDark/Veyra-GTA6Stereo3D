#include "PairPacing.h"
#include "Nvidia3DVisionOutput.h"
#include "NvidiaStartup.h"

#include "NvidiaEmitter.h"
#include "NvidiaSyncClock.h"
#include "NvidiaScanoutFrames.h"
#include "NvidiaRateHUD.h"
#include "NvidiaSourceGate.h"
#include "NvidiaTelemetry.h"
#include "NvidiaOutputHistory.h"
#include "NvidiaScanoutMMCSS.h"
#include "../Runtime.h"
#ifdef PBZ_VISION_NVIDIA240_TEST
#include "../../tools/tests/Nvidia240Pattern.h"
#endif
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <vector>
#include <algorithm>
#include <cmath>

namespace pbz::stereo::vision {
using Microsoft::WRL::ComPtr;
namespace {
int64_t Tick(){LARGE_INTEGER t{};QueryPerformanceCounter(&t);return t.QuadPart;}
int64_t Frequency(){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return f.QuadPart;}
void Check(HRESULT hr){if(FAILED(hr))throw hr;}
D3D12_RESOURCE_BARRIER Barrier(ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
    D3D12_RESOURCE_BARRIER result{};result.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    result.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};return result;
}
struct Surface {
    ComPtr<ID3D12Resource> texture;
    ComPtr<ID3D12DescriptorHeap> rtv,srv;
    UINT width{},height{};
    DXGI_FORMAT format{};
    ColorEncoding encoding{};
};
struct Recording {
    ID3D12GraphicsCommandList* list{};ComPtr<ID3D12Fence> ticket;uint64_t ticketValue{},ready{},id{};
    int64_t publishedAt{};
    std::shared_ptr<Surface> real;
    std::vector<std::shared_ptr<Surface>> generated;
    PairContentTiming timing;
    uint64_t generation{};
    // For real-only samples without a capture clock, expire them once the
    // display has advanced past their last known source endpoint.
    int64_t missingTimeAfter{-1};
    bool timed{},counted{};
    bool committed{},submitted{},wanted{},reset{},submitting{},signalFailed{};
};
struct Backbuffer {
    ComPtr<ID3D12Resource> image;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    uint64_t fence{};
    std::shared_ptr<Surface> source;
    unsigned eye{};
    bool valid{},blank{};
    uint64_t hudRevision{};
};
using PresentStamp=OutputPresentStamp;
enum class PredictionFailure {None,Transport,Schedule};
const char* PredictionFailureText(PredictionFailure failure){
    return failure==PredictionFailure::Schedule?"NVIDIA 3D Vision: prediction schedule overflow; output and emitter stopped":"NVIDIA 3D Vision: prediction handoff overflow; output and emitter stopped";
}
struct TelemetryRecord {
    enum class Kind {Output,Exposure,SourceMiss,SourceLock,Gap,GapStage,Stall,StallStage,ExposureCommand} kind{};
    int64_t qpc{},frequency{};uint64_t outputDropped{},exposureDropped{};
    struct Output {
        uint64_t presents{},writes{},samples{},gaps{},mismatches{},published{},consumed{},selectedPairs{};
        unsigned bfi{},reservePairs{};double offset{},gameFps{},pairFps{};
        bool recovery{};uint64_t entries{},resumes{},cached{},draws{},real{},generated{},discarded{},noReady{},lockBusy{};
        uint64_t initialBusy{},retryAttempts{},recovered{},maxWaitTicks{},reserveSelections{},poolUnavailable{},orderFallbacks{};
        uint64_t ageSamples{},ageTotalTicks{},ageMaxTicks{},missSuppressed{};
        uint64_t gapIncidents{},gapSuppressed{},gapRowsDropped{};
        uint64_t stallIncidents{},stallSuppressed{},stallRowsDropped{};
        ExposurePredictions::Counts predictions;
        ExposureSchedule::Counts schedule;
        int64_t contentQpc{},targetQpc{};
        uint64_t timelineResyncs{};
    } output;
    struct Exposure {uint64_t serial{},armed{};double offset{},width{},minAge{},maxAge{};bool predicted{};} exposure;
    struct Command {Emitter::CommandTiming timing;int64_t displayed{};uint64_t serial{};uint32_t present{};unsigned eye{};float offset{},width{};HRESULT result{};bool predicted{};} command;
    struct SourceMiss {
        uint64_t completed{},producer{},pending{},submitted{},committed{},wanted{},cpuEligible{},gpuPending{};
        uint64_t currentId{},oldestPublishedId{},noReady{},suppressed{};int64_t oldestAgeTicks=-1;
    } miss;
    struct SourceLock {
        SourceGateOwnerSnapshot initial,final;
        int64_t initialQpc{},finalQpc{};uint64_t iteration{},sequence{},attempts{},waitTicks{},totalFailures{};unsigned phase{};
    } lock;
    struct Gap {
        uint64_t incident{},suppressed{},droppedRows{},totalGaps{};unsigned rowIndex{},rowCount{},reasons{};
        DXGI_FRAME_STATISTICS stats{};UINT previousRefresh{},previousPresent{};PresentStamp stamp;
        HRESULT statsResult{};OutputObservation previousAccepted;
    } gap;
    OutputStageRow stage;
};
using VisionTelemetry=AsyncTelemetry<TelemetryRecord>;
struct State {
    std::mutex gate,statusGate,timingGate;
    std::shared_mutex submissionLifetime;
    std::mutex submissionGate; // producer order only; OutputWorker never takes either submission lock
    std::atomic<HRESULT> submissionFailure{S_OK};
    SourceGateOwnership gateOwnership; // writers hold gate; bounded atomic snapshots require no lock
    ScanoutRecovery recovery;
    int64_t lastDisplay{};
    Snapshot snapshot;
    double fgOutputFps{};
    uint64_t fgSampleAt{};
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGISwapChain4> chain;
    ComPtr<ID3D12Fence> producerFence,consumerFence;
    uint64_t producerValue{},consumerValue{};
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12DescriptorHeap> rtvs;
    std::array<Backbuffer,8> buffers;
    UINT bufferCount{},width{},height{},rtvStep{};
    DXGI_FORMAT outputFormat{};
    DXGI_COLOR_SPACE_TYPE outputSpace=DXGI_COLOR_SPACE_CUSTOM;
    std::vector<std::shared_ptr<Surface>> pool;
    std::vector<Recording> recordings;
    std::shared_ptr<Surface> current;
    PairTimeline timeline;
    uint64_t inputGeneration{},inputEpoch{},inputScene{},displayGeneration{};
    int64_t inputTime{};
    bool inputUsesFG{};
    std::thread output,emitter;
    VisionTelemetry telemetry;
    HANDLE stop{},latency{},gpuEvent{},recoveryWake{};
    std::atomic<bool> running{},black{true},swap{true},usbReady{};
    std::atomic<bool> showRates{};
    RateHUD hud;
    uint64_t hudRevision{};
    std::atomic<bool> emitterGuarded{true};
    ExposureConfirmation confirmation,prediction;
    ExposurePredictions predictions; // timingGate; drained to the emitter's schedule outside the lock
    ExposureSchedule::Counts scheduleCounts; // coherent snapshot under timingGate, final on emitter exit
    std::atomic<PredictionFailure> predictionFailure{PredictionFailure::None};
    std::atomic<uint64_t> confirmedArms{},confirmedExpired{};
    std::atomic<int64_t> lastAuthorization{};
    std::atomic<float> exposureWidth{ExposureTiming::DefaultDuration};
    std::atomic<unsigned> protocol{}; // changed only while the physical scanout session is detached
    std::atomic<unsigned> nvidiaSyncHz{120};
    std::atomic<bool> warming{};
    Cadence cadence; // immutable from Attach until both workers have joined
#ifdef PBZ_VISION_EXPOSURE_PROBE
    bool confirmedExposure=true;
#endif
    bool quarantined{};
    std::atomic<float> offset{ExposureTiming::DefaultOffset};
    std::atomic<int64_t> phaseAnchor{};
    std::atomic<uint64_t> phaseGeneration{};
    std::atomic<uint64_t> writes{},samples{},gaps{},phaseMismatches{};
    std::atomic<uint64_t> unguardedPhaseMismatches{};
    std::atomic<uint64_t> cachedPresents{},gpuDraws{},guardedSyncs{};
    std::atomic<uint64_t> displayedLeft{},displayedRight{};
    std::atomic<uint64_t> discardedSources{},noReadyPairs{},sourceLockBusy{};
    std::atomic<uint64_t> sourceLockInitialBusy{},sourceLockRetryAttempts{},sourceLockRecovered{},sourceLockMaxWaitTicks{};
    std::atomic<uint64_t> reserveSelections{},poolUnavailable{},reserveOrderFallbacks{};
    std::atomic<uint64_t> publishSelectSamples{},publishSelectTotalTicks{},publishSelectMaxTicks{};
    std::atomic<uint64_t> telemetryPublished{},telemetryConsumed{},missSuppressed{};
    int64_t lastMissTelemetry{}; // output thread only; rate-limit empty startup too
    int64_t prefillStarted{};
    unsigned sourceReservePairs{3}; // read once on attach; never changed in flight
    bool scanoutMMCSS=false; // attach-only opt-in CPU scheduling experiment
    bool retainBuffers{};
    int64_t frequency=Frequency();
    std::string emitterFailure; // statusGate; retained until a new attach
    void FailEmitter(const char* stage,DWORD error){
        const auto text="NVIDIA 3D Vision: emitter "+std::string(stage)+" failed (USB "+std::to_string(error)+"); toggle Stereo3D to retry";
        {std::lock_guard lock(statusGate);emitterFailure=text;snapshot.active=snapshot.ready=false;snapshot.failed=true;snapshot.status=text;}
        usbReady=false;running=false;if(stop)SetEvent(stop);if(recoveryWake)SetEvent(recoveryWake);Log(text.c_str());
    }
    void Status(bool active,bool ready,std::string text){std::lock_guard lock(statusGate);
        // An emitter-side overflow may race the output worker's last ready
        // update. Never let that late update reactivate the failed session.
        const auto failure=predictionFailure.load();
        if(active&&failure!=PredictionFailure::None){active=ready=false;text=PredictionFailureText(failure);}
        if(active&&FAILED(submissionFailure.load())){active=ready=false;text="NVIDIA 3D Vision: producer completion tracking failed; resources retained";}
        if(!emitterFailure.empty()){active=ready=false;text=emitterFailure;}
        snapshot.failed=!emitterFailure.empty()||failure!=PredictionFailure::None||FAILED(submissionFailure.load());
        snapshot.active=active;snapshot.ready=ready;snapshot.status=std::move(text);}
};
State& S(){static auto* s=new State;return *s;}
void StampTelemetry(State& s,TelemetryRecord& event){
    event.qpc=Tick();event.frequency=s.frequency;
    event.outputDropped=s.telemetry.Dropped(0);event.exposureDropped=s.telemetry.Dropped(1);
}
void LogObservation(const TelemetryRecord& e,const char* family,const char* side,const OutputObservation& o,OutputPoint begin,OutputPoint end){
    char row[1024]{};const auto& r=e.stage;
    sprintf_s(row,"Native 3D Vision %s observe: incident=%llu index=%u rows=%u qpc=%lld frequency=%lld side=%s iteration=%llu sequence=%llu begin=%lld end=%lld beginValid=%u endValid=%u hr=%08x decision=%s found=%u accepted=%u rawPresentCount=%u rawPresentRefreshCount=%u rawSyncRefreshCount=%u rawSyncQPCTime=%lld rawSyncGPUTime=%lld stampCount=%u stampPhase=%u stampBlank=%u stampGenerated=%u stampImage=%llu stampSequence=%llu",
        family,e.gap.incident,e.gap.rowIndex,e.gap.rowCount,e.qpc,e.frequency,side,r.iteration,r.sequence,r.qpc[unsigned(begin)],r.qpc[unsigned(end)],unsigned(r.Has(begin)),unsigned(r.Has(end)),unsigned(o.result),ObserveDecisionName(o.decision),unsigned(o.found),unsigned(o.accepted),o.stats.PresentCount,o.stats.PresentRefreshCount,o.stats.SyncRefreshCount,o.stats.SyncQPCTime.QuadPart,o.stats.SyncGPUTime.QuadPart,o.stamp.count,o.stamp.phase,unsigned(o.stamp.blank),unsigned(o.stamp.generated),o.stamp.image,o.stamp.sequence);Log(row);
}
void DrainTelemetry(void*,const TelemetryRecord& e){
    // Formatting and Runtime::Log (including its mutex/file I/O) run only here.
    char row[3072]{};const auto qpcMs=double(e.qpc)*1000./double(e.frequency);
    if(e.kind==TelemetryRecord::Kind::Output){const auto& o=e.output;
        sprintf_s(row,"Native 3D Vision: presents=%llu USBWrites=%llu displaySamples=%llu displayGaps=%llu phaseMismatches=%llu published=%llu consumed=%llu BFI=%u offset=%.0f recovery=%u entries=%llu resumes=%llu cached=%llu gpuDraws=%llu shownReal=%llu shownGenerated=%llu discardedSources=%llu noReadyPairs=%llu sourceLockBusy=%llu sourceLockInitialBusy=%llu sourceLockRetryAttempts=%llu sourceLockRecovered=%llu sourceLockMaxActualWaitUs=%.1f gameFps=%.2f pairFps=%.2f SourceReservePairs=%u reserveSelections=%llu poolUnavailable=%llu reserveOrderFallbacks=%llu publishSelectSamples=%llu publishSelectTotalMs=%.3f publishSelectMaxMs=%.3f qpcMs=%.3f telemetryOutputDropped=%llu telemetryExposureDropped=%llu sourceMissSuppressed=%llu gapIncidents=%llu gapSuppressed=%llu gapRowsDropped=%llu stallIncidents=%llu stallSuppressed=%llu stallRowsDropped=%llu predictionPublished=%llu predictionDrained=%llu predictionCleared=%llu predictionOverflow=%llu predictionMaxDepth=%u predictionDepth=%u predictionLocalQueued=%llu predictionLocalDispatched=%llu predictionLocalCleared=%llu predictionLocalObsolete=%llu predictionLocalOverflow=%llu predictionLocalMaxDepth=%u predictionLocalPending=%u selectedPairs=%llu",
            o.presents,o.writes,o.samples,o.gaps,o.mismatches,o.published,o.consumed,o.bfi,o.offset,unsigned(o.recovery),o.entries,o.resumes,o.cached,o.draws,o.real,o.generated,o.discarded,o.noReady,o.lockBusy,o.initialBusy,o.retryAttempts,o.recovered,double(o.maxWaitTicks)*1e6/double(e.frequency),o.gameFps,o.pairFps,o.reservePairs,o.reserveSelections,o.poolUnavailable,o.orderFallbacks,o.ageSamples,double(o.ageTotalTicks)*1000./double(e.frequency),double(o.ageMaxTicks)*1000./double(e.frequency),qpcMs,e.outputDropped,e.exposureDropped,o.missSuppressed,o.gapIncidents,o.gapSuppressed,o.gapRowsDropped,o.stallIncidents,o.stallSuppressed,o.stallRowsDropped,o.predictions.published,o.predictions.drained,o.predictions.cleared,o.predictions.overflow,o.predictions.maxDepth,o.predictions.depth,o.schedule.queued,o.schedule.dispatched,o.schedule.cleared,o.schedule.obsolete,o.schedule.overflow,o.schedule.maxDepth,o.schedule.pending,o.selectedPairs);
        {auto& p=pairpace::Data();const auto used=std::strlen(row);
            sprintf_s(row+used,std::size(row)-used," pairPacing=%u paceCycle=%llu paceReserve=%u paceAdmitted=%llu paceRefills=%llu paceWaitMs=%llu paceTimeouts=%llu contentQpc=%lld targetQpc=%lld timelineResyncs=%llu",unsigned(pairpace::Active()),p.cycle.load(),p.reserve.load(),p.admitted.load(),p.refills.load(),p.waitMs.load(),p.timeouts.load(),o.contentQpc,o.targetQpc,o.timelineResyncs);}
    }else if(e.kind==TelemetryRecord::Kind::Exposure){const auto& x=e.exposure;
        sprintf_s(row,"CONFIRMED_EXPOSURE serial=%llu armed=%llu offsetUs=%.0f widthUs=%.0f vsyncAgeUs=%.0f..%.0f predicted=%u manualTiming=1 qpcMs=%.3f telemetryOutputDropped=%llu telemetryExposureDropped=%llu",
            x.serial,x.armed,x.offset,x.width,x.minAge,x.maxAge,unsigned(x.predicted),qpcMs,e.outputDropped,e.exposureDropped);
    }else if(e.kind==TelemetryRecord::Kind::ExposureCommand){const auto& c=e.command;
        sprintf_s(row,"VISION_USB_COMMAND qpc=%lld frequency=%lld serial=%llu present=%u eye=%u predicted=%u displayed=%lld offsetUs=%.0f widthUs=%.0f begin=%lld packet=%lld end=%lld remainingUs=%.3f hr=%08x telemetryExposureDropped=%llu",
            e.qpc,e.frequency,c.serial,c.present,c.eye,unsigned(c.predicted),c.displayed,c.offset,c.width,c.timing.begin,c.timing.packet,c.timing.end,c.timing.remainingUs,unsigned(c.result),e.exposureDropped);
    }else if(e.kind==TelemetryRecord::Kind::SourceMiss){const auto& m=e.miss;
        sprintf_s(row,"Native 3D Vision source miss: qpcMs=%.3f completedFence=%llu producerFence=%llu pending=%llu submitted=%llu committed=%llu wanted=%llu cpuEligible=%llu gpuPending=%llu currentId=%llu oldestPublishedId=%llu oldestPublicationAgeMs=%.3f noReadyPairs=%llu sourceMissSuppressed=%llu telemetryOutputDropped=%llu telemetryExposureDropped=%llu",
            qpcMs,m.completed,m.producer,m.pending,m.submitted,m.committed,m.wanted,m.cpuEligible,m.gpuPending,m.currentId,m.oldestPublishedId,m.oldestAgeTicks<0?-1.:double(m.oldestAgeTicks)*1000./double(e.frequency),m.noReady,m.suppressed,e.outputDropped,e.exposureDropped);
    }else if(e.kind==TelemetryRecord::Kind::SourceLock){const auto& l=e.lock;const auto& a=l.initial;const auto& b=l.final;
        sprintf_s(row,"Native 3D Vision source lock: qpc=%lld frequency=%lld qpcMs=%.3f iteration=%llu sequence=%llu phase=%u attempts=%llu waitTicks=%llu waitUs=%.3f totalFailures=%llu initialQpc=%lld initialConsistent=%u initialReads=%u initialVersion=%llu initialSerial=%llu initialOwner=%s initialThread=%u initialStage=%s initialEntered=%lld initialStaged=%lld finalQpc=%lld finalConsistent=%u finalReads=%u finalVersion=%llu finalSerial=%llu finalOwner=%s finalThread=%u finalStage=%s finalEntered=%lld finalStaged=%lld telemetryOutputDropped=%llu telemetryExposureDropped=%llu",
            e.qpc,e.frequency,qpcMs,l.iteration,l.sequence,l.phase,l.attempts,l.waitTicks,double(l.waitTicks)*1e6/double(e.frequency),l.totalFailures,l.initialQpc,unsigned(a.consistent),a.attempts,a.version,a.serial,a.consistent?SourceGateOwnerName(a.owner):"unknown",a.thread,a.consistent?SourceGateStageName(a.stage):"unknown",a.entered,a.staged,l.finalQpc,unsigned(b.consistent),b.attempts,b.version,b.serial,b.consistent?SourceGateOwnerName(b.owner):"unknown",b.thread,b.consistent?SourceGateStageName(b.stage):"unknown",b.entered,b.staged,e.outputDropped,e.exposureDropped);
    }else if(e.kind==TelemetryRecord::Kind::Gap){const auto& g=e.gap;const auto& p=g.previousAccepted;
        sprintf_s(row,"Native 3D Vision gap: incident=%llu qpc=%lld frequency=%lld qpcMs=%.3f totalGaps=%llu suppressed=%llu gapRowsDropped=%llu rows=%u rawPresentCount=%u rawPresentRefreshCount=%u rawSyncRefreshCount=%u rawSyncQPCTime=%lld rawSyncGPUTime=%lld previousRefresh=%u previousPresent=%u stampCount=%u stampPhase=%u stampBlank=%u stampGenerated=%u stampImage=%llu stampSequence=%llu rawHr=%08x prevAccepted=%u prevHr=%08x prevPresentCount=%u prevPresentRefreshCount=%u prevSyncRefreshCount=%u prevSyncQPCTime=%lld prevSyncGPUTime=%lld prevStampFound=%u prevStampCount=%u prevStampPhase=%u prevStampBlank=%u prevStampGenerated=%u prevStampImage=%llu prevStampSequence=%llu telemetryOutputDropped=%llu telemetryExposureDropped=%llu",
            g.incident,e.qpc,e.frequency,qpcMs,g.totalGaps,g.suppressed,g.droppedRows,g.rowCount,g.stats.PresentCount,g.stats.PresentRefreshCount,g.stats.SyncRefreshCount,g.stats.SyncQPCTime.QuadPart,g.stats.SyncGPUTime.QuadPart,g.previousRefresh,g.previousPresent,g.stamp.count,g.stamp.phase,unsigned(g.stamp.blank),unsigned(g.stamp.generated),g.stamp.image,g.stamp.sequence,unsigned(g.statsResult),unsigned(p.accepted),unsigned(p.result),p.stats.PresentCount,p.stats.PresentRefreshCount,p.stats.SyncRefreshCount,p.stats.SyncQPCTime.QuadPart,p.stats.SyncGPUTime.QuadPart,unsigned(p.found),p.stamp.count,p.stamp.phase,unsigned(p.stamp.blank),unsigned(p.stamp.generated),p.stamp.image,p.stamp.sequence,e.outputDropped,e.exposureDropped);
    }else if(e.kind==TelemetryRecord::Kind::Stall){const auto& g=e.gap;
        sprintf_s(row,"Native 3D Vision stall: incident=%llu qpc=%lld frequency=%lld qpcMs=%.3f thresholdUs=8000 reasons=%u suppressed=%llu stallRowsDropped=%llu rows=%u privateGaps=%llu telemetryOutputDropped=%llu telemetryExposureDropped=%llu",
            g.incident,e.qpc,e.frequency,qpcMs,g.reasons,g.suppressed,g.droppedRows,g.rowCount,g.totalGaps,e.outputDropped,e.exposureDropped);
    }else{const auto& g=e.gap;const auto& r=e.stage;const auto& t=r.qpc;const auto* family=e.kind==TelemetryRecord::Kind::GapStage?"gap":"stall";
        sprintf_s(row,"Native 3D Vision %s stage: incident=%llu index=%u rows=%u qpc=%lld frequency=%lld iteration=%llu sequence=%llu presentCount=%u phase=%u valid=%08x cached=%u waitedFence=%u admissionResult=%08x fenceResult=%08x requestedFence=%llu completedFence=%llu fenceArmResult=%08x signalFence=%llu signalResult=%08x presentResult=%08x countResult=%08x admissionBegin=%lld admissionEnd=%lld fenceBegin=%lld fenceEnd=%lld observeBeforeBegin=%lld observeBeforeEnd=%lld sourceBegin=%lld sourceEnd=%lld recordBegin=%lld recordEnd=%lld executeBegin=%lld executeEnd=%lld signalBegin=%lld signalEnd=%lld presentBegin=%lld presentEnd=%lld countBegin=%lld countEnd=%lld observeAfterBegin=%lld observeAfterEnd=%lld predictionBegin=%lld predictionEnd=%lld finish=%lld %sRowsDropped=%llu telemetryOutputDropped=%llu telemetryExposureDropped=%llu",
            family,g.incident,g.rowIndex,g.rowCount,e.qpc,e.frequency,r.iteration,r.sequence,r.presentCount,r.phase,r.valid,unsigned(r.cached),unsigned(r.waitedFence),r.admissionResult,r.fenceResult,r.requestedFence,r.completedFence,unsigned(r.fenceArmResult),r.signalFence,unsigned(r.signalResult),unsigned(r.presentResult),unsigned(r.countResult),
            t[0],t[1],t[2],t[3],t[4],t[5],t[6],t[7],t[8],t[9],t[10],t[11],t[12],t[13],t[14],t[15],t[16],t[17],t[18],t[19],t[20],t[21],t[22],family,g.droppedRows,e.outputDropped,e.exposureDropped);
    }
    Log(row);
    if(e.kind==TelemetryRecord::Kind::GapStage||e.kind==TelemetryRecord::Kind::StallStage){
        const auto* family=e.kind==TelemetryRecord::Kind::GapStage?"gap":"stall";
        LogObservation(e,family,"pre",e.stage.before,OutputPoint::ObserveBeforeBegin,OutputPoint::ObserveBeforeEnd);
        LogObservation(e,family,"post",e.stage.after,OutputPoint::ObserveAfterBegin,OutputPoint::ObserveAfterEnd);
    }
}
void FinishTelemetry(void*,const VisionTelemetry::Counts& counts){
    char row[288]{};sprintf_s(row,"Native 3D Vision telemetry stopped: outputAccepted=%llu exposureAccepted=%llu outputDropped=%llu exposureDropped=%llu sinkFailures=%llu",counts.accepted[0],counts.accepted[1],counts.dropped[0],counts.dropped[1],counts.sinkFailures);Log(row);
}
void SourceMissTelemetry(State& s,uint64_t complete){
    const auto now=Tick();
    if(s.lastMissTelemetry&&now-s.lastMissTelemetry<s.frequency){++s.missSuppressed;return;}
    s.lastMissTelemetry=now;
    TelemetryRecord event;event.kind=TelemetryRecord::Kind::SourceMiss;StampTelemetry(s,event);event.qpc=now;
    auto& m=event.miss;m.completed=complete;m.producer=s.producerValue;m.pending=s.recordings.size();
    // selectedFrameId has one writer (OutputWorker); UI readers cannot mutate it.
    m.currentId=s.snapshot.selectedFrameId;m.noReady=s.noReadyPairs.load();m.suppressed=s.missSuppressed.load();
    for(const auto& r:s.recordings){
        m.submitted+=r.submitted;m.committed+=r.committed;m.wanted+=r.wanted;
        if(r.submitted&&r.committed&&r.wanted){++m.cpuEligible;if(r.ready>complete)++m.gpuPending;}
        if(r.wanted&&r.publishedAt&&now>=r.publishedAt&&now-r.publishedAt>m.oldestAgeTicks){m.oldestAgeTicks=now-r.publishedAt;m.oldestPublishedId=r.id;}
    }
    s.telemetry.Push(0,event);
}
void GapTelemetry(State& s,OutputHistory& history,const DXGI_FRAME_STATISTICS& stats,UINT previousRefresh,UINT previousPresent,const PresentStamp& stamp,HRESULT result=S_OK){
    const auto now=Tick();OutputGapSnapshot snapshot;
    if(!history.SnapshotOnGap(s.gaps.load(),now,s.frequency,snapshot))return;
    TelemetryRecord event;event.kind=TelemetryRecord::Kind::Gap;StampTelemetry(s,event);event.qpc=now;
    auto& g=event.gap;g.incident=snapshot.incident;g.suppressed=snapshot.suppressed;g.droppedRows=history.droppedRows;g.totalGaps=s.gaps.load();
    g.rowCount=snapshot.count;g.stats=stats;g.previousRefresh=previousRefresh;g.previousPresent=previousPresent;g.stamp=stamp;
    g.statsResult=result;g.previousAccepted=history.previousAccepted;
    if(!s.telemetry.Push(0,event))++history.droppedRows;
    for(unsigned i=0;i<snapshot.count;++i){
        event.kind=TelemetryRecord::Kind::GapStage;StampTelemetry(s,event);event.qpc=now;g.rowIndex=i;g.droppedRows=history.droppedRows;event.stage=snapshot.rows[i];
        if(!s.telemetry.Push(0,event))++history.droppedRows;
    }
}
void StallTelemetry(void* context,OutputHistory& history,int64_t now)noexcept{
    auto& s=*static_cast<State*>(context);if(!history.current.StallReasons(s.frequency))return;OutputGapSnapshot snapshot;
    if(!history.SnapshotOnStall(now,s.frequency,snapshot))return;
    TelemetryRecord event;event.kind=TelemetryRecord::Kind::Stall;StampTelemetry(s,event);event.qpc=now;
    auto& g=event.gap;g.incident=snapshot.incident;g.suppressed=snapshot.suppressed;g.droppedRows=history.stallDroppedRows;
    g.totalGaps=s.gaps.load();g.rowCount=snapshot.count;g.reasons=snapshot.reasons;
    if(!s.telemetry.Push(0,event))++history.stallDroppedRows;
    for(unsigned i=0;i<snapshot.count;++i){
        event.kind=TelemetryRecord::Kind::StallStage;StampTelemetry(s,event);event.qpc=now;g.rowIndex=i;g.droppedRows=history.stallDroppedRows;event.stage=snapshot.rows[i];
        if(!s.telemetry.Push(0,event))++history.stallDroppedRows;
    }
}
bool ConfirmedMode(){
#ifdef PBZ_VISION_EXPOSURE_PROBE
    return S().confirmedExposure;
#else
    return true;
#endif
}
bool RecentAuthorization(){auto& s=S();const auto t=s.lastAuthorization.load();return s.usbReady.load()&&t&&Tick()-t<s.frequency/30;}
std::shared_ptr<Surface> Allocate(State& s,UINT width,UINT height,DXGI_FORMAT format,ColorEncoding encoding,size_t capacity=12){
    s.gateOwnership.Stage(SourceGateStage::AllocateSearch,Tick());
    for(auto& surface:s.pool)if(surface.use_count()==1&&surface->width==width&&surface->height==height&&surface->format==format&&surface->encoding==encoding)return surface;
    if(s.pool.size()>=capacity){
        s.gateOwnership.Stage(SourceGateStage::AllocateRelease,Tick());
        std::erase_if(s.pool,[&](const auto& p){return p.use_count()==1&&(p->width!=width||p->height!=height||p->format!=format||p->encoding!=encoding);});
        if(s.pool.size()>=capacity){++s.poolUnavailable;return {};}
    }
    s.gateOwnership.Stage(SourceGateStage::AllocateResource,Tick());
    auto p=std::make_shared<Surface>();p->width=width;p->height=height;p->format=format;p->encoding=encoding;
    D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;desc.Width=width;desc.Height=height;
    desc.DepthOrArraySize=desc.MipLevels=1;desc.SampleDesc.Count=1;desc.Format=format;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    Check(s.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&p->texture)));
    s.gateOwnership.Stage(SourceGateStage::AllocateDescriptors,Tick());
    D3D12_DESCRIPTOR_HEAP_DESC views{};views.NumDescriptors=1;views.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    Check(s.device->CreateDescriptorHeap(&views,IID_PPV_ARGS(&p->rtv)));
    s.device->CreateRenderTargetView(p->texture.Get(),nullptr,p->rtv->GetCPUDescriptorHandleForHeapStart());
    views.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;views.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    Check(s.device->CreateDescriptorHeap(&views,IID_PPV_ARGS(&p->srv)));
    s.device->CreateShaderResourceView(p->texture.Get(),nullptr,p->srv->GetCPUDescriptorHandleForHeapStart());
    s.gateOwnership.Stage(SourceGateStage::AllocatePoolInsert,Tick());s.pool.push_back(p);return p;
}
void Pipeline(State& s,DXGI_FORMAT format){
    ComPtr<ID3DBlob> vs,ps,error;
    const auto shader=std::string(ScanoutShader)+RateHUDShader;
    Check(D3DCompile(shader.data(),shader.size(),nullptr,nullptr,nullptr,"VS","vs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&vs,&error));
    Check(D3DCompile(shader.data(),shader.size(),nullptr,nullptr,nullptr,"PS","ps_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&ps,&error));
    D3D12_DESCRIPTOR_RANGE range{};range.RangeType=D3D12_DESCRIPTOR_RANGE_TYPE_SRV;range.NumDescriptors=1;
    D3D12_ROOT_PARAMETER params[2]{};params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;params[0].DescriptorTable={1,&range};params[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;params[1].Constants={0,0,12};params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxLOD=D3D12_FLOAT32_MAX;sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_ROOT_SIGNATURE_DESC root{};root.NumParameters=2;root.pParameters=params;root.NumStaticSamplers=1;root.pStaticSamplers=&sampler;root.Flags=D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> blob;Check(D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error));
    Check(s.device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&s.root)));
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};pso.pRootSignature=s.root.Get();pso.VS={vs->GetBufferPointer(),vs->GetBufferSize()};pso.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
    pso.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;pso.SampleMask=UINT_MAX;
    pso.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;pso.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;pso.RasterizerState.DepthClipEnable=TRUE;
    pso.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;pso.NumRenderTargets=1;pso.RTVFormats[0]=format;pso.SampleDesc.Count=1;
    Check(s.device->CreateGraphicsPipelineState(&pso,IID_PPV_ARGS(&s.pipeline)));
}
void DrawEye(State& s,ID3D12GraphicsCommandList* commands,const Surface& source,unsigned eye,D3D12_CPU_DESCRIPTOR_HANDLE rtv){
    auto barrier=Barrier(source.texture.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);commands->ResourceBarrier(1,&barrier);
    commands->SetPipelineState(s.pipeline.Get());commands->SetGraphicsRootSignature(s.root.Get());
    ID3D12DescriptorHeap* heaps[]{source.srv.Get()};commands->SetDescriptorHeaps(1,heaps);
    commands->SetGraphicsRootDescriptorTable(0,source.srv->GetGPUDescriptorHandleForHeapStart());
    std::array<unsigned,12> view{eye,unsigned(source.encoding),s.hud.scale,s.hud.enabled};
    std::copy(s.hud.text.begin(),s.hud.text.end(),view.begin()+4);
    commands->SetGraphicsRoot32BitConstants(1,UINT(view.size()),view.data(),0);
    D3D12_VIEWPORT viewport{0,0,float(s.width),float(s.height),0,1};D3D12_RECT rect{0,0,LONG(s.width),LONG(s.height)};
    commands->RSSetViewports(1,&viewport);commands->RSSetScissorRects(1,&rect);commands->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
    commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);commands->DrawInstanced(3,1,0,0);
    std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);commands->ResourceBarrier(1,&barrier);
}
// Only atomic state/events are touched; callable by either worker without a
// lock. Retain all GPU/USB resources for Detach joins and GPU retirement.
HRESULT StopPrediction(State& s,PredictionFailure failure){
    auto expected=PredictionFailure::None;s.predictionFailure.compare_exchange_strong(expected,failure);
    s.running=false;if(s.stop)SetEvent(s.stop);if(s.recoveryWake)SetEvent(s.recoveryWake);
    return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
}
// Caller holds timingGate. Overflow is an explicit failure, never an overwrite.
HRESULT PublishPrediction(State& s,const ExposurePrediction& clock,UINT count,unsigned phase,bool blank,uint64_t image){
    if(s.warming.load()||!s.usbReady.load())return S_FALSE;
    if(!clock.Submit(count,phase,blank,image,double(s.frequency),s.prediction,s.cadence))return S_FALSE;
    if(ConfirmedMode()&&ExposureTiming::Offset(s.offset.load())<0&&!s.predictions.Push(s.prediction)){
        return StopPrediction(s,PredictionFailure::Transport);
    }
    if(s.recoveryWake)SetEvent(s.recoveryWake);return S_OK;
}
HRESULT PrepareExposure(State& s,ExposureSchedule& schedule,const ExposurePredictions::Batch& batch,unsigned count,
    const ExposureConfirmation& latest,bool predicted,float offset,int64_t now,ExposureConfirmation& confirmed,int64_t& wake){
    // Fixed local storage also bounds sustained USB backpressure after the
    // shared transport has been drained. A failure never discards an old eye
    // to make room, and Next's mailbox fallback must obey the same bound.
    for(unsigned i=0;i<count;++i)if(!schedule.Queue(batch[i]))return StopPrediction(s,PredictionFailure::Schedule);
    const bool ready=schedule.Next(latest,predicted,offset,now,s.frequency,confirmed,wake);
    if(schedule.Read().overflow)return StopPrediction(s,PredictionFailure::Schedule);
    return ready?S_OK:S_FALSE;
}
bool WarmNvidia240(State& s,Emitter& emitter){
    struct StartupIO {
        State& s;Emitter& emitter;HANDLE timer;
        int64_t Frequency()const{return s.frequency;}
        int64_t Now()const{return Tick();}
        bool Wait(int64_t target){
            while(s.running){
                const auto remaining=target-Tick();if(remaining<=0)return true;
                LARGE_INTEGER due{};due.QuadPart=-std::max<int64_t>(1,remaining*10000000/s.frequency);
                if(!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE))return false;
                HANDLE handles[]{s.stop,timer};
                if(WaitForMultipleObjects(2,handles,FALSE,INFINITE)!=WAIT_OBJECT_0+1)return false;
            }
            return false;
        }
        bool Rate(unsigned hz){
            if(!s.running||!emitter.SetSyncRate(hz))return false;
            s.Status(true,false,"NVIDIA 3D Vision: starting glasses / "+std::to_string(hz)+" Hz");
            char row[160]{};sprintf_s(row,"NVIDIA240_STARTUP rate=%u qpc=%lld frequency=%lld",hz,Tick(),s.frequency);Log(row);
            return true;
        }
        bool Eye(unsigned eye,int64_t target){
            // The wake sequence uses a known 3 ms exposure; steady state keeps
            // the user's independent 240 Hz exposure and VSync offset.
            return s.running&&SUCCEEDED(emitter.ConfirmedEye(eye^unsigned(!s.swap.load()),target,0,3000.f));
        }
    };
    const auto timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    if(!timer)return false;
    StartupIO io{s,emitter,timer};
    // Controls may still be applying a menu/physical protocol transition.
    // Do not count gated (unsent) AA commands as a second of waking glasses.
    const auto deadline=Tick()+s.frequency*2;
    bool enabled=false;
    while(s.running&&Tick()<deadline){
        if(emitter.SyncEnabled()){enabled=true;break;}
        if(emitter.Error()!=ERROR_RETRY||!io.Wait(Tick()+s.frequency/200))break;
    }
    const bool ok=enabled&&StartNvidia240(io);
    CloseHandle(timer);
    if(ok){
        std::lock_guard lock(s.timingGate);
        s.confirmation={};s.prediction={};s.predictions={};s.scheduleCounts={};
        s.warming=false;
        Log("NVIDIA240_STARTUP complete: 200 Hz x 1 s -> 220 Hz x 1 s -> 240 Hz; VSync synchronization resumed");
    }
    return ok;
}
void ConfirmedSyncWorker(){
    auto& s=S();SetThreadDescription(GetCurrentThread(),L"PBZ VSync shutter sync");SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_HIGHEST);
    Emitter emitter;
    if(!emitter.Open(s.cadence.protocol,s.cadence.Nvidia240()?200u:s.cadence.SyncHz())){s.FailEmitter("open",emitter.Error());return;}
    if(!emitter.SupportsConfirmedExposure()){s.FailEmitter("capability",emitter.Error());return;}
    if(!emitter.SetBlanked(true)){s.FailEmitter("guard",emitter.Error());return;}
    if(!emitter.ConfigureConfirmedExposure()){s.FailEmitter("configuration",emitter.Error());return;}
    if(s.cadence.Nvidia240()&&!WarmNvidia240(s,emitter)){
        emitter.SetBlanked(true);
        if(s.running)s.FailEmitter("240 Hz startup",emitter.Error());
        return;
    }
    s.usbReady=true;s.emitterGuarded=false;
    {char row[192]{};sprintf_s(row,"Stereo emitter cadence: protocol=%s outputHz=%u syncHz=%u perEyeHz=%u BFI=%u opticalAcceptance=NOT_MEASURED",s.cadence.Xpand()?"XPAND":"NVIDIA",s.cadence.OutputHz(),s.cadence.SyncHz(),s.cadence.SyncHz()/2,unsigned(!s.cadence.SingleRefresh()&&s.black.load()));Log(row);}
    uint64_t serial{},armed{};double minAge=1e9,maxAge{};ExposureSchedule schedule;
    const auto timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    while(s.running){
        float offset{};bool predicted{};ExposurePredictions::Batch predictions;unsigned predictionCount{};
        ExposureConfirmation latest,confirmed;
        {std::lock_guard lock(s.timingGate);offset=ExposureTiming::Offset(s.offset.load());predicted=offset<0;
            s.scheduleCounts=schedule.Read();latest=predicted?s.prediction:s.confirmation;predictionCount=s.predictions.Take(predicted,predictions);}
        if(!s.running.load())break;
        int64_t wake{};
        const auto prepared=PrepareExposure(s,schedule,predictions,predictionCount,latest,predicted,offset,Tick(),confirmed,wake);
        if(FAILED(prepared)){s.Status(false,false,PredictionFailureText(s.predictionFailure.load()));break;}
        if(prepared==S_FALSE){
            HANDLE wait[]{s.stop,s.recoveryWake,timer};DWORD count=2;
            if(wake){
                LARGE_INTEGER due{};due.QuadPart=-std::max<int64_t>(1,(wake-Tick())*10000000/s.frequency);
                if(!timer||!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)){
                    s.FailEmitter("prediction timer",GetLastError());break;
                }
                count=3;
            }
            if(WaitForMultipleObjects(count,wait,FALSE,100)==WAIT_OBJECT_0)break;
            continue;
        }
        if(!s.running.load())break;
        serial=confirmed.serial;
        // Negative offsets arm the queued eye before its predicted first
        // VSync; positive offsets retain the actual displayed timestamp.
        // Neither exposure is clipped or expired against the next eye.
        const auto width=s.exposureWidth.load();
        const auto age=double(Tick()-confirmed.displayed)*1e6/double(s.frequency);minAge=std::min(minAge,age);maxAge=std::max(maxAge,age);
        // The legacy free-running protocol's delay required the opposite eye
        // parity. Confirmed commands address the displayed eye directly; keep
        // the existing user's swap setting while removing that compensation.
        const auto hr=emitter.ConfirmedEye(confirmed.eye^unsigned(!s.swap.load()),confirmed.displayed,offset,width);
        // Use the existing asynchronous telemetry queue. No formatting, file
        // I/O, extra USB operation or timing policy change on this worker.
        {TelemetryRecord event;event.kind=TelemetryRecord::Kind::ExposureCommand;StampTelemetry(s,event);
            event.command={emitter.LastCommandTiming(),confirmed.displayed,confirmed.serial,confirmed.exposurePresent,
                confirmed.eye^unsigned(!s.swap.load()),offset,width,hr,predicted};s.telemetry.Push(1,event);}
        if(FAILED(hr)){s.FailEmitter("exposure",emitter.Error());break;}
        ++armed;s.lastAuthorization=Tick();
        s.confirmedArms=armed;
        s.writes=emitter.Writes();
        if(armed%120==0){TelemetryRecord event;event.kind=TelemetryRecord::Kind::Exposure;StampTelemetry(s,event);
            event.exposure={serial,armed,double(offset),double(width),minAge,maxAge,predicted};s.telemetry.Push(1,event);minAge=1e9;maxAge=0;}
    }
    {std::lock_guard lock(s.timingGate);s.scheduleCounts=schedule.Read();}
    if(timer)CloseHandle(timer);
    emitter.SetBlanked(true);s.emitterGuarded=true;s.usbReady=false;
    char row[192]{};sprintf_s(row,"CONFIRMED_EXPOSURE stopped serial=%llu armed=%llu manualTiming=1 opticalAcceptance=NOT_MEASURED",serial,armed);Log(row);
}
#ifdef PBZ_VISION_EXPOSURE_PROBE
void LegacySyncWorker(){
    auto& s=S();SetThreadDescription(GetCurrentThread(),L"PBZ legacy USB sync test");SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_HIGHEST);
    Emitter emitter;
    if(!emitter.Open()){s.Status(true,false,"NVIDIA 3D Vision: emitter open failed ("+std::to_string(emitter.Error())+")");return;}
    char timing[160]{};sprintf_s(timing,"Native 3D Vision emitter initialized: syncHz=120 openDurationUs=%.3f openDelayUs=0",Emitter::OpenDurationMicroseconds);Log(timing);
    // Apply the known off waveform before any eye command. Merely stopping
    // USB writes is not a verified way to close both lenses.
    bool blanked=true;
    if(!emitter.SetBlanked(true)){s.Status(true,false,"NVIDIA 3D Vision: cannot guard emitter");return;}
    s.usbReady=true;
    const auto timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    SyncClock clock;uint64_t skipped{},late{},commands{},generation{};int64_t lastWrite{};unsigned warmup=2;
    double minInterval=1e9,maxInterval=0;
    while(s.running){
        int64_t anchor;uint64_t observedGeneration;
        {std::lock_guard lock(s.timingGate);anchor=s.phaseAnchor;observedGeneration=s.phaseGeneration;}
        if(!anchor){if(WaitForSingleObject(s.stop,5)==WAIT_OBJECT_0)break;continue;}
        const double base=double(anchor)+double(s.offset.load())*double(s.frequency)/1e6;
        const auto now=Tick();
        if(!clock.initialized||generation!=observedGeneration){
            // Re-acquire only after guarded, consecutive actual scanout. The
            // next command is in the future, never a burst of overdue eyes.
            clock.Start(double(now),base,double(s.frequency));generation=observedGeneration;warmup=2;
        }
        else clock.Adjust(base,double(s.frequency)*50./1e6);
        skipped+=clock.SkipLate(double(now));
        const auto due=int64_t(clock.next);
        // Wake a little early, then finish against QPC. A late OS timer must
        // not add its full jitter to the shutter's short exposure window.
        if(timer){LARGE_INTEGER timeout{};timeout.QuadPart=-std::max<int64_t>(1,(due-now-s.frequency/4000)*10000000/s.frequency);
            SetWaitableTimer(timer,&timeout,0,nullptr,nullptr,FALSE);HANDLE handles[]{s.stop,timer,s.recoveryWake};
            const auto wake=WaitForMultipleObjects(3,handles,FALSE,100);
            if(wake==WAIT_OBJECT_0+2){
                // Display feedback can request protection between USB sync
                // deadlines. Do not wait another 8.33 ms before closing.
                if(!blanked){if(!emitter.SetBlanked(true))break;blanked=true;s.emitterGuarded=true;}
                continue;
            }
            if(wake!=WAIT_OBJECT_0+1)continue;}
        else if(WaitForSingleObject(s.stop,DWORD(std::max<int64_t>(1,(due-now)*1000/s.frequency)))==WAIT_OBJECT_0)break;
        while(s.running&&Tick()<due)YieldProcessor();
        if(!s.running)break;
        // Skip missed deadlines rather than bunching stale USB eye commands.
        const auto actual=Tick();
        if(actual-due>s.frequency/240){
            ++late;skipped+=clock.SkipLate(double(actual));
            {std::lock_guard lock(s.timingGate);s.recovery.Trip();}
            if(!blanked){if(!emitter.SetBlanked(true))break;blanked=true;s.emitterGuarded=true;}
            continue;
        }
        bool guard;
        {std::lock_guard lock(s.timingGate);
            // Runs even when OutputWorker is blocked in Present/GPU retirement.
            // Two refreshes tolerate the normal DXGI feedback pipeline; older
            // observations cannot authorize opening a lens for new content.
            if(!s.lastDisplay||actual-s.lastDisplay>s.frequency/120)s.recovery.Trip();
            guard=s.recovery.active||generation!=s.phaseGeneration.load()||warmup!=0;
        }
        if(guard!=blanked){
            if(!emitter.SetBlanked(guard)){s.Status(true,false,"NVIDIA 3D Vision: emitter guard write failed");break;}
            blanked=guard;s.emitterGuarded=guard;
        }
        if(guard)++s.guardedSyncs;
        if(lastWrite){const auto us=double(actual-lastWrite)*1e6/double(s.frequency);minInterval=std::min(minInterval,us);maxInterval=std::max(maxInterval,us);}
        if(!emitter.Eye(clock.eye^unsigned(s.swap.load()))){s.Status(true,false,"NVIDIA 3D Vision: USB write failed ("+std::to_string(emitter.Error())+")");break;}
        if(warmup)--warmup;
        lastWrite=actual;s.writes=emitter.Writes();clock.Advance();++commands;
        if(commands%600==0){char row[320]{};sprintf_s(row,"Native 3D Vision USB: commands=%llu minIntervalUs=%.1f maxIntervalUs=%.1f late=%llu skipped=%llu guarded=%llu blanked=%u",commands,minInterval,maxInterval,late,skipped,s.guardedSyncs.load(),unsigned(blanked));Log(row);minInterval=1e9;maxInterval=0;}
    }
    emitter.SetBlanked(true);s.emitterGuarded=true;s.usbReady=false;if(timer)CloseHandle(timer);
}
#endif
#ifdef PBZ_VISION_NVIDIA240_TEST
void SweepSyncWorker(){
    auto& s=S();SetThreadDescription(GetCurrentThread(),L"NVIDIA frequency sweep");SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_HIGHEST);
    Emitter emitter;
    if(!emitter.Open(0)||!emitter.SupportsConfirmedExposure()||!emitter.SetBlanked(true)||!emitter.ConfigureConfirmedExposure()){
        s.Status(true,false,"NVIDIA sweep: emitter initialization failed");return;
    }
    if(s.cadence.Nvidia240()&&!WarmNvidia240(s,emitter)){
        emitter.SetBlanked(true);s.Status(true,false,"NVIDIA sweep: 240 Hz startup interrupted");return;
    }
    const double period=double(s.frequency)/NvidiaTestSyncHz;
    double next=double(Tick())+period*2;unsigned eye{};uint64_t armed{};nv240::sweepSkips=0;
    s.usbReady=true;s.emitterGuarded=false;
    const auto timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
    if(!timer){s.usbReady=false;s.Status(true,false,"NVIDIA sweep: timer unavailable");return;}
    char start[160]{};sprintf_s(start,"NVIDIA_SWEEP start syncHz=%u protocol=NVIDIA field=WHITE vsyncOffsetIgnored=1",NvidiaTestSyncHz);Log(start);
    while(s.running){
        const auto now=Tick();
        if(double(now)>next+period*.5){const auto missed=uint64_t((double(now)-next)/period)+1;next+=double(missed)*period;eye^=unsigned(missed&1);nv240::sweepSkips+=missed;}
        const auto deadline=int64_t(next)-s.frequency/1000; // Arm about 1 ms ahead.
        if(now<deadline){
            LARGE_INTEGER due{};due.QuadPart=-std::max<int64_t>(1,(deadline-now)*10000000/s.frequency);
            if(!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE))break;
            HANDLE handles[]{s.stop,timer};if(WaitForMultipleObjects(2,handles,FALSE,100)!=WAIT_OBJECT_0+1)break;continue;
        }
        if(FAILED(emitter.ConfirmedEye(eye^unsigned(!s.swap.load()),int64_t(std::llround(next)),0,s.exposureWidth.load())))break;
        s.lastAuthorization=Tick();s.confirmedArms=++armed;s.writes=emitter.Writes();eye^=1;next+=period;
    }
    emitter.SetBlanked(true);s.emitterGuarded=true;s.usbReady=false;CloseHandle(timer);
    char end[160]{};sprintf_s(end,"NVIDIA_SWEEP stopped syncHz=%u arms=%llu missedDeadlines=%llu",NvidiaTestSyncHz,armed,nv240::sweepSkips.load());Log(end);
}
#endif
void SyncWorker(){
#ifdef PBZ_VISION_NVIDIA240_TEST
    if(nv240::sweep.load()){SweepSyncWorker();return;}
#endif
#ifdef PBZ_VISION_EXPOSURE_PROBE
    if(!S().confirmedExposure){LegacySyncWorker();return;}
#endif
    ConfirmedSyncWorker();
}

enum class SourceUpdate { Repeat, Real, Generated };
void RecordSourceGateRetry(State& s,const SourceGateRetry& retry){
    if(!retry.initialBusy)return;
    ++s.sourceLockInitialBusy;s.sourceLockRetryAttempts+=retry.attempts;
    if(retry.recovered)++s.sourceLockRecovered;else ++s.sourceLockBusy;
    // OutputWorker is the only writer; keep actual elapsed QPC, including any
    // preemption, rather than clamping the diagnostic to the active budget.
    s.sourceLockMaxWaitTicks=std::max(s.sourceLockMaxWaitTicks.load(),retry.waitTicks);
}
void SourceLockTelemetry(State& s,const SourceGateRetry& retry,const SourceGateOwnerSnapshot& initial,int64_t initialQpc,unsigned phase,uint64_t iteration,uint64_t sequence){
    if(!retry.initialBusy||retry.recovered)return;
    TelemetryRecord event;event.kind=TelemetryRecord::Kind::SourceLock;StampTelemetry(s,event);auto& l=event.lock;
    l.initial=initial;l.initialQpc=initialQpc;l.finalQpc=Tick();l.final=s.gateOwnership.Read();
    l.phase=phase;l.iteration=iteration;l.sequence=sequence;l.attempts=retry.attempts;l.waitTicks=retry.waitTicks;l.totalFailures=s.sourceLockBusy.load();
    s.telemetry.Push(0,event); // OutputWorker only; producer owners never push/log
}
void LogScanoutMMCSS(const ScanoutMMCSSStatus& m,bool stopping){
    char row[1024]{};sprintf_s(row,"Native 3D Vision MMCSS: event=%s requested=%u workerTid=%u task=Games taskIndex=%u requestedAVRTPriority=%d processClass=%u requestedBaselinePriority=%d baselineSet=%u baselineError=%u baselineReadback=%d baselineRestored=%u restoreError=%u registered=%u prioritySet=%u loadError=%u resolveError=%u missingExport=%s registrationError=%u priorityError=%u revertAttempted=%u reverted=%u revertError=%u wrongThread=%u unloadAttempted=%u unloaded=%u unloadError=%u moduleRetained=%u effectivePriority=unmeasured",
        stopping?"stop":"start",unsigned(m.requested),m.threadId,m.taskIndex,int(AVRT_PRIORITY_HIGH),m.processClass,THREAD_PRIORITY_HIGHEST,unsigned(m.baselineSet),m.baselineError,m.baselineReadback,unsigned(m.baselineRestored),m.restoreError,unsigned(m.registered),unsigned(m.prioritySet),m.loadError,m.resolveError,m.missingExport,m.registrationError,m.priorityError,unsigned(m.revertAttempted),unsigned(m.reverted),m.revertError,unsigned(m.wrongThread),unsigned(m.unloadAttempted),unsigned(m.unloaded),m.unloadError,unsigned(m.moduleRetained));Log(row);
}
SourceUpdate SelectTimedSource(State& s,uint64_t complete,uint64_t generation,int64_t display){
    const auto eligible=[&](const Recording& r){return r.timed&&!r.submitting&&!r.signalFailed&&r.submitted&&r.committed&&r.wanted&&r.ready<=complete&&r.generation==generation;};
    int64_t oldest{},newest{},interval{};
    unsigned arrivals{};bool generatedArrival{};
    for(const auto& r:s.recordings)if(eligible(r)){
        if(r.timing.current>s.timeline.observedNewest){
            if(r.real)++arrivals;
            for(const auto& image:r.generated)if(image){++arrivals;generatedArrival=true;}
        }
        if(r.timing.current>newest){newest=r.timing.current;interval=r.timing.Interpolated()?r.timing.current-r.timing.previous:0;}
        const auto include=[&](int64_t t){if(t>0&&(!oldest||t<oldest))oldest=t;};
        if(r.real)include(r.timing.current);
        for(unsigned i=0;i<r.generated.size();++i)if(r.generated[i])include(r.timing.Generated(i,unsigned(r.generated.size())));
    }
    if(!oldest)return SourceUpdate::Repeat;
    const auto period=std::max<int64_t>(1,s.frequency*s.cadence.PairRefreshes()/s.cadence.OutputHz());
    s.timeline.Target(display,period,oldest,newest,interval,generation,arrivals,generatedArrival);
    const auto retire=[&]{
        for(auto& r:s.recordings)if(eligible(r)){
            const auto release=[&](std::shared_ptr<Surface>& surface,int64_t time){if(surface&&time<=s.timeline.selected){surface.reset();++s.discardedSources;}};
            release(r.real,r.timing.current);
            for(unsigned i=0;i<r.generated.size();++i)release(r.generated[i],r.timing.Generated(i,unsigned(r.generated.size())));
        }
        std::erase_if(s.recordings,[&](const Recording& r){return eligible(r)&&!r.real&&std::none_of(r.generated.begin(),r.generated.end(),[](const auto& p){return bool(p);});});
    };
    // Include the current image in the nearest-time comparison. A future image
    // must not be pulled early merely because its GPU work has already finished.
    int64_t best=s.timeline.selected;Recording* record=nullptr;std::shared_ptr<Surface>* image=nullptr;bool generated=false;
    for(auto& r:s.recordings)if(eligible(r)){
        const auto consider=[&](std::shared_ptr<Surface>& surface,int64_t time,bool gen){
            if(surface&&time>0&&s.timeline.Better(time,best,period)){best=time;record=&r;image=&surface;generated=gen;}
        };
        consider(r.real,r.timing.current,false);
        for(unsigned i=0;i<r.generated.size();++i)consider(r.generated[i],r.timing.Generated(i,unsigned(r.generated.size())),true);
    }
    if(!image){retire();++s.noReadyPairs;std::lock_guard lock(s.statusGate);++s.snapshot.repeatedOutputs;return SourceUpdate::Repeat;}
    s.current=std::move(*image);s.timeline.selected=best;
    if(!record->counted){
        record->counted=true;
        if(record->publishedAt){const auto age=Tick()-record->publishedAt;if(age>=0){++s.publishSelectSamples;s.publishSelectTotalTicks+=uint64_t(age);s.publishSelectMaxTicks=std::max(s.publishSelectMaxTicks.load(),uint64_t(age));}}
        std::lock_guard lock(s.statusGate);++s.snapshot.consumed;++s.telemetryConsumed;
    }
    {std::lock_guard lock(s.statusGate);s.snapshot.selectedFrameId=record->id;}
    // Retire skipped timestamps only after their producer fence. Backbuffers
    // retain their own references until scanout completes, so no extra copy.
    retire();
    return generated?SourceUpdate::Generated:SourceUpdate::Real;
}
SourceUpdate SelectSource(State& s,int64_t display=0){
    const auto complete=s.producerFence->GetCompletedValue();
    if(complete==UINT64_MAX)throw DXGI_ERROR_DEVICE_REMOVED;
    // Release canceled recordings only after GPU completion.
    std::erase_if(s.recordings,[&](const Recording& r){return !r.submitting&&!r.signalFailed&&r.reset&&!r.committed&&(!r.submitted||r.ready<=complete);});
    const auto ready=[&](const Recording& r){return !r.submitting&&!r.signalFailed&&r.submitted&&r.committed&&r.wanted&&r.ready<=complete;};
    auto generation=s.displayGeneration;
    for(const auto& r:s.recordings)if(ready(r))generation=std::max(generation,r.generation);
    s.displayGeneration=generation;
    // A dropped Present notification must not pin a completed, superseded
    // recording forever. Its real endpoint bounds every generated timestamp.
    std::erase_if(s.recordings,[&](const Recording& r){
        return !r.submitting&&!r.signalFailed&&r.submitted&&r.ready<=complete&&
            (r.generation<generation||(s.timeline.initialized&&r.generation==s.timeline.generation&&
                ((r.timed&&r.timing.current<=s.timeline.selected)||
                 (r.missingTimeAfter>=0&&r.missingTimeAfter<s.timeline.selected))));
    });
    for(const auto& r:s.recordings)if(ready(r)&&r.timed)return SelectTimedSource(s,complete,generation,display?display:Tick());
    // Real-only output keeps its existing display-paced producer/reserve policy.
    auto selected=s.recordings.end();
    std::array<decltype(selected),4> newest{selected,selected,selected,selected};
    uint64_t eligible{},previousReady{};bool ordered=true,hasGenerated=false;
    const auto eligibleSource=[&](const Recording& r){return !r.submitting&&!r.signalFailed&&r.submitted&&r.committed&&r.wanted&&r.ready<=complete;};
    for(auto it=s.recordings.begin();it!=s.recordings.end();++it)
        if(eligibleSource(*it)){
            if(eligible&&it->ready<=previousReady)ordered=false;
            previousReady=it->ready;newest[3]=newest[2];newest[2]=newest[1];newest[1]=newest[0];newest[0]=it;selected=it;++eligible;hasGenerated|=!it->generated.empty();
        }
    const bool paced=pairpace::Active();
    if(paced){
        pairpace::Data().reserve=unsigned(eligible>0?eligible-1:0);
        if(!s.current&&eligible<2){
            if(!s.prefillStarted)s.prefillStarted=Tick();
            if(Tick()-s.prefillStarted<s.frequency/20)return SourceUpdate::Repeat;
        }
    }
    if(selected==s.recordings.end()){++s.noReadyPairs;SourceMissTelemetry(s,complete);std::lock_guard lock(s.statusGate);++s.snapshot.repeatedOutputs;return SourceUpdate::Repeat;}
    if(s.sourceReservePairs&&eligible>=2&&!hasGenerated){
        // Keep at most the requested three newest ready surfaces. With fewer
        // available, immediately consume the oldest instead of waiting to fill.
        if(ordered){selected=newest[std::min<uint64_t>(std::min(paced?1u:s.sourceReservePairs,3u),eligible-1)];++s.reserveSelections;}
        else ++s.reserveOrderFallbacks;
    }
    const auto selectedReady=selected->ready;
    // Only count eligible sources actually erased below, not retained newest
    // sources or canceled/unpublished recordings sharing the retirement range.
    uint64_t discarded{};
    for(const auto& r:s.recordings)
        if(&r!=&*selected&&eligibleSource(r)&&r.ready<=selectedReady)++discarded;
    s.discardedSources+=discarded;
    if(selected->publishedAt){
        const auto elapsed=Tick()-selected->publishedAt;
        if(elapsed>=0){++s.publishSelectSamples;s.publishSelectTotalTicks+=uint64_t(elapsed);
            s.publishSelectMaxTicks=std::max(s.publishSelectMaxTicks.load(),uint64_t(elapsed));}
    }
    s.current=std::move(selected->real);
    {std::lock_guard lock(s.statusGate);++s.snapshot.consumed;++s.telemetryConsumed;s.snapshot.selectedFrameId=selected->id;}
    const auto update=SourceUpdate::Real;
    std::erase_if(s.recordings,[&](const Recording& r){return !r.submitting&&!r.signalFailed&&r.submitted&&r.ready<=selectedReady;});
    return update;
}
void OutputWorker(){
    // Only this thread's physical scanout commands bypass game recording evidence.
    
    auto& s=S();SetThreadDescription(GetCurrentThread(),L"PBZ stereo scanout");ScanoutMMCSS mmcss(s.scanoutMMCSS,LogScanoutMMCSS);
    std::array<PresentStamp,64> stamps{};unsigned stampIndex=0,phase=0;UINT lastRefresh=0,lastPresent=0,lastSubmitted=0;
    OutputHistory history;
    RefreshClock refreshClock;ExposurePrediction predictionClock;int64_t selectedCycle=-1;
    ScanoutFrames shown;ScanoutRecovery telemetryRecovery;
    uint64_t image=0;bool generated=false;
    const auto observe=[&](OutputObservation& observation){
        DXGI_FRAME_STATISTICS stats{};
        const auto hr=s.chain->GetFrameStatistics(&stats);
        const auto found=CaptureOutputObservation(observation,hr,stats,lastRefresh,lastPresent,stamps);
        if(hr==DXGI_ERROR_FRAME_STATISTICS_DISJOINT){shown.Interrupt();predictionClock={};std::lock_guard lock(s.timingGate);s.recovery.Trip();telemetryRecovery=s.recovery;SetEvent(s.recoveryWake);return;}
        // Use the same decision as the raw record: a newer PresentCount can
        // correct the anchor even when refresh and SyncQPC have not changed.
        if(!observation.accepted)return;
        const double displayed=double(stats.SyncQPCTime.QuadPart)+double(int32_t(stats.PresentRefreshCount-stats.SyncRefreshCount))*double(s.frequency)/s.cadence.OutputHz();
        refreshClock.Observe(stats.PresentRefreshCount,displayed,found->phase,double(s.frequency),s.cadence.OutputHz());
        predictionClock.Observe(stats.PresentCount,int64_t(displayed));
        // This epoch measures scanout discontinuities. Confirmed exposure uses
        // each displayed image's own timestamp, not this legacy sync phase.
        ++s.samples;
        if(!found->blank){if(s.cadence.Eye(found->phase))++s.displayedRight;else ++s.displayedLeft;
#ifdef PBZ_VISION_NVIDIA240_TEST
            ++nv240::observed[found->phase&3];
#endif
        }
        if(s.cadence.SyncHz()==120&&!s.cadence.Xpand())pairpace::Observe(found->sequence/4);
        const bool mismatch=!found->blank&&found->phase!=RefreshClock::Phase(refreshClock.slot);
        if(mismatch)++s.phaseMismatches;
        bool missed=false;
        if(lastRefresh&&lastPresent){const auto refreshDelta=stats.PresentRefreshCount-lastRefresh,presentDelta=stats.PresentCount-lastPresent;
            if(refreshDelta>=2400||presentDelta>=2400)missed=true;
            else if(refreshDelta>presentDelta){s.gaps+=refreshDelta-presentDelta;missed=true;GapTelemetry(s,history,stats,lastRefresh,lastPresent,*found,hr);}}
        {std::lock_guard lock(s.timingGate);
            if(s.confirmation.Observe(stats.PresentCount,stats.PresentRefreshCount,found->phase,found->blank,found->image,int64_t(displayed),s.cadence))SetEvent(s.recoveryWake);
            // Count against the completed USB guard command, not merely the
            // request to enter recovery. This is still not optical feedback.
            if(!s.emitterGuarded.load()&&mismatch)++s.unguardedPhaseMismatches;
            const bool guarded=s.recovery.active;
            s.lastDisplay=int64_t(displayed);
            s.recovery.Observe(refreshClock.slot,found->phase,missed);
            if(!guarded&&s.recovery.active)SetEvent(s.recoveryWake);
            if(s.recovery.Resume()){
                // Rebase once while lenses are guarded, using a confirmed full
                // display sequence, not every submitted picture. Slot 3 ends
                // the pair; phase 0 is the next complete-pair boundary.
                refreshClock.slot=found->phase;refreshClock.origin=displayed-double(found->phase)*refreshClock.period;
                s.phaseAnchor=int64_t(refreshClock.origin);++s.phaseGeneration;
            }else if(!s.recovery.active)s.phaseAnchor=int64_t(refreshClock.origin);
            if(ConfirmedMode()){
                // Count complete actually displayed source pairs in submission
                // order. A held refresh no longer changes the shutter eye or
                // invalidates a pair solely because its physical phase moved.
                if(!s.usbReady.load())shown.Interrupt();
                else if(!found->blank)shown.Observe(found->image,int64_t(found->sequence),found->generated,s.cadence);
            }else{
                if(guarded||s.recovery.active||s.emitterGuarded.load()||!s.usbReady.load())shown.Interrupt();
                else if(!found->blank)shown.Observe(found->image,refreshClock.slot,found->generated,s.cadence);
            }
            telemetryRecovery=s.recovery;
        }
        lastRefresh=stats.PresentRefreshCount;lastPresent=stats.PresentCount;
        history.Accepted(observation);
    };
    uint64_t outputs=0;const auto started=Tick();
    PairRateSample rates;
    double gameFps{},pairFps{};bool ratesValid=false;
    try{
        while(s.running){
            OutputIteration iteration(history,Tick,outputs,unsigned(outputs&3),StallTelemetry,&s);auto& trace=history.current;
            HANDLE handles[]{s.stop,s.latency};trace.admissionResult=WaitForMultipleObjects(2,handles,FALSE,100);trace.Mark(OutputPoint::AdmissionEnd,Tick());
            if(trace.admissionResult!=WAIT_OBJECT_0+1)continue;
            auto& b=s.buffers[s.chain->GetCurrentBackBufferIndex()];
            trace.requestedFence=b.fence;
            if(b.fence){
                trace.Mark(OutputPoint::FenceBegin,Tick());trace.completedFence=s.consumerFence->GetCompletedValue();
                if(trace.completedFence<b.fence){
                    trace.waitedFence=true;trace.fenceArmResult=s.consumerFence->SetEventOnCompletion(b.fence,s.gpuEvent);Check(trace.fenceArmResult);
                    HANDLE wait[]{s.stop,s.gpuEvent};trace.fenceResult=WaitForMultipleObjects(2,wait,FALSE,100);trace.Mark(OutputPoint::FenceEnd,Tick());
                    if(trace.fenceResult!=WAIT_OBJECT_0+1)continue;
                }else trace.Mark(OutputPoint::FenceEnd,Tick());
            }
            trace.Mark(OutputPoint::ObserveBeforeBegin,Tick());observe(trace.before);trace.Mark(OutputPoint::ObserveBeforeEnd,Tick());
            const int64_t targetSlot=int64_t(outputs);
            phase=RefreshClock::Phase(targetSlot);
            // Latch once per stereo cycle, keeping both eyes' text identical.
            if(s.cadence.PairStart(phase)){
                const auto hud=RateHUD::Make(s.showRates.load(),s.height,ratesValid,gameFps,pairFps);
                if(hud!=s.hud){s.hud=hud;++s.hudRevision;}
            }
            bool recovery;
            {std::lock_guard lock(s.timingGate);recovery=s.recovery.active;telemetryRecovery=s.recovery;}
            auto previous=b.source;
            b.source.reset();
            trace.Mark(OutputPoint::SourceBegin,Tick());
            {
                std::unique_lock lock(s.gate,std::try_to_lock);
                SourceGateOwnerSnapshot initial;int64_t initialQpc{};
                const auto selectionPhase=s.cadence.PairStart(phase)?0u:1u;
                if(!lock&&!selectionPhase){initialQpc=Tick();initial=s.gateOwnership.Read();}
                const auto retry=RetrySourceGate(lock,selectionPhase,s.frequency,Tick,[]{YieldProcessor();});
                RecordSourceGateRetry(s,retry);
                SourceLockTelemetry(s,retry,initial,initialQpc,phase,trace.iteration,outputs);
                // Pair starts own selection (NVIDIA phase 0; XPAND 0 and 2).
                // Other phases retain that exact completed stereo pair.
                SourceGateOwnerScope owner(s.gateOwnership,SourceGateOwner::Output,GetCurrentThreadId(),Tick,bool(lock)&&!selectionPhase);
                if(lock&&!selectionPhase&&selectedCycle!=s.cadence.Cycle(targetSlot)){
                    owner.Stage(SourceGateStage::OutputSelect);
                    const auto pending=UINT(lastSubmitted+1-predictionClock.present);
                    const auto display=predictionClock.initialized&&pending>0&&pending<=s.bufferCount+1?
                        predictionClock.displayed+int64_t(pending)*s.frequency/s.cadence.OutputHz():Tick()+s.frequency/s.cadence.OutputHz();
                    const auto update=SelectSource(s,display);selectedCycle=s.cadence.Cycle(targetSlot);
                    if(update!=SourceUpdate::Repeat){++image;generated=update==SourceUpdate::Generated;}
                }
                owner.Stage(SourceGateStage::OutputRetain);b.source=s.current;
            }
            trace.Mark(OutputPoint::SourceEnd,Tick());
            if(b.source){
                const auto space=DisplayColorSpace(b.source->encoding);
                if(s.outputSpace!=space){
                    UINT support{};Check(s.chain->CheckColorSpaceSupport(space,&support));
                    if(!(support&DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT))throw DXGI_ERROR_UNSUPPORTED;
                    Check(s.chain->SetColorSpace1(space));s.outputSpace=space;
                    char row[192]{};sprintf_s(row,"Native 3D Vision color: sourceFormat=%u encoding=%u outputFormat=%u outputSpace=%u",unsigned(b.source->format),unsigned(b.source->encoding),unsigned(s.outputFormat),unsigned(space));Log(row);
                }
            }
            const auto eye=s.cadence.Eye(phase);
            const bool blank=s.warming.load()||!b.source||s.cadence.Blank(phase,s.black.load());
            if(blank)b.source.reset();
#ifdef PBZ_VISION_NVIDIA240_TEST
            const bool cached=false; // Same eye has different colors on successive openings.
#else
            const bool cached=s.retainBuffers&&b.valid&&b.blank==blank&&(blank||(previous==b.source&&b.eye==eye&&b.hudRevision==s.hudRevision));
#endif
            trace.cached=cached;
            if(!cached){
            trace.Mark(OutputPoint::RecordBegin,Tick());
            Check(b.allocator->Reset());Check(b.list->Reset(b.allocator.Get(),s.pipeline.Get()));
            auto barrier=Barrier(b.image.Get(),D3D12_RESOURCE_STATE_PRESENT,D3D12_RESOURCE_STATE_RENDER_TARGET);b.list->ResourceBarrier(1,&barrier);
            auto rtv=s.rtvs->GetCPUDescriptorHandleForHeapStart();rtv.ptr+=SIZE_T(s.chain->GetCurrentBackBufferIndex())*s.rtvStep;
            if(!blank){
#ifdef PBZ_VISION_NVIDIA240_TEST
                nv240::Draw(b.list.Get(),rtv,s.width,s.height,phase);
#else
                DrawEye(s,b.list.Get(),*b.source,eye,rtv);
#endif
            }else{const float clear[]{0,0,0,1};b.list->ClearRenderTargetView(rtv,clear,0,nullptr);}
            std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);b.list->ResourceBarrier(1,&barrier);Check(b.list->Close());
            trace.Mark(OutputPoint::RecordEnd,Tick());
            ID3D12CommandList* lists[]{b.list.Get()};trace.Mark(OutputPoint::ExecuteBegin,Tick());s.queue->ExecuteCommandLists(1,lists);trace.Mark(OutputPoint::ExecuteEnd,Tick());
            b.fence=++s.consumerValue;trace.signalFence=b.fence;trace.Mark(OutputPoint::SignalBegin,Tick());trace.signalResult=s.queue->Signal(s.consumerFence.Get(),b.fence);trace.Mark(OutputPoint::SignalEnd,Tick());Check(trace.signalResult);
            b.valid=true;b.blank=blank;b.eye=eye;b.hudRevision=s.hudRevision;++s.gpuDraws;
            }else ++s.cachedPresents;
            trace.Mark(OutputPoint::PresentBegin,Tick());const auto hr=s.chain->Present(1,0);trace.presentResult=hr;trace.Mark(OutputPoint::PresentEnd,Tick());Check(hr);
            if(hr==DXGI_STATUS_OCCLUDED){{std::lock_guard lock(s.timingGate);s.recovery.Trip();SetEvent(s.recoveryWake);}WaitForSingleObject(s.stop,20);continue;}
            trace.Mark(OutputPoint::CountBegin,Tick());trace.countResult=s.chain->GetLastPresentCount(&lastSubmitted);trace.Mark(OutputPoint::CountEnd,Tick());Check(trace.countResult);trace.presentCount=lastSubmitted;
            stamps[stampIndex++%stamps.size()]={lastSubmitted,phase,blank,generated,image,outputs};
            trace.Mark(OutputPoint::ObserveAfterBegin,Tick());observe(trace.after);trace.Mark(OutputPoint::ObserveAfterEnd,Tick());
            trace.Mark(OutputPoint::PredictionBegin,Tick());
            {std::lock_guard lock(s.timingGate);
#ifdef PBZ_VISION_NVIDIA240_TEST
                if(!nv240::sweep.load())
#endif
                Check(PublishPrediction(s,predictionClock,lastSubmitted,phase,blank,image));}
            trace.Mark(OutputPoint::PredictionEnd,Tick());
            if(s.cadence.PairStart(phase)&&rates.Observe(Tick(),s.frequency,SourceFrameCount().load(std::memory_order_relaxed),image,shown.real,shown.generated)){
                // Content updates count each selected real/generated pair.
                // Display statistics can skip an entire eye during a CPU stall;
                // their conservative shown/FG counters remain separate below.
                gameFps=rates.gameFps;pairFps=rates.pairFps;ratesValid=true;
                std::lock_guard lock(s.statusGate);
                s.snapshot.gameFps=gameFps;s.snapshot.pairFps=pairFps;
                s.fgOutputFps=rates.fgFps;
                s.fgSampleAt=GetTickCount64();
            }
            phase=(phase+1)%4;
            ++outputs;
            if(outputs%1200==0){
                TelemetryRecord event;event.kind=TelemetryRecord::Kind::Output;StampTelemetry(s,event);auto& o=event.output;
                o.presents=outputs;o.writes=s.writes.load();o.samples=s.samples.load();o.gaps=s.gaps.load();o.mismatches=s.phaseMismatches.load();
                o.published=s.telemetryPublished.load();o.consumed=s.telemetryConsumed.load();o.selectedPairs=image;o.bfi=unsigned(s.black.load());o.offset=s.offset.load();
                o.recovery=telemetryRecovery.active;o.entries=telemetryRecovery.entries;o.resumes=telemetryRecovery.resumes;
                o.cached=s.cachedPresents.load();o.draws=s.gpuDraws.load();o.real=shown.real;o.generated=shown.generated;
                o.discarded=s.discardedSources.load();o.noReady=s.noReadyPairs.load();o.lockBusy=s.sourceLockBusy.load();
                o.initialBusy=s.sourceLockInitialBusy.load();o.retryAttempts=s.sourceLockRetryAttempts.load();o.recovered=s.sourceLockRecovered.load();o.maxWaitTicks=s.sourceLockMaxWaitTicks.load();
                o.gameFps=gameFps;o.pairFps=pairFps;o.reservePairs=s.sourceReservePairs;o.reserveSelections=s.reserveSelections.load();o.poolUnavailable=s.poolUnavailable.load();o.orderFallbacks=s.reserveOrderFallbacks.load();
                o.ageSamples=s.publishSelectSamples.load();o.ageTotalTicks=s.publishSelectTotalTicks.load();o.ageMaxTicks=s.publishSelectMaxTicks.load();o.missSuppressed=s.missSuppressed.load();
                o.contentQpc=s.timeline.selected;o.targetQpc=s.timeline.target;o.timelineResyncs=s.timeline.resyncs;
                o.gapIncidents=history.incidents;o.gapSuppressed=history.suppressed;o.gapRowsDropped=history.droppedRows;
                o.stallIncidents=history.stallIncidents;o.stallSuppressed=history.stallSuppressed;o.stallRowsDropped=history.stallDroppedRows;
                {std::lock_guard lock(s.timingGate);o.predictions=s.predictions.Read();o.schedule=s.scheduleCounts;}
                s.telemetry.Push(0,event);
            }
            if(outputs%s.cadence.OutputHz()==0&&!s.warming.load()){
                const auto ready=ConfirmedMode()?RecentAuthorization()&&bool(s.current):s.usbReady.load()&&s.samples.load()>0&&bool(s.current)&&!recovery&&!s.emitterGuarded.load();
#ifdef PBZ_VISION_NVIDIA240_TEST
                s.Status(true,ready,ready?(s.cadence.SingleRefresh()?"NVIDIA experimental: 240 Hz sync / 120 Hz per eye target":"NVIDIA control: 120 Hz sync / 60 Hz per eye"):"NVIDIA experimental: waiting for source / display confirmation / emitter");
#else
                s.Status(true,ready,ready?(s.cadence.Xpand()?"XPAND: 240 Hz sync / 120 Hz per eye":s.cadence.SingleRefresh()?("NVIDIA 3D Vision: "+std::to_string(s.cadence.SyncHz())+" Hz sync / "+std::to_string(s.cadence.SyncHz()/2)+" Hz per eye"):s.offset.load()<0?"NVIDIA 3D Vision: 120 Hz sync / predicted VSync shutters":"NVIDIA 3D Vision: 120 Hz sync / display-confirmed shutters"):"NVIDIA 3D Vision: waiting for source / display confirmation / emitter");
#endif
                std::lock_guard lock(s.statusGate);s.snapshot.outputUpdates=outputs;
            }
        }
    }catch(HRESULT hr){{std::lock_guard lock(s.timingGate);s.recovery.Trip();SetEvent(s.recoveryWake);}s.Status(false,false,s.predictionFailure.load()!=PredictionFailure::None?PredictionFailureText(s.predictionFailure.load()):"NVIDIA 3D Vision: output failed ("+std::to_string(unsigned(hr))+")");}
    if(s.predictionFailure.load()!=PredictionFailure::None)s.Status(false,false,PredictionFailureText(s.predictionFailure.load()));
    if(FAILED(s.submissionFailure.load()))s.Status(false,false,"NVIDIA 3D Vision: producer completion tracking failed; resources retained");
    mmcss.Stop(); // revert on the registering thread, before shutdown logging
    const double seconds=double(Tick()-started)/double(s.frequency);
    char log[640]{};sprintf_s(log,"Native 3D Vision stopped: presents=%llu seconds=%.3f averageHz=%.3f USBWrites=%llu displaySamples=%llu displayGaps=%llu phaseMismatches=%llu shownReal=%llu shownGenerated=%llu gapIncidents=%llu gapSuppressed=%llu gapRowsDropped=%llu stallIncidents=%llu stallSuppressed=%llu stallRowsDropped=%llu",outputs,seconds,outputs/std::max(.001,seconds),s.writes.load(),s.samples.load(),s.gaps.load(),s.phaseMismatches.load(),shown.real,shown.generated,history.incidents,history.suppressed,history.droppedRows,history.stallIncidents,history.stallSuppressed,history.stallDroppedRows);Log(log);
}
bool RetireFence(ID3D12Fence* fence,uint64_t value,HANDLE event,uint64_t deadline){
    if(!fence||!value)return false;
    auto complete=fence->GetCompletedValue();if(complete==UINT64_MAX)return false;if(complete>=value)return true;
    if(!event||FAILED(fence->SetEventOnCompletion(value,event)))return false;
    for(;;){
        const auto now=GetTickCount64();if(now>=deadline)return false;
        if(WaitForSingleObject(event,DWORD(std::min<uint64_t>(deadline-now,10000)))!=WAIT_OBJECT_0)return false;
        complete=fence->GetCompletedValue();if(complete==UINT64_MAX)return false;if(complete>=value)return true;
        // The shared auto-reset event can still have an old consumer-fence
        // registration. A stale wake does not prove this fence retired.
    }
}
bool RetireProducerSources(State& s,uint64_t deadline){
    struct Ticket{ComPtr<ID3D12Fence> fence;uint64_t value{};};std::array<Ticket,12> tickets;unsigned count{};
    {
        std::lock_guard lock(s.gate);
        for(const auto& r:s.recordings)if(!r.submitted){
            if(r.submitting||r.signalFailed||!r.ticket||!r.ticketValue||count==tickets.size())return false;
            tickets[count++]={r.ticket,r.ticketValue};
        }
    }
    if(s.producerValue&&!RetireFence(s.producerFence.Get(),s.producerValue,s.gpuEvent,deadline))return false;
    for(unsigned i=0;i<count;++i)if(!RetireFence(tickets[i].fence.Get(),tickets[i].value,s.gpuEvent,deadline))return false;
    return true;
}
void DetachState(State& s,DWORD retirementMilliseconds=10000){
    pairpace::Reset();
    s.running=false;if(s.stop)SetEvent(s.stop);
    if(s.output.joinable())s.output.join();
    if(s.emitter.joinable()){CancelSynchronousIo(s.emitter.native_handle());s.emitter.join();}
    // Never hold producer locks while joining output. Exclusive lifetime also
    // waits for producers already queued behind another producer's Signal.
    std::unique_lock lifetime(s.submissionLifetime);std::lock_guard submission(s.submissionGate);
    const auto predictions=s.predictions.Read(); // both users joined; no reset before the final accounting
    const auto local=s.scheduleCounts;char predictionLog[768]{};sprintf_s(predictionLog,"Native 3D Vision predictions stopped: predictionPublished=%llu predictionDrained=%llu predictionCleared=%llu predictionOverflow=%llu predictionMaxDepth=%u predictionDepth=%u predictionLocalQueued=%llu predictionLocalDispatched=%llu predictionLocalCleared=%llu predictionLocalObsolete=%llu predictionLocalOverflow=%llu predictionLocalMaxDepth=%u predictionLocalPending=%u predictionFailure=%u",predictions.published,predictions.drained,predictions.cleared,predictions.overflow,predictions.maxDepth,predictions.depth,local.queued,local.dispatched,local.cleared,local.obsolete,local.overflow,local.maxDepth,local.pending,unsigned(s.predictionFailure.load()));Log(predictionLog);
    s.telemetry.Stop(); // producers are gone; drain the bounded tail before reset
    if(FAILED(s.submissionFailure.load())){
        s.quarantined=true;s.Status(false,false,"NVIDIA 3D Vision: producer completion tracking failed; resources retained");return;
    }
    const auto deadline=GetTickCount64()+retirementMilliseconds;
    if(!RetireProducerSources(s,deadline)){
        s.quarantined=true;s.Status(false,false,"NVIDIA 3D Vision: producer GPU retirement failed; resources retained");return;
    }
    if(s.queue&&s.consumerFence&&s.consumerValue&&!RetireFence(s.consumerFence.Get(),s.consumerValue,s.gpuEvent,deadline)){
        s.quarantined=true;s.Status(false,false,"NVIDIA 3D Vision: GPU retirement failed; resources retained");return;
    }
    std::lock_guard lock(s.gate);SourceGateOwnerScope owner(s.gateOwnership,SourceGateOwner::Detach,GetCurrentThreadId(),Tick);owner.Stage(SourceGateStage::DetachRelease);
    s.current.reset();s.timeline={};s.inputGeneration=s.inputEpoch=s.inputScene=s.displayGeneration=0;s.inputTime=0;s.inputUsesFG=false;s.recordings.clear();s.pool.clear();s.buffers={};
    s.pipeline.Reset();s.root.Reset();s.rtvs.Reset();s.consumerFence.Reset();s.producerFence.Reset();s.chain.Reset();s.queue.Reset();s.device.Reset();
    for(auto handle:{s.stop,s.latency,s.gpuEvent,s.recoveryWake})if(handle)CloseHandle(handle);s.stop=s.latency=s.gpuEvent=s.recoveryWake=nullptr;
    s.producerValue=s.consumerValue=0;s.phaseAnchor=0;s.Status(false,false,"NVIDIA 3D Vision stopped");
}
void __stdcall Detach(void*){DetachState(S());}
unsigned SourceReserveSetting(const std::filesystem::path& ini){
    const auto value=int(GetPrivateProfileIntW(L"NVIDIA 3D Vision",L"SourceReservePairs",3,ini.c_str()));
    return unsigned(std::clamp(value,0,3));
}
bool ScanoutMMCSSSetting(const std::filesystem::path& ini){
    return GetPrivateProfileIntW(L"NVIDIA 3D Vision",L"ScanoutMMCSS",0,ini.c_str())!=0;
}
HRESULT __stdcall Attach(void*,ID3D12CommandQueue* queue,IDXGISwapChain4* chain,HWND window){
    auto& s=S();if(s.running||s.quarantined)return DXGI_ERROR_INVALID_CALL;
    
    try{
        std::unique_lock lifetime(s.submissionLifetime);std::lock_guard submission(s.submissionGate);
        // Resolve this DLL's directory without adding a Runtime dependency to
        // the standalone scanout tests. Read the A/B setting only on attach.
        pairpace::Data().allowed=true;
        s.sourceReservePairs=3;s.scanoutMMCSS=false;HMODULE module{};wchar_t modulePath[32768]{};
        if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&Attach),&module)){
            const auto length=GetModuleFileNameW(module,modulePath,DWORD(std::size(modulePath)));
            if(length&&length<std::size(modulePath)){
                const auto ini=std::filesystem::path(modulePath).parent_path()/L"PBZStereo3D.ini";
                pairpace::Data().allowed=GetPrivateProfileIntW(L"NVIDIA 3D Vision",L"PairPacing",1,ini.c_str())!=0;
                s.sourceReservePairs=SourceReserveSetting(ini);s.scanoutMMCSS=ScanoutMMCSSSetting(ini);
            }
        }
        s.cadence={s.protocol.load(),s.nvidiaSyncHz.load()};
        s.queue=queue;s.chain=chain;Check(queue->GetDevice(IID_PPV_ARGS(&s.device)));
        MONITORINFOEXW monitor{};monitor.cbSize=sizeof(monitor);DEVMODEW mode{};mode.dmSize=sizeof(mode);
        if(!GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor)||!EnumDisplaySettingsW(monitor.szDevice,ENUM_CURRENT_SETTINGS,&mode)||std::abs(int(mode.dmDisplayFrequency)-int(s.cadence.OutputHz()))>1)throw DXGI_ERROR_UNSUPPORTED;
        DXGI_SWAP_CHAIN_DESC1 desc{};Check(chain->GetDesc1(&desc));s.width=desc.Width;s.height=desc.Height;s.bufferCount=desc.BufferCount;s.outputFormat=desc.Format;s.outputSpace=DXGI_COLOR_SPACE_CUSTOM;
        if(desc.BufferCount>s.buffers.size()||desc.Format==DXGI_FORMAT_R16G16B16A16_FLOAT)throw DXGI_ERROR_UNSUPPORTED;
        s.retainBuffers=desc.SwapEffect==DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        s.stop=CreateEventW(nullptr,TRUE,FALSE,nullptr);s.gpuEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);s.recoveryWake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        // Five prepared refreshes on an eight-buffer retained ring. The ring
        // remains a multiple of the four-phase eye sequence; no image copy.
        Check(chain->SetMaximumFrameLatency(std::min(5u,desc.BufferCount-1)));s.latency=chain->GetFrameLatencyWaitableObject();if(!s.stop||!s.gpuEvent||!s.latency||!s.recoveryWake)throw E_FAIL;
        Check(s.device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&s.producerFence)));Check(s.device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&s.consumerFence)));s.producerValue=s.consumerValue=0;s.submissionFailure=S_OK;
        D3D12_DESCRIPTOR_HEAP_DESC rtvs{};rtvs.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;rtvs.NumDescriptors=desc.BufferCount;Check(s.device->CreateDescriptorHeap(&rtvs,IID_PPV_ARGS(&s.rtvs)));s.rtvStep=s.device->GetDescriptorHandleIncrementSize(rtvs.Type);
        for(UINT i=0;i<desc.BufferCount;++i){auto& b=s.buffers[i];Check(chain->GetBuffer(i,IID_PPV_ARGS(&b.image)));auto rtv=s.rtvs->GetCPUDescriptorHandleForHeapStart();rtv.ptr+=SIZE_T(i)*s.rtvStep;s.device->CreateRenderTargetView(b.image.Get(),nullptr,rtv);
            Check(s.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&b.allocator)));Check(s.device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,b.allocator.Get(),nullptr,IID_PPV_ARGS(&b.list)));Check(b.list->Close());}
        Pipeline(s,desc.Format);s.samples=0;s.gaps=0;s.writes=0;s.phaseMismatches=0;s.unguardedPhaseMismatches=0;s.cachedPresents=0;s.gpuDraws=0;s.guardedSyncs=0;s.phaseAnchor=0;s.phaseGeneration=0;
        s.recovery={};s.lastDisplay=0;s.displayedLeft=0;s.displayedRight=0;s.emitterGuarded=true;
        s.discardedSources=0;s.noReadyPairs=0;s.sourceLockBusy=0;
        s.sourceLockInitialBusy=0;s.sourceLockRetryAttempts=0;s.sourceLockRecovered=0;s.sourceLockMaxWaitTicks=0;
        s.reserveSelections=0;s.poolUnavailable=0;s.reserveOrderFallbacks=0;
        s.publishSelectSamples=0;s.publishSelectTotalTicks=0;s.publishSelectMaxTicks=0;
        s.telemetryPublished=0;s.telemetryConsumed=0;s.missSuppressed=0;s.lastMissTelemetry=0;
        s.confirmation={};s.prediction={};s.predictions={};s.scheduleCounts={};s.predictionFailure=PredictionFailure::None;s.confirmedArms=0;s.confirmedExpired=0;s.lastAuthorization=0;
        {std::lock_guard lock(s.statusGate);s.snapshot={};s.emitterFailure.clear();s.fgOutputFps=0;s.fgSampleAt=0;}
        Check(s.telemetry.Start(nullptr,DrainTelemetry,FinishTelemetry)?S_OK:E_FAIL);
        s.cadence={s.protocol.load(),s.nvidiaSyncHz.load()};s.warming=s.cadence.Nvidia240();
        pairpace::Reset();s.prefillStarted=0;
        s.usbReady=false;s.running=true;s.Status(true,false,"NVIDIA 3D Vision initializing");
        s.output=std::thread(OutputWorker);s.emitter=std::thread(SyncWorker);
        ComPtr<IUnknown> identity;const auto identityResult=chain->QueryInterface(IID_PPV_ARGS(&identity));
        UINT maximumLatency{};const auto latencyResult=chain->GetMaximumFrameLatency(&maximumLatency);
        const auto luid=s.device->GetAdapterLuid();const auto queueDesc=queue->GetDesc();
        char message[480]{};sprintf_s(message,"Native 3D Vision attached: HWND=%p size=%ux%u dedicatedQueue=%p SourceReservePairs=%u chain=%p chainIdentity=%p identityResult=0x%08x adapterLuid=%08x:%08x queuePriority=%d buffers=%u maxFrameLatency=%u latencyQuery=0x%08x producerSignalGateOwned=0",window,s.width,s.height,queue,s.sourceReservePairs,chain,identity.Get(),unsigned(identityResult),unsigned(luid.HighPart),luid.LowPart,queueDesc.Priority,s.bufferCount,maximumLatency,unsigned(latencyResult));Log(message);return S_OK;
    }catch(HRESULT hr){Detach(nullptr);s.Status(false,false,"NVIDIA 3D Vision initialization failed; requires the selected physical refresh rate ("+std::to_string(unsigned(hr))+")");return hr;}
    catch(...){Detach(nullptr);return E_FAIL;}
}
}
Snapshot ReadSnapshot(){auto& s=S();Snapshot result;{std::lock_guard lock(s.statusGate);result=s.snapshot;}
    result.usbWrites=s.writes;result.displaySamples=s.samples;result.displayGaps=s.gaps;result.phaseMismatches=s.phaseMismatches;
    result.unguardedPhaseMismatches=s.unguardedPhaseMismatches;result.emitterGuarded=s.emitterGuarded;
    result.cachedPresents=s.cachedPresents;result.gpuDraws=s.gpuDraws;result.guardedSyncs=s.guardedSyncs;
    result.displayedLeft=s.displayedLeft;result.displayedRight=s.displayedRight;
    result.confirmedArms=s.confirmedArms;result.confirmedExpired=s.confirmedExpired;
    {std::lock_guard lock(s.timingGate);result.recovering=ConfirmedMode()?!RecentAuthorization():s.recovery.active;result.recoveryEntries=s.recovery.entries;result.recoveryResumes=s.recovery.resumes;}
    if(ConfirmedMode()&&!RecentAuthorization())result.ready=false;
    return result;}
void Unavailable(const char* reason){S().Status(false,false,reason);}
double ReportedFGFps(){
    auto& s=S();std::lock_guard lock(s.statusGate);
    return s.snapshot.active&&s.fgSampleAt&&GetTickCount64()-s.fgSampleAt<2000?s.fgOutputFps:0.;
}
pd::NativeScanoutCallbacks Callbacks(){pd::NativeScanoutCallbacks result;result.attach=Attach;result.detach=Detach;return result;}
void Settings(bool black,float offset,bool swap,float exposure,bool showRates,unsigned protocol,unsigned nvidiaSyncHz){auto& s=S();s.black=black;s.exposureWidth=ExposureTiming::Duration(exposure);s.offset=ExposureTiming::Offset(offset);s.swap=swap;s.showRates=showRates;s.protocol=protocol==1?1u:0u;s.nvidiaSyncHz=NvidiaRate(nvidiaSyncHz);}
#ifdef PBZ_VISION_EXPOSURE_PROBE
void ConfirmedExposureTest(bool enabled){auto& s=S();if(!s.running)s.confirmedExposure=enabled;}
void TestExposureWidth(float microseconds){S().exposureWidth=ExposureTiming::Duration(microseconds);}
#endif
bool Acquire(const Frame& frame,UINT width,UINT height,unsigned generated,Targets& targets,const PairContentTiming* timing){
    targets={};auto& s=S();std::lock_guard lock(s.gate);
    SourceGateOwnerScope owner(s.gateOwnership,SourceGateOwner::Acquire,GetCurrentThreadId(),Tick,s.running.load());owner.Stage(SourceGateStage::AcquireDriver);
    if(!s.running||!SupportsInput(frame)||!frame.commands||!frame.completionFence)return false;
    const auto encoding=InputEncoding(frame);const auto format=frame.color->GetDesc().Format;
    if(encoding!=ColorEncoding::SDR&&s.outputFormat!=DXGI_FORMAT_R10G10B10A2_UNORM){s.Status(true,false,"NVIDIA 3D Vision HDR requires a 10-bit output swapchain");return false;}
    owner.Stage(SourceGateStage::AcquireDevice);ComPtr<ID3D12Device> device;if(FAILED(frame.commands->GetDevice(IID_PPV_ARGS(&device)))||device!=s.device)return false;
    try{
        owner.Stage(SourceGateStage::AcquireTicket);
        Recording r;r.list=frame.commands;r.ticket=frame.completionFence;r.ticketValue=frame.completionValue;r.id=frame.frameId;
        const bool usesFG=timing!=nullptr;
        r.timing=timing?*timing:PairContentTiming{};
        if(r.timing.current<=0)r.timing.current=int64_t(frame.sourceQpc);
        const bool knownTime=r.timing.current>0;
        const bool sourceReset=frame.reset||frame.stereo.reset||
            (frame.stereo.nativePairReady&&(frame.nativeInputs[0].reset||frame.nativeInputs[1].reset));
        const bool rewind=knownTime&&r.timing.current<s.inputTime;
        const bool sceneChanged=s.inputGeneration&&(s.inputEpoch!=frame.stereo.epoch||s.inputScene!=frame.stereo.scene);
        const bool newDomain=!s.inputGeneration||s.inputUsesFG!=usesFG||sourceReset||rewind||sceneChanged;
        if(newDomain){
            ++s.inputGeneration;s.inputTime=0;
            // The first completed batch on Attach may already contain a valid
            // pair of FG endpoints. Never carry an interval across a cut.
            if(sourceReset||rewind||sceneChanged)r.timing.reset=true;
        }
        r.generation=s.inputGeneration;
        s.inputUsesFG=usesFG;s.inputEpoch=frame.stereo.epoch;s.inputScene=frame.stereo.scene;
        // Interpolation history can warm up or skip a batch without changing
        // the content clock. Its timestamped real endpoint remains schedulable.
        r.timed=usesFG&&knownTime;
        if(!knownTime&&usesFG)r.missingTimeAfter=s.inputTime;
        if(knownTime)s.inputTime=r.timing.current;
        if(!r.timed||!r.timing.Interpolated())generated=0;
        generated=std::min(generated,pd::MaxGeneratedFrames);
        // A few complete batches can be in flight in addition to scanout buffers.
        const auto capacity=std::max<size_t>(12,s.bufferCount+3*(generated+1));
        r.real=Allocate(s,width,height,format,encoding,capacity);if(!r.real)return false;
        try{
            r.generated.reserve(generated);
            for(unsigned i=0;i<generated;++i){
                auto image=Allocate(s,width,height,format,encoding,capacity);
                if(!image)break;
                r.generated.push_back(std::move(image));
            }
        }catch(...){r.generated.clear();}
        // Publish a full interpolation interval or its real frame on pressure.
        if(r.generated.size()!=generated)r.generated.clear();
        owner.Stage(SourceGateStage::AcquireTargets);
        const auto target=[](const Surface& image){return Target{image.texture.Get(),image.rtv->GetCPUDescriptorHandleForHeapStart()};};
        Targets acquired{};
        acquired.real=target(*r.real);acquired.count=unsigned(r.generated.size());
        for(unsigned i=0;i<acquired.count;++i)acquired.generated[i]=target(*r.generated[i]);
        owner.Stage(SourceGateStage::AcquireRecord);
        s.recordings.push_back(std::move(r));targets=acquired;return true;
    }catch(...){return false;}
}
void Commit(ID3D12GraphicsCommandList* list){auto& s=S();std::lock_guard lock(s.gate);SourceGateOwnerScope owner(s.gateOwnership,SourceGateOwner::Commit,GetCurrentThreadId(),Tick,s.running.load());owner.Stage(SourceGateStage::CommitScan);
    for(auto& r:s.recordings)if(r.list==list&&!r.submitted)r.committed=true;}
template<class Signal>HRESULT SubmitSources(State& s,ID3D12GraphicsCommandList* list,Signal&& signal){
    // Preserve producer Signal call order without making the scanout thread
    // wait for the driver. Lifetime includes time waiting for submissionGate.
    std::shared_lock lifetime(s.submissionLifetime);std::lock_guard submission(s.submissionGate);
    ComPtr<ID3D12Fence> fence;uint64_t first{},last{};
    {
        std::lock_guard lock(s.gate);SourceGateOwnerScope owner(s.gateOwnership,SourceGateOwner::Submitted,GetCurrentThreadId(),Tick,s.running.load());owner.Stage(SourceGateStage::SubmittedScan);
        if(!s.producerFence)return S_FALSE;
        if(FAILED(s.submissionFailure.load())){for(auto& r:s.recordings)if(r.list==list&&!r.submitted)r.signalFailed=true;return S_FALSE;}
        for(auto& r:s.recordings)if(r.list==list&&!r.submitted&&!r.submitting&&!r.signalFailed){
            r.submitting=true;r.ready=++s.producerValue;if(!first)first=r.ready;last=r.ready;
        }
        if(!first)return S_FALSE;fence=s.producerFence;
    }
    // The range only includes records present on entry. Acquire may append a
    // later recording for this list while Signal runs; it belongs to a later call.
    for(auto value=first;;++value){
        const auto result=signal(fence.Get(),value); // not source-gate-owned; never publish a gate stage here
        {
            std::lock_guard lock(s.gate);SourceGateOwnerScope owner(s.gateOwnership,SourceGateOwner::Submitted,GetCurrentThreadId(),Tick,s.running.load());owner.Stage(SourceGateStage::SubmittedScan);
            for(auto& r:s.recordings)if(r.submitting&&r.ready>=value&&r.ready<=last){
                if(FAILED(result)){r.submitting=false;r.signalFailed=true;}
                else if(r.ready==value){r.submitting=false;r.submitted=true;}
            }
        }
        if(FAILED(result)){
            HRESULT expected=S_OK;s.submissionFailure.compare_exchange_strong(expected,result);
            s.running=false;if(s.stop)SetEvent(s.stop);if(s.recoveryWake)SetEvent(s.recoveryWake);
            s.Status(false,false,"NVIDIA 3D Vision: producer Signal failed; resources retained ("+std::to_string(unsigned(result))+")");return result;
        }
        if(value==last)break;
    }
    return S_OK;
}
void Submitted(ID3D12CommandQueue* queue,ID3D12GraphicsCommandList* list){SubmitSources(S(),list,[&](ID3D12Fence* fence,uint64_t value){return queue->Signal(fence,value);});}
void ResetSources(State& s,ID3D12GraphicsCommandList* list){std::lock_guard lock(s.gate);SourceGateOwnerScope owner(s.gateOwnership,SourceGateOwner::Reset,GetCurrentThreadId(),Tick,s.running.load());owner.Stage(SourceGateStage::ResetScan);
    for(auto& r:s.recordings)if(r.list==list)r.reset=true;owner.Stage(SourceGateStage::ResetRelease);std::erase_if(s.recordings,[](const Recording& r){return r.reset&&!r.submitted&&!r.submitting&&!r.signalFailed;});}
void Reset(ID3D12GraphicsCommandList* list){ResetSources(S(),list);}
void Publish(ID3D12GraphicsCommandList* list,ID3D12Fence* ticket,uint64_t value,bool generated){
    if(generated)return;auto& s=S();std::lock_guard lock(s.gate);SourceGateOwnerScope owner(s.gateOwnership,SourceGateOwner::Publish,GetCurrentThreadId(),Tick,s.running.load());owner.Stage(SourceGateStage::PublishScan);
    for(auto& r:s.recordings)if(r.list==list&&r.ticket.Get()==ticket&&r.ticketValue==value){owner.Stage(SourceGateStage::PublishStamp);if(!r.wanted)r.publishedAt=Tick();r.wanted=true;owner.Stage(SourceGateStage::PublishStatusWait);
        {std::lock_guard status(s.statusGate);owner.Stage(SourceGateStage::PublishStatusHeld);++s.snapshot.published;++s.telemetryPublished;}owner.Stage(SourceGateStage::PublishScan);}
}
void Suspend(){} // Physical-chain ownership is changed by ConfigureNativeScanout.
void Shutdown(){} // The backend drains producers and calls Detach before destruction.
}
