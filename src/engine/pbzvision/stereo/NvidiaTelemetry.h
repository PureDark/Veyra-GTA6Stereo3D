#pragma once
#include <Windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <thread>
#include <type_traits>

namespace pbz::stereo::vision {
// One producer and one consumer per queue. Reset is permitted only after both
// have stopped. Payloads own no resource, string, or allocation.
template<class Record,size_t Capacity>
class TelemetryQueue {
    static_assert(Capacity>0&&(Capacity&(Capacity-1))==0);
    static_assert(std::is_trivially_copyable_v<Record>);
    static_assert(std::atomic<uint64_t>::is_always_lock_free);
    std::array<Record,Capacity> rows_{};
    alignas(64) std::atomic<uint64_t> written_{},dropped_{};
    alignas(64) std::atomic<uint64_t> read_{};
public:
    bool Push(const Record& row)noexcept{
        const auto at=written_.load(std::memory_order_relaxed);
        if(at-read_.load(std::memory_order_acquire)>=Capacity){dropped_.fetch_add(1,std::memory_order_relaxed);return false;}
        rows_[at&(Capacity-1)]=row;written_.store(at+1,std::memory_order_release);return true;
    }
    bool Pop(Record& row)noexcept{
        const auto at=read_.load(std::memory_order_relaxed);
        if(at==written_.load(std::memory_order_acquire))return false;
        row=rows_[at&(Capacity-1)];read_.store(at+1,std::memory_order_release);return true;
    }
    uint64_t Accepted()const noexcept{return written_.load(std::memory_order_relaxed);}
    uint64_t Dropped()const noexcept{return dropped_.load(std::memory_order_relaxed);}
    void Reset()noexcept{written_=0;read_=0;dropped_=0;}
};

// State owns this drain. Start before the two producers; Stop only after they
// join. No Push takes a lock, signals an event, calls the sink, or allocates.
template<class Record,size_t Capacity=64>
class AsyncTelemetry {
public:
    struct Counts {std::array<uint64_t,2> accepted{},dropped{};uint64_t sinkFailures{};};
    using Sink=void(*)(void*,const Record&);
    using Finish=void(*)(void*,const Counts&);
private:
    std::array<TelemetryQueue<Record,Capacity>,2> queues_;
    std::thread worker_;HANDLE stop_{};
    void* context_{};Sink sink_{};Finish finish_{};
    std::atomic<uint64_t> sinkFailures_{};
    bool Drain(){
        bool any=false;Record row;
        for(size_t i=0;i<Capacity;++i)for(auto& queue:queues_)if(queue.Pop(row)){
            any=true;try{sink_(context_,row);}catch(...){++sinkFailures_;}
        }
        return any;
    }
public:
    ~AsyncTelemetry(){Stop();}
    bool Push(unsigned producer,const Record& row)noexcept{return queues_[producer].Push(row);}
    uint64_t Dropped(unsigned producer)const noexcept{return queues_[producer].Dropped();}
    Counts Snapshot()const noexcept{
        Counts out;for(unsigned i=0;i<2;++i){out.accepted[i]=queues_[i].Accepted();out.dropped[i]=queues_[i].Dropped();}
        out.sinkFailures=sinkFailures_.load(std::memory_order_relaxed);return out;
    }
    bool Start(void* context,Sink sink,Finish finish=nullptr){
        return StartWith(context,sink,finish,[](auto work){return std::thread(work);});
    }
    // The launcher seam exercises cleanup after thread creation failure without
    // exhausting OS resources. Production always uses std::thread above.
    template<class Launch>
    bool StartWith(void* context,Sink sink,Finish finish,Launch launch){
        if(worker_.joinable()||stop_||!sink)return false;
        for(auto& queue:queues_)queue.Reset();sinkFailures_=0;
        context_=context;sink_=sink;finish_=finish;
        stop_=CreateEventW(nullptr,TRUE,FALSE,nullptr);if(!stop_)return false;
        try{
            worker_=launch([this]{
                SetThreadDescription(GetCurrentThread(),L"PBZ Vision telemetry");
                SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
                while(WaitForSingleObject(stop_,25)==WAIT_TIMEOUT)Drain();
                while(Drain()){} // producers have joined, so the tail is finite
                if(finish_)try{finish_(context_,Snapshot());}catch(...){++sinkFailures_;}
            });if(worker_.joinable())return true;
        }catch(...){}
        CloseHandle(stop_);stop_=nullptr;context_=nullptr;sink_=nullptr;finish_=nullptr;return false;
    }
    Counts Stop(){
        if(worker_.joinable()){SetEvent(stop_);worker_.join();}
        if(stop_){CloseHandle(stop_);stop_=nullptr;}
        const auto result=Snapshot();for(auto& queue:queues_)queue.Reset();sinkFailures_=0;
        context_=nullptr;sink_=nullptr;finish_=nullptr;return result;
    }
};
}
