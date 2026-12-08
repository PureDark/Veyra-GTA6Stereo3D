#include "HdrColor.hlsli"
#include "NativePreviewBadge.hlsli"
Texture2D<float4> source : register(t0);
RWTexture2D<float4> output : register(u0);
cbuffer Args : register(b0){uint width,height,badge,hdrMode,original,videoHdr;uint fullSbs,reserved;}
[numthreads(16,16,1)]
void main(uint2 p:SV_DispatchThreadID){
    if(any(p>=uint2(width,height)))return;
    uint2 eyePixel=p;uint eyeWidth=fullSbs?width/2:width;
    if(fullSbs)eyePixel.x%=eyeWidth;
    float4 color=source.Load(int3(original?eyePixel:p,0));
    // Both render-input preview and the final processed frame enter recording
    // with identical dimensions, transfer function and texture format.
    if(original){
        if(videoHdr)color.rgb*=203.0/80.0;
        if(hdrMode==2)color.rgb=HdrEncodePq(color.rgb);
        else if(hdrMode==0)color.rgb=lerp(1.055*pow(max(color.rgb,0),1.0/2.4)-0.055,color.rgb*12.92,step(color.rgb,0.0031308));
    }
    color.rgb=NativePreviewBadge(color.rgb,(float2(eyePixel)+0.5)/float2(eyeWidth,height),float2(eyeWidth,height),badge,hdrMode);
    output[p]=color;
}
