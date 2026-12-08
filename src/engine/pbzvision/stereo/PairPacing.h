#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>

namespace pbz::stereo::pairpace {
// Process-lifetime mailbox: no swapchain/resource ownership and no output-thread
// wait. A game frame may consume one credit per observed display pair, plus one
// bounded refill credit when the completed reserve has run dry.
struct Budget {
    uint64_t cycle=~uint64_t{};
    unsigned used{};
    bool Admit(uint64_t next,unsigned reserve){
        if(cycle!=next){cycle=next;used=0;}
        if(used>=(reserve?1u:2u))return false;
        ++used;return true;
    }
};
struct State {
    std::atomic<bool> requested{},live{},allowed{true},gameHookSeen{};
    std::atomic<uint64_t> cycle{},updated{},generation{},admitted{},refills{},waitMs{},timeouts{};
    std::atomic<unsigned> reserve{};
};
inline State& Data(){static State s;return s;}
inline void Configure(bool enabled){Data().requested=enabled;}
inline void Reset(){auto& s=Data();s.live=false;s.updated=0;++s.generation;}
inline void Observe(uint64_t cycle){auto& s=Data();s.cycle=cycle;s.updated=GetTickCount64();s.live=true;}
inline bool Active(){auto& s=Data();return s.allowed&&s.gameHookSeen&&s.requested&&s.live&&GetTickCount64()-s.updated.load()<100;}
inline void Wait(){
    static thread_local Budget budget;
    static thread_local uint64_t generation{};
    auto& s=Data();const auto start=GetTickCount64();
    s.gameHookSeen=true;
    for(;;){
        const auto current=s.generation.load();
        if(generation!=current){budget={};generation=current;}
        if(!Active()){budget={};break;}
        if(budget.Admit(s.cycle.load(),s.reserve.load())){++s.admitted;if(budget.used>1)++s.refills;break;}
        // Bounded wait, never hold engine/render/queue locks. A lost output
        // heartbeat or mode transition must not strand the game thread.
        if(GetTickCount64()-start>=34){++s.timeouts;break;}
        Sleep(1);
    }
    s.waitMs+=GetTickCount64()-start;
}
}
