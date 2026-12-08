#pragma once
#include "G6CameraProtocol.h"
#include "G6VrikProtocol.h"
#include "OpenXrInput.h"
#include <array>
#include <optional>
#include <algorithm>
#include <cmath>
#include <cstdint>
namespace veyra::pipeline {
struct XrEyeCamera {
    std::array<float,4> orientation{0,0,0,1};
    std::array<float,3> position{};
    // Tangents at the left, right, bottom and top edges of the supplied pixels.
    std::array<float,4> tangent{};
};
struct XrCameraPair {
    XrEyeCamera eye[2];
    uint64_t space=0, sample=0;
    int64_t time=0;
    // Grip locations sampled with these eyes, at the same time and space.
    std::optional<std::array<g6v_tracking_pose,2>> grips;
    std::optional<std::array<XrControllerInput,2>> controls;
};
inline bool xrWireCamera(const XrCameraPair& pair,g6a_vr_pose& wire){
    wire={};
    if(!pair.space||!pair.sample||pair.time<=0)return false;
    for(unsigned e=0;e<2;++e){
        const auto& eye=pair.eye[e];const auto& t=eye.tangent;
        float norm=0;
        for(float v:eye.orientation){if(!std::isfinite(v))return false;norm+=v*v;}
        if(!(norm>.999f&&norm<1.001f))return false;
        for(float v:eye.position)if(!std::isfinite(v)||std::abs(v)>32.f)return false;
        for(float n:t)if(!std::isfinite(n))return false;
        if(t[1]<=t[0]||t[3]<=t[2])return false;
        const float y=2.f/std::max(t[3]-t[2],(t[1]-t[0])*9.f/16.f);
        if(!(y>.03f&&y<20.f))return false;
        std::copy(eye.position.begin(),eye.position.end(),wire.position[e]);
        std::copy(eye.orientation.begin(),eye.orientation.end(),wire.rotation[e]);
        wire.focal_y[e]=y;
        wire.principal[e][0]=(t[1]+t[0])*.5f*y*9.f/16.f;
        wire.principal[e][1]=(t[3]+t[2])*.5f*y;
        for(float v:wire.principal[e])if(!std::isfinite(v)||std::abs(v)>2.f)return false;
    }
    return true;
}
// Exact per-eye frusta, independently sampled into the fixed transport raster.
inline bool xrWireCamera(const XrCameraPair& pair,g6a_vr_fov& wire){
    wire={};
    if(!xrWireCamera(pair,wire.pose))return false;
    for(unsigned e=0;e<2;++e){
        const auto& t=pair.eye[e].tangent;
        const float x=2.f/(t[1]-t[0]),y=2.f/(t[3]-t[2]);
        if(!(x>.03f&&x<20.f&&y>.03f&&y<20.f))return false;
        wire.focal_x[e]=x;wire.pose.focal_y[e]=y;
        wire.pose.principal[e][0]=(t[1]+t[0])*.5f*x;
        wire.pose.principal[e][1]=(t[3]+t[2])*.5f*y;
        for(float v:wire.pose.principal[e])if(!std::isfinite(v)||std::abs(v)>2.f)return false;
    }
    return true;
}
// A cyclopean source encloses both real asymmetric/canted eye frusta. The
// original pair stays attached to the applied command for exact PC synthesis.
inline std::optional<XrCameraPair> xrMonoSource(const XrCameraPair& pair){
    g6a_vr_fov check{};
    if(!xrWireCamera(pair,check))return {};
    auto source=pair;
    const auto& q=pair.eye[0].orientation;
    auto rotate=[](const std::array<float,4>& q,std::array<float,3> p){
        const std::array<float,3> t{2*(q[1]*p[2]-q[2]*p[1]),2*(q[2]*p[0]-q[0]*p[2]),2*(q[0]*p[1]-q[1]*p[0])};
        return std::array<float,3>{p[0]+q[3]*t[0]+q[1]*t[2]-q[2]*t[1],p[1]+q[3]*t[1]+q[2]*t[0]-q[0]*t[2],p[2]+q[3]*t[2]+q[0]*t[1]-q[1]*t[0]};
    };
    auto& t=source.eye[0].tangent;
    for(unsigned x=0;x<2;++x)for(unsigned y=2;y<4;++y){
        const auto& other=pair.eye[1];auto ray=rotate(other.orientation,{other.tangent[x],other.tangent[y],-1});
        ray=rotate({-q[0],-q[1],-q[2],q[3]},ray);if(!(ray[2]<-1e-5f))return {};
        const float rx=ray[0]/-ray[2],ry=ray[1]/-ray[2];
        t[0]=std::min(t[0],rx);t[1]=std::max(t[1],rx);t[2]=std::min(t[2],ry);t[3]=std::max(t[3],ry);
    }
    for(unsigned j=0;j<3;++j)source.eye[0].position[j]=(pair.eye[0].position[j]+pair.eye[1].position[j])*.5f;
    source.eye[1]=source.eye[0];return source;
}
inline bool xrMonoEyeOffsets(const XrCameraPair& pair,std::array<float,6>& offsets){
    const auto source=xrMonoSource(pair);if(!source)return false;
    const auto& q=source->eye[0].orientation;
    const std::array<float,3> u{-q[0],-q[1],-q[2]};
    auto cross=[](const auto& a,const auto& b){return std::array<float,3>{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};};
    for(unsigned e=0;e<2;++e){
        std::array<float,3> d{};for(unsigned j=0;j<3;++j)d[j]=pair.eye[e].position[j]-source->eye[0].position[j];
        auto t=cross(u,d);for(float& v:t)v*=2;const auto c=cross(u,t);
        for(unsigned j=0;j<3;++j)offsets[e*3+j]=d[j]+q[3]*t[j]+c[j];
    }
    return true;
}
// Identical cyclopean pixels in both eyes. Offset only the submitted frusta:
// a pixel at tangent x is seen at x-eyeX/d, so corresponding rays meet at d.
// Zero distance means parallel rays (infinity). The preview texture is untouched.
inline std::optional<XrCameraPair> xrFlatMonoViews(const XrCameraPair& pair,unsigned distanceMm){
    auto source=xrMonoSource(pair);std::array<float,6> offsets{};
    if(!source||!xrMonoEyeOffsets(pair,offsets)||(distanceMm&&distanceMm<100))return {};
    for(unsigned e=0;e<2;++e){
        source->eye[e].position=pair.eye[e].position;
        const float shift=distanceMm?-offsets[e*3]/(distanceMm*.001f):0;
        source->eye[e].tangent[0]+=shift;source->eye[e].tangent[1]+=shift;
    }
    return source;
}
// Native mono FG interpolates screen-space A/B motion. Match each generated
// phase with the same temporal fraction instead of tagging every phase as B.
inline XrCameraPair xrInterpolateViews(const XrCameraPair& a,const XrCameraPair& b,float t){
    auto result=b;t=std::clamp(t,0.f,1.f);
    for(unsigned e=0;e<2;++e){
        const auto& qa=a.eye[e].orientation;const auto& qb=b.eye[e].orientation;
        float dot=0;for(unsigned j=0;j<4;++j)dot+=qa[j]*qb[j];
        const float sign=dot<0?-1.f:1.f;dot=std::clamp(std::abs(dot),0.f,1.f);
        float wa=1-t,wb=t;
        if(dot<.9995f){const float angle=std::acos(dot),s=std::sin(angle);wa=std::sin((1-t)*angle)/s;wb=std::sin(t*angle)/s;}
        float norm=0;
        for(unsigned j=0;j<4;++j){float v=wa*qa[j]+wb*sign*qb[j];result.eye[e].orientation[j]=v;norm+=v*v;}
        for(float& v:result.eye[e].orientation)v/=std::sqrt(norm);
        for(unsigned j=0;j<3;++j)result.eye[e].position[j]=a.eye[e].position[j]*(1-t)+b.eye[e].position[j]*t;
        for(unsigned j=0;j<4;++j)result.eye[e].tangent[j]=a.eye[e].tangent[j]*(1-t)+b.eye[e].tangent[j]*t;
    }
    result.time=a.time+int64_t((b.time-a.time)*double(t));return result;
}
inline std::optional<g6v_tracking> xrTrackedBody(const g6a_control& c,const std::optional<XrCameraPair>& views,bool enabled){
    g6v_tracking t{};t.session=c.session;t.client_nonce=c.client_nonce;t.sequence=c.sequence;t.settings=c.settings;
    if(!enabled||!g6a_xr_fov(c.projection))return t;
    // No release packet on a transient tracking miss. PS5 holds the last valid
    // sample for its existing 500 ms timeout; stale data gets no new timestamp.
    if(!c.enabled||!c.head_valid||!views||!views->grips||views->sample!=c.sensor_frame)return {};
    t.enabled=1;t.valid=7;t.sensor_frame=views->sample;
    for(unsigned j=0;j<3;++j)t.pose[0].position[j]=(views->eye[0].position[j]+views->eye[1].position[j])*.5f;
    for(unsigned j=0;j<4;++j)t.pose[0].rotation[j]=views->eye[0].orientation[j];
    t.pose[1]=(*views->grips)[0];t.pose[2]=(*views->grips)[1];
    if(!g6v_tracking_valid(&t))return {};
    return t;
}
inline bool xrImageLens(XrEyeCamera& eye,const float* p){
    if(!(p[0]>.01f&&p[5]>.01f&&p[11]==-1))return false;
    eye.tangent={(p[8]-1)/p[0],(p[8]+1)/p[0],(p[9]-1)/p[5],(p[9]+1)/p[5]};
    return std::all_of(eye.tangent.begin(),eye.tangent.end(),[](float v){return std::isfinite(v);});
}
}
