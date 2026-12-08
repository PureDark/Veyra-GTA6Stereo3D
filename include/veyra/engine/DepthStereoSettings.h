#pragma once
#include <cmath>
#include <cstdint>
#include <array>
#include <string>
#include <algorithm>
namespace veyra::engine {
inline constexpr unsigned AlternateEyeFirstMode=6;
inline constexpr unsigned MonoFlatMode=7;
struct StereoSettings {
    unsigned output = 0; // Mono, side by side, LeiaSR, over-under, NVIDIA 3D Vision
    unsigned model = 0;  // Persisted order: ZipDepth, DAV2, VDA, metric indoor/outdoor/video, MoGe-2
    unsigned strength = 20; // total disparity span in thousandths of one eye's width
    unsigned convergence = 50; // percentage of the normalized inverse-depth range
    unsigned horizontalFov = 90; // degrees, used for metric reprojection
    bool autoMogeFov = true;
    // Explicit physical controls; legacy aggregate callers keep their original interpretation.
    bool physicalParameters=false,swapEyes=false;
    unsigned eyeSeparationMm=64,convergenceMm=3000;
    unsigned projectionMode=0; // 0 manual, 1 physical window, 4 Sandbox, 5 Keep FOV; native control is opt-in.
    unsigned referenceDepthMm=3000,referenceScalePercent=100,keepFovConstraint=0;
    unsigned screenWidthMm=600,viewingDistanceMm=600,physicalEyeSeparationMm=64;
    bool cameraEnabled=false,headFollow=false;
    std::string cameraAddress="";
    unsigned cameraPort=51826,afwMode=1,cameraWorldScalePercent=100,cameraScalePercent=100;
    bool afwClearBeforeWarp=false,afwDebug=false;
    bool afwEdgeSnap=false;
    bool afwHighQuality=false;
    bool pdFrameGeneration=false;
    unsigned pdFgBackend=1;
    unsigned afwIgnoreMotionHundredths=250;
    int cameraDistanceMm=0,cameraFovOffset=0;
    unsigned headGainPercent=100,headLimitMm=150,headSmoothingPercent=30,cameraRecenter=0;
    unsigned nativeNearMicrometers=100000,nativeFarMm=0; // User calibration until camera metadata is supplied.
    bool nativeReversed=true;
    unsigned visionProtocol=0,visionSyncHz=120;
    bool visionBlackFrames=true,visionShowRates=true;
    std::array<int,5> visionOffsets{4500,-800,-800,-800,0};
    std::array<unsigned,5> visionExposures{3000,3000,3000,3000,3000};
    std::array<bool,5> visionSwaps{true,true,true,true,true};
    unsigned pdFgMultiplier=2;
    unsigned visionProfile() const { return visionProtocol?4:visionSyncHz==180?1:visionSyncHz==200?2:visionSyncHz==240?3:0; }
    bool physicalDepth() const {return usesMeters()||transport();}
    bool transport() const { return model==7; }
    bool usesMeters() const { return model>=3 && model<=6; }
    bool valid() const { return std::all_of(gripPositionMm.begin(),gripPositionMm.end(),[](int v){return v>=-300&&v<=300;}) && std::all_of(gripRotationDegrees.begin(),gripRotationDegrees.end(),[](int v){return v>=-180&&v<=180;}) && simulatedHmdProfile<=1 && simulatedHmdMotion<=3 && pdFgMultiplier>=2 && pdFgMultiplier<=6 && pdFgBackend>=1 && pdFgBackend<=3 && output<=4 && model<=7 && horizontalFov>=30 && horizontalFov<=150 && strength<=40 && convergence<=100 && eyeSeparationMm<=800 && convergenceMm>=100 && convergenceMm<=100000 &&
        (projectionMode==0||projectionMode==1||projectionMode==4||projectionMode==5) && referenceDepthMm>=100 && referenceDepthMm<=20000 &&
        referenceScalePercent>=10 && referenceScalePercent<=100 && keepFovConstraint<=1 && screenWidthMm<=3000 &&
        viewingDistanceMm>=100 && viewingDistanceMm<=2500 && physicalEyeSeparationMm<=100 &&
        nativeNearMicrometers>=1 && nativeNearMicrometers<=10000000 && (nativeFarMm==0||nativeFarMm>nativeNearMicrometers/1000.f) &&
        cameraPort>0 && cameraPort<=65535 && cameraAddress.size()<=64 && afwMode<=MonoFlatMode && (monoDistanceMm==0||(monoDistanceMm>=100&&monoDistanceMm<=100000)) && afwIgnoreMotionHundredths>=10 && afwIgnoreMotionHundredths<=10000 &&
        cameraWorldScalePercent>=10 && cameraWorldScalePercent<=100 && cameraScalePercent>=10 && cameraScalePercent<=1000 &&
        cameraDistanceMm>=-10000 && cameraDistanceMm<=10000 && cameraFovOffset>=-45 && cameraFovOffset<=45 &&
        headGainPercent<=200 && headLimitMm<=200 && headSmoothingPercent<=100 && visionProtocol<=1 && (visionSyncHz==120||visionSyncHz==180||visionSyncHz==200||visionSyncHz==240) &&
        std::all_of(visionOffsets.begin(),visionOffsets.end(),[](int v){return v>=-8000&&v<=8000;}) &&
        std::all_of(visionExposures.begin(),visionExposures.end(),[](unsigned v){return v>=500&&v<=7000;}); }
    bool pedMaskPreview=false;
    uint64_t dataModeCommand=0;bool dataModeEnabled=false; // UI action, never persisted.
    unsigned monoDistanceMm=3000; // 0: infinity; presentation-only, never sent to PS5.
    bool monoCamera() const { return afwMode==5||afwMode==MonoFlatMode; }
    bool flatMono() const { return afwMode==MonoFlatMode; }
    bool monoStatic=true,monoL1=true,monoVehicles=true,monoMeasure=false;
    std::array<int,6> gripPositionMm{},gripRotationDegrees{};
    bool openXr=false;
    bool openXrVrik=true;
    bool simulatedHmd=false;
    bool simulatedVrik=false;
    unsigned simulatedHmdProfile=0,simulatedHmdMotion=0;
    bool operator==(const StereoSettings&) const = default;
};
struct StereoProjectionParameters {float baseline=0,convergence=3;bool valid=true,limited=false;};
inline StereoProjectionParameters stereoProjection(const StereoSettings& s,float tanHalfFov,float screenWidthMeters) {
    StereoProjectionParameters p{s.eyeSeparationMm*.001f,s.convergenceMm*.001f};
    if(s.projectionMode!=5)return p;
    // PBZ ScreenProjection.h KeepFovProjection, horizontal equivalent for square pixels.
    // This changes stereo separation/convergence only; source camera/FOV stays untouched.
    const double f=screenWidthMeters/(2.*tanHalfFov),distance=s.viewingDistanceMm*.001,ipd=s.physicalEyeSeparationMm*.001,z=s.referenceDepthMm*.001;
    const double perceived=s.keepFovConstraint?distance*(s.referenceScalePercent*.01)*z/f:distance;
    const double denominator=f+perceived-distance;
    if(!std::isfinite(perceived)||screenWidthMeters<=0||f<=0||denominator<=1e-8)return {0,3,false};
    const double baseline=ipd*z/perceived;
    double convergence=f*z/denominator;
    if(f*baseline/convergence>ipd*(1.+1e-5)){convergence=f*baseline/(ipd*.98);p.limited=true;}
    if(!std::isfinite(baseline)||!std::isfinite(convergence)||baseline<0||convergence<.1||convergence>100)return {0,3,false};
    p.baseline=float(baseline);p.convergence=float(convergence);return p;
}
inline std::array<float,2> nativeDepthCoefficients(const StereoSettings& s) {
    const float n=s.nativeNearMicrometers*1e-6f,f=s.nativeFarMm*.001f;
    float a=f>0?-n/(f-n):0,b=f>0?n*f/(f-n):n;
    return s.nativeReversed?std::array<float,2>{a,b}:std::array<float,2>{1-a,-b};
}
}
