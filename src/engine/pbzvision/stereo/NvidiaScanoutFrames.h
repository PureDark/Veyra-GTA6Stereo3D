#pragma once
#include <cstdint>
#include "NvidiaCadence.h"

namespace pbz::stereo::vision {
// Each image contributes once, after both eyes are observed in one scanout cycle.
struct ScanoutFrames {
    uint64_t real{},generated{};

    void Interrupt(){eyes=0;}
    void Observe(uint64_t image,int64_t slot,bool interpolated,Cadence cadence={}){
        if(!image||image<=completedImage||image<observedImage)return;
        const auto cycle=cadence.Cycle(slot);
        if(observedImage!=image||observedCycle!=cycle){
            observedImage=image;observedCycle=cycle;eyes=0;
        }
        eyes|=1u<<cadence.Eye(unsigned(slot));
        if(eyes!=3)return;
        completedImage=image;
        if(interpolated)++generated;
        else ++real;
    }
private:
    uint64_t completedImage{},observedImage{};
    int64_t observedCycle{};
    unsigned eyes{};
};
}
