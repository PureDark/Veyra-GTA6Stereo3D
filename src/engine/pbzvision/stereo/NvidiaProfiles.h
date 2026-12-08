#pragma once
#include "NvidiaCadence.h"

namespace pbz::stereo::vision {
// Return references so the menu edits only the selected, independently saved profile.
template<class Settings> decltype(auto) ProfileOffset(Settings& s){
    if(s.visionProtocol==1)return (s.visionXpandSyncOffset);
    switch(NvidiaRate(s.visionSyncHz)){case 180:return (s.vision180SyncOffset);case 200:return (s.vision200SyncOffset);case 240:return (s.vision240SyncOffset);default:return (s.visionSyncOffset);}
}
template<class Settings> decltype(auto) ProfileExposure(Settings& s){
    if(s.visionProtocol==1)return (s.visionXpandExposure);
    switch(NvidiaRate(s.visionSyncHz)){case 180:return (s.vision180Exposure);case 200:return (s.vision200Exposure);case 240:return (s.vision240Exposure);default:return (s.visionExposure);}
}
template<class Settings> decltype(auto) ProfileSwap(Settings& s){
    if(s.visionProtocol!=1)switch(NvidiaRate(s.visionSyncHz)){case 180:return (s.vision180EmitterSwap);case 200:return (s.vision200EmitterSwap);case 240:return (s.vision240EmitterSwap);}
    return (s.visionEmitterSwap);
}
}
