#pragma once
#include "veyra/engine/NativeDlssSettings.h"
#include "veyra/engine/DepthStereoSettings.h"
#include <QVariantMap>
namespace veyra::ui {
inline engine::NativeDlssSettings readNativeDlssSettings(const QVariantMap& prefs) {
    return {prefs.value("nativeDlssEnabled",false).toBool(),prefs.value("nativeDlssModel",0).toUInt()};
}
inline engine::StereoSettings readStereoSettings(const QVariantMap& prefs) {
    auto number=[&](const char* key,int value){return prefs.value(QString::fromLatin1(key),value).toInt();};
    auto flag=[&](const char* key,bool value){return prefs.value(QString::fromLatin1(key),value).toBool();};
    engine::StereoSettings s{unsigned(number("stereoOutput",0)),unsigned(number("stereoModel",0)),
        unsigned(number("stereoStrength",20)),unsigned(number("stereoConvergence",50)),
        unsigned(number("stereoFov",90)),flag("stereoAutoFov",true)};
    s.physicalParameters=true;
    s.eyeSeparationMm=unsigned(number("stereoEyeSeparationMm",64));
    s.convergenceMm=unsigned(number("stereoConvergenceMm",3000));
    s.projectionMode=unsigned(number("stereoProjection",0));
    s.referenceDepthMm=unsigned(number("stereoReferenceDepthMm",3000));
    s.referenceScalePercent=unsigned(number("stereoReferenceScale",100));
    s.keepFovConstraint=unsigned(number("stereoKeepFovConstraint",0));
    s.screenWidthMm=unsigned(number("stereoScreenWidthMm",600));
    s.viewingDistanceMm=unsigned(number("stereoViewingDistanceMm",600));
    s.physicalEyeSeparationMm=unsigned(number("stereoPhysicalIpdMm",64));
    s.cameraEnabled=flag("stereoCameraEnabled",false);
    s.cameraAddress=prefs.value("stereoCameraAddress","").toString().toStdString();
    s.cameraPort=unsigned(number("stereoCameraPort",51826));
    s.afwMode=unsigned(number("stereoAfwMode",1));
    s.monoDistanceMm=unsigned(number("stereoMonoDistanceMm",3000));
    s.monoStatic=flag("stereoMonoStatic",true);s.monoL1=flag("stereoMonoL1",true);
    s.monoVehicles=flag("stereoMonoVehicles",true);s.monoMeasure=flag("stereoMonoMeasure",false);
    s.afwClearBeforeWarp=flag("stereoAfwClearBeforeWarp",false);
    s.pdFgBackend=unsigned(number("stereoPdFgBackend",1));
    s.pdFgMultiplier=s.pdFgBackend==2?2u:unsigned(number("stereoPdFgMultiplier",2));
    s.pdFrameGeneration=flag("stereoPdFrameGeneration",false);
    s.afwHighQuality=flag("stereoAfwHighQuality",false);
    s.afwEdgeSnap=flag("stereoAfwEdgeSnap",false);
    s.pedMaskPreview=flag("stereoPedMaskPreview",false);
    s.afwDebug=flag("stereoAfwDebug",false);
    s.afwIgnoreMotionHundredths=unsigned(number("stereoAfwIgnoreMotion",250));
    s.cameraWorldScalePercent=unsigned(number("stereoWorldScale",100));
    s.cameraScalePercent=unsigned(number("stereoCameraScale",100));
    s.cameraDistanceMm=number("stereoCameraDistanceMm",0);s.cameraFovOffset=number("stereoCameraFovOffset",0);
    s.headFollow=flag("stereoHeadFollow",false);s.headGainPercent=unsigned(number("stereoHeadGain",100));
    s.headLimitMm=unsigned(number("stereoHeadLimitMm",150));s.headSmoothingPercent=unsigned(number("stereoHeadSmoothing",30));
    s.cameraRecenter=unsigned(number("stereoCameraRecenter",0));
    s.nativeNearMicrometers=unsigned(number("stereoNativeNearUm",100000));
    s.nativeFarMm=unsigned(number("stereoNativeFarMm",0));
    s.visionProtocol=unsigned(number("stereoVisionProtocol",0));
    s.visionSyncHz=unsigned(number("stereoVisionHz",120));
    s.swapEyes=flag("stereoSwapEyes",false);
    s.nativeReversed=flag("stereoNativeReversed",true);
    s.visionBlackFrames=flag("stereoVisionBlack",true);
    s.visionShowRates=flag("stereoVisionRates",true);
    s.visionOffsets[0]=number("stereoVisionOffset120",4500);
    s.visionExposures[0]=unsigned(number("stereoVisionExposure120",3000));
    s.visionSwaps[0]=flag("stereoVisionSwap120",true);
    s.visionOffsets[1]=number("stereoVisionOffset180",-800);
    s.visionExposures[1]=unsigned(number("stereoVisionExposure180",3000));
    s.visionSwaps[1]=flag("stereoVisionSwap180",true);
    s.visionOffsets[2]=number("stereoVisionOffset200",-800);
    s.visionExposures[2]=unsigned(number("stereoVisionExposure200",3000));
    s.visionSwaps[2]=flag("stereoVisionSwap200",true);
    s.visionOffsets[3]=number("stereoVisionOffset240",-800);
    s.visionExposures[3]=unsigned(number("stereoVisionExposure240",3000));
    s.visionSwaps[3]=flag("stereoVisionSwap240",true);
    s.visionOffsets[4]=number("stereoVisionOffsetXpand",0);
    s.visionExposures[4]=unsigned(number("stereoVisionExposureXpand",3000));
    s.visionSwaps[4]=flag("stereoVisionSwapXpand",true);
    s.simulatedHmd=flag("stereoSimulatedHmd",false);
    s.simulatedVrik=flag("stereoSimulatedVrik",false);
    s.simulatedHmdProfile=unsigned(number("stereoSimulatedHmdProfile",0));
    s.simulatedHmdMotion=unsigned(number("stereoSimulatedHmdMotion",0));
    s.openXr=flag("stereoOpenXr",false)&&!s.simulatedHmd;
    s.openXrVrik=flag("stereoOpenXrVrik",true);
    s.gripPositionMm[0]=number("stereoGripLPosXmm",0);s.gripRotationDegrees[0]=number("stereoGripLRotXdeg",0);
    s.gripPositionMm[1]=number("stereoGripLPosYmm",0);s.gripRotationDegrees[1]=number("stereoGripLRotYdeg",0);
    s.gripPositionMm[2]=number("stereoGripLPosZmm",0);s.gripRotationDegrees[2]=number("stereoGripLRotZdeg",0);
    s.gripPositionMm[3]=number("stereoGripRPosXmm",0);s.gripRotationDegrees[3]=number("stereoGripRRotXdeg",0);
    s.gripPositionMm[4]=number("stereoGripRPosYmm",0);s.gripRotationDegrees[4]=number("stereoGripRRotYdeg",0);
    s.gripPositionMm[5]=number("stereoGripRPosZmm",0);s.gripRotationDegrees[5]=number("stereoGripRRotZdeg",0);
    if(s.openXr){
        s.output=1;s.model=7;s.cameraEnabled=true;s.swapEyes=false;s.afwDebug=false;s.pedMaskPreview=false;

    }
    if(s.flatMono()&&s.output){s.output=1;s.afwDebug=false;s.pedMaskPreview=false;}
    return s;
}
}
