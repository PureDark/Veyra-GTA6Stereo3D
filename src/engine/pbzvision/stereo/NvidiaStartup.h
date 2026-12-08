#pragma once
#include <cstdint>
#include <initializer_list>

namespace pbz::stereo::vision {
// IO supplies a monotonic clock, cancellable absolute waits, period writes and
// actual open/close authorizations. No renderer or menu thread sleeps here.
template<class IO> bool StartNvidia240(IO& io){
    const int64_t frequency=io.Frequency();
    for(unsigned hz:{200u,220u}){
        if(!io.Rate(hz))return false;
        const auto start=io.Now()+frequency/500; // 2 ms for the first USB arm.
        for(unsigned n=0;n<hz;++n){
            const auto target=start+int64_t(n)*frequency/hz;
            if(!io.Wait(target-frequency/1000))return false;
            // A long scheduling interruption is not a successful one-second
            // wake sequence. Never replay stale opposite-eye commands in a burst.
            if(io.Now()>target+frequency/(2*hz))return false;
            if(!io.Eye(n&1u,target))return false;
        }
        if(!io.Wait(start+frequency))return false;
    }
    return io.Rate(240);
}
}
