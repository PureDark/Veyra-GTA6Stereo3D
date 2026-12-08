#pragma once
#include "../Frame.h"

namespace pbz::stereo::vision {
enum class ColorEncoding : unsigned { SDR, ScRGB, HDR10, Unsupported };
inline ColorEncoding InputEncoding(const Frame& frame){
    if(!frame.color||(!frame.colorSpaceKnown&&frame.hdr))return ColorEncoding::Unsupported;
    const auto format=frame.color->GetDesc().Format;
    const bool floating=format==DXGI_FORMAT_R16G16B16A16_FLOAT||format==DXGI_FORMAT_R32G32B32A32_FLOAT;
    const auto space=frame.colorSpaceKnown?frame.colorSpace:DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    if(space==DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709&&floating)return ColorEncoding::ScRGB;
    if(space==DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020&&format==DXGI_FORMAT_R10G10B10A2_UNORM)return ColorEncoding::HDR10;
    if(space==DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709&&!frame.hdr&&
        (floating||format==DXGI_FORMAT_R8G8B8A8_UNORM||format==DXGI_FORMAT_B8G8R8A8_UNORM||format==DXGI_FORMAT_R10G10B10A2_UNORM))return ColorEncoding::SDR;
    return ColorEncoding::Unsupported;
}
inline bool SupportsInput(const Frame& frame){return InputEncoding(frame)!=ColorEncoding::Unsupported;}
inline DXGI_COLOR_SPACE_TYPE DisplayColorSpace(ColorEncoding encoding){
    return encoding==ColorEncoding::SDR?DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709:DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
}
// Fused with the existing eye extraction: no HDR conversion texture/copy.
inline constexpr char ScanoutShader[]=R"(
Texture2D<float4> picture:register(t0);SamplerState linearSampler:register(s0);
cbuffer View:register(b0){uint eye;uint encoding;uint hudScale;uint hudEnabled;uint4 hudRow0;uint4 hudRow1;};
float4 RateOverlay(float4 scene,float2 pixel);
struct V{float4 p:SV_Position;float2 uv:TEXCOORD;};
V VS(uint id:SV_VertexID){V v;v.uv=float2((id<<1)&2,id&2);v.p=float4(v.uv*float2(2,-2)+float2(-1,1),0,1);return v;}
float3 ToPQ(float3 scRGB){
    float3 rec2020=float3(dot(scRGB,float3(.6274039,.3292830,.0433131)),
        dot(scRGB,float3(.0690973,.9195404,.0113623)),dot(scRGB,float3(.0163914,.0880133,.8955953)));
    // scRGB 1.0 = 80 nits; retain highlights until the physical HDR10 encode.
    float3 p=pow(saturate(rec2020*(80.0/10000.0)),2610.0/16384.0);
    return pow((3424.0/4096.0+(2413.0/128.0)*p)/(1+(2392.0/128.0)*p),2523.0/32.0);
}
float4 PS(V v):SV_Target{
    float4 c=picture.SampleLevel(linearSampler,float2((v.uv.x+eye)*.5,v.uv.y),0);
    return RateOverlay(float4(encoding==1?ToPQ(c.rgb):c.rgb,1),v.p.xy);
}
)";
}
