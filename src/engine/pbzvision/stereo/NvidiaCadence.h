#pragma once
#include <cstdint>

namespace pbz::stereo::vision {
#ifdef PBZ_VISION_NVIDIA240_TEST
inline unsigned NvidiaTestSyncHz=240; // Set before Attach; never changed in flight.
#endif
constexpr unsigned NvidiaRate(unsigned hz){return hz==180||hz==200||hz==240?hz:120u;}
// NVIDIA 120 repeats each eye on a 240 Hz display. Higher rates use one
// refresh per eye at the matching physical display rate. XPAND remains 240 Hz.
struct Cadence {
    unsigned protocol{};
    unsigned nvidiaSyncHz{120};
#ifdef PBZ_VISION_NVIDIA240_TEST
    bool testSingleRefresh=NvidiaTestSyncHz==240;
#endif
    constexpr bool Xpand()const{return protocol==1;}
    constexpr bool SingleRefresh()const{
#ifdef PBZ_VISION_NVIDIA240_TEST
        return testSingleRefresh; // Standalone probe and its 120 Hz control.
#else
        return Xpand()||NvidiaRate(nvidiaSyncHz)!=120;
#endif
    }
    constexpr bool Nvidia240()const{return !Xpand()&&SyncHz()==240;}
    constexpr unsigned SyncHz()const{
#ifdef PBZ_VISION_NVIDIA240_TEST
        return SingleRefresh()?240u:120u;
#else
        return Xpand()?240u:NvidiaRate(nvidiaSyncHz);
#endif
    }
    constexpr unsigned OutputHz()const{return SingleRefresh()?SyncHz():240u;}
    constexpr unsigned PairRefreshes()const{return SingleRefresh()?2u:4u;}
    constexpr unsigned Eye(unsigned phase)const{return SingleRefresh()?(phase&1u):((phase&3u)/2u);}
    constexpr bool First(unsigned phase)const{return SingleRefresh()||!(phase&1u);}
    constexpr bool PairStart(unsigned phase)const{return phase%PairRefreshes()==0;}
    constexpr bool Blank(unsigned phase,bool requested)const{return !SingleRefresh()&&requested&&(phase&1u);}
    constexpr int64_t Cycle(int64_t sequence)const{return sequence/PairRefreshes();}
};
}
