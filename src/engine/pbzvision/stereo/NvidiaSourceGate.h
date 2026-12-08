#pragma once
#include <atomic>
#include <cstdint>

namespace pbz::stereo::vision {
enum class SourceGateOwner:uint32_t {None,Acquire,Commit,Submitted,Reset,Publish,Output,Detach};
enum class SourceGateStage:uint32_t {None,Cleared,Entered,AcquireDriver,AcquireDevice,AcquireTicket,
    AllocateSearch,AllocateRelease,AllocateResource,AllocateDescriptors,AllocatePoolInsert,AcquireTargets,AcquireRecord,
    CommitScan,SubmittedScan,SubmittedSignal,ResetScan,ResetRelease,PublishScan,PublishStamp,PublishStatusWait,PublishStatusHeld,
    OutputSelect,OutputRetain,DetachRelease};
static_assert(std::atomic<uint64_t>::is_always_lock_free&&std::atomic<int64_t>::is_always_lock_free&&
    std::atomic<uint32_t>::is_always_lock_free&&std::atomic<SourceGateOwner>::is_always_lock_free&&
    std::atomic<SourceGateStage>::is_always_lock_free,"Source-gate diagnostics require lock-free atomics on the target platform");
inline const char* SourceGateOwnerName(SourceGateOwner owner)noexcept{
    switch(owner){case SourceGateOwner::Acquire:return "Acquire";case SourceGateOwner::Commit:return "Commit";
    case SourceGateOwner::Submitted:return "Submitted";case SourceGateOwner::Reset:return "Reset";
    case SourceGateOwner::Publish:return "Publish";case SourceGateOwner::Output:return "Output";
    case SourceGateOwner::Detach:return "Detach";default:return "none";}
}
inline const char* SourceGateStageName(SourceGateStage stage)noexcept{
    switch(stage){case SourceGateStage::Cleared:return "cleared";case SourceGateStage::Entered:return "entered";
    case SourceGateStage::AcquireDriver:return "acquire-driver";case SourceGateStage::AcquireDevice:return "acquire-device";
    case SourceGateStage::AcquireTicket:return "acquire-ticket";case SourceGateStage::AllocateSearch:return "allocate-search";
    case SourceGateStage::AllocateRelease:return "allocate-release";case SourceGateStage::AllocateResource:return "allocate-resource";
    case SourceGateStage::AllocateDescriptors:return "allocate-descriptors";case SourceGateStage::AllocatePoolInsert:return "allocate-pool-insert";
    case SourceGateStage::AcquireTargets:return "acquire-targets";case SourceGateStage::AcquireRecord:return "acquire-record";
    case SourceGateStage::CommitScan:return "commit-scan";case SourceGateStage::SubmittedScan:return "submitted-scan";
    case SourceGateStage::SubmittedSignal:return "submitted-signal";case SourceGateStage::ResetScan:return "reset-scan";
    case SourceGateStage::ResetRelease:return "reset-release";case SourceGateStage::PublishScan:return "publish-scan";
    case SourceGateStage::PublishStamp:return "publish-stamp";case SourceGateStage::PublishStatusWait:return "publish-status-wait";
    case SourceGateStage::PublishStatusHeld:return "publish-status-held";case SourceGateStage::OutputSelect:return "output-select";
    case SourceGateStage::OutputRetain:return "output-retain";case SourceGateStage::DetachRelease:return "detach-release";
    default:return "none";}
}
struct SourceGateOwnerSnapshot {
    SourceGateOwner owner{};SourceGateStage stage{};uint32_t thread{},attempts{};
    uint64_t version{},serial{};int64_t entered{},staged{};bool consistent{};
};
// Writers already own the source mutex. All tag and payload operations are
// seq_cst: two equal even tags enclose one coherent payload in the SC order.
// A reader never races plain data and never waits for the owner to finish.
class SourceGateOwnership {
    std::atomic<uint64_t> version_{},serial_{};
    std::atomic<SourceGateOwner> owner_{SourceGateOwner::None};
    std::atomic<SourceGateStage> stage_{SourceGateStage::None};
    std::atomic<uint32_t> thread_{};
    std::atomic<int64_t> entered_{},staged_{};
    void BeginWrite()noexcept{version_.fetch_add(1,std::memory_order_seq_cst);}
    void EndWrite()noexcept{version_.fetch_add(1,std::memory_order_seq_cst);}
    struct NoProbe{void operator()()const noexcept{}};
public:
    void Enter(SourceGateOwner owner,uint32_t thread,int64_t now)noexcept{
        BeginWrite();serial_.fetch_add(1,std::memory_order_seq_cst);owner_.store(owner,std::memory_order_seq_cst);
        stage_.store(SourceGateStage::Entered,std::memory_order_seq_cst);thread_.store(thread,std::memory_order_seq_cst);
        entered_.store(now,std::memory_order_seq_cst);staged_.store(now,std::memory_order_seq_cst);EndWrite();
    }
    void Stage(SourceGateStage stage,int64_t now)noexcept{
        if(owner_.load(std::memory_order_seq_cst)==SourceGateOwner::None)return;
        BeginWrite();stage_.store(stage,std::memory_order_seq_cst);staged_.store(now,std::memory_order_seq_cst);EndWrite();
    }
    void Clear(int64_t now)noexcept{
        BeginWrite();owner_.store(SourceGateOwner::None,std::memory_order_seq_cst);thread_.store(0,std::memory_order_seq_cst);
        stage_.store(SourceGateStage::Cleared,std::memory_order_seq_cst);staged_.store(now,std::memory_order_seq_cst);EndWrite();
    }
    // The optional compile-time probe is only used by deterministic tests to
    // force an owner change between loads. Production instantiates a no-op.
    template<class Probe=NoProbe>SourceGateOwnerSnapshot Read(Probe probe={})const noexcept{
        for(uint32_t attempt=1;attempt<=2;++attempt){
            const auto before=version_.load(std::memory_order_seq_cst);if(before&1)continue;
            SourceGateOwnerSnapshot result;result.owner=owner_.load(std::memory_order_seq_cst);result.stage=stage_.load(std::memory_order_seq_cst);
            result.thread=thread_.load(std::memory_order_seq_cst);result.serial=serial_.load(std::memory_order_seq_cst);
            result.entered=entered_.load(std::memory_order_seq_cst);result.staged=staged_.load(std::memory_order_seq_cst);probe();
            const auto after=version_.load(std::memory_order_seq_cst);
            if(before==after){result.version=after;result.attempts=attempt;result.consistent=true;return result;}
        }
        SourceGateOwnerSnapshot unknown;unknown.attempts=2;return unknown;
    }
};
class SourceGateOwnerScope {
    SourceGateOwnership* owner_;int64_t(*clock_)();
public:
    SourceGateOwnerScope(SourceGateOwnership& owner,SourceGateOwner kind,uint32_t thread,int64_t(*clock)(),bool held=true)noexcept:owner_(held?&owner:nullptr),clock_(clock){if(owner_)owner_->Enter(kind,thread,clock_());}
    ~SourceGateOwnerScope(){if(owner_)owner_->Clear(clock_());}
    void Stage(SourceGateStage stage)noexcept{if(owner_)owner_->Stage(stage,clock_());}
    SourceGateOwnerScope(const SourceGateOwnerScope&)=delete;SourceGateOwnerScope& operator=(const SourceGateOwnerScope&)=delete;
};
struct SourceGateRetry {
    bool initialBusy{},recovered{};
    uint64_t attempts{},waitTicks{};
};

// The caller already made the normal try_lock attempt. Only phase zero may
// retry. Clock/pause are injectable so deadline tests need no scheduling luck.
// The 50 us budget bounds intentional spinning, not time spent descheduled.
template<class Lock,class Clock,class Pause>
SourceGateRetry RetrySourceGate(Lock& lock,unsigned phase,int64_t frequency,Clock&& clock,Pause&& pause){
    SourceGateRetry result;
    if(lock||phase!=0)return result;
    result.initialBusy=true;
    const auto begin=clock();
    const auto budget=frequency/20000>0?frequency/20000:1;
    while(clock()-begin<budget){
        pause();
        if(clock()-begin>=budget)break;
        ++result.attempts;
        if(lock.try_lock()){result.recovered=true;break;}
    }
    const auto elapsed=clock()-begin;
    result.waitTicks=elapsed>0?uint64_t(elapsed):0;
    return result;
}
}
