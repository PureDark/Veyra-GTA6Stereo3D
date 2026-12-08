#pragma once
#include "G6CameraProtocol.h"
#include "veyra/engine/DepthStereoSettings.h"
namespace veyra::pipeline::g6 {
inline g6a_control cameraControl(const engine::StereoSettings& s,uint32_t version){
    g6a_control c{};c.settings=version;c.enabled=s.cameraEnabled&&s.transport()&&s.output&&(!s.monoCamera()||s.simulatedHmd||s.openXr);
    c.projection=s.projectionMode;c.eye_separation=s.eyeSeparationMm*.001f;c.convergence=s.convergenceMm*.001f;
    c.reference_depth=s.referenceDepthMm*.001f;c.reference_scale=s.referenceScalePercent*.01f;
    c.screen_width=s.screenWidthMm*.001f;c.screen_height=c.screen_width*9.f/16.f;
    c.viewing_distance=s.viewingDistanceMm*.001f;c.physical_ipd=s.physicalEyeSeparationMm*.001f;
    c.eyes[0]=-c.physical_ipd*.5f;c.eyes[3]=-c.eyes[0];c.eyes[2]=c.eyes[5]=c.viewing_distance;
    c.world_scale=s.cameraWorldScalePercent*.01f;c.camera_scale=s.cameraScalePercent*.01f;c.camera_distance=s.cameraDistanceMm*.001f;
    c.horizontal_fov_offset=float(s.cameraFovOffset);c.head_gain=s.headGainPercent*.01f;
    c.head_limit=s.headLimitMm*.001f;c.head_smoothing=s.headSmoothingPercent*.01f;
    c.keep_fov_constraint=s.keepFovConstraint;c.recenter=s.cameraRecenter;// The sender uses the existing combined capture protocol for both PC compositors.
    c.warp_mode=s.afwMode>=4 ? 3 : s.afwMode;
    if(s.simulatedHmd||s.openXr)c.projection=s.monoCamera()?G6A_OPENXR_MONO:G6A_OPENXR_FOV;
    return c;
}
}
