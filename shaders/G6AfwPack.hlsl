#include "HdrColor.hlsli"
Texture2D<float4> original : register(t0);
Texture2D<float4> left : register(t1);
Texture2D<float4> right : register(t2);
Texture2D<float4> uiMask : register(t3);
RWTexture2D<float4> packed : register(u0);
SamplerState linearClamp : register(s1);
cbuffer Args : register(b0) { uint width,height,sourceEye,outputMode;uint swapEyes,padding0,padding1,padding2; }
[numthreads(8,8,1)]
void main(uint2 p:SV_DispatchThreadID){
    uint packedWidth,packedHeight;packed.GetDimensions(packedWidth,packedHeight);
    if(any(p>=uint2(packedWidth,packedHeight)))return;
    bool ou=outputMode==3;
    uint side=ou?(p.y>=packedHeight/2):(p.x>=packedWidth/2);
    float2 uv=(float2(p)+.5)/float2(packedWidth,packedHeight);
    if(ou)uv.y=frac(uv.y*2);else uv.x=frac(uv.x*2);
    uint eye=side^swapEyes;
    uint2 at=min(uint2(uv*float2(width,height)),uint2(width-1,height-1));
    if(sourceEye==3){
        packed[p]=(padding0&(1u<<eye))!=0?(eye==0?left.SampleLevel(linearClamp,uv,0):right.SampleLevel(linearClamp,uv,0)):float4(0,0,0,1);
        return;
    }
    // Preserve the composited HUD at the same screen location in both eyes.
    // Binary coverage cannot recover the alpha of the original UI layer.
    float4 color=eye==sourceEye||(sourceEye<2&&uiMask[at].a>.5)?original.SampleLevel(linearClamp,uv,0):eye==0?left.SampleLevel(linearClamp,uv,0):right.SampleLevel(linearClamp,uv,0);
    // Per-eye DLSS is linear. Encode only at the existing output boundary.
    if(padding1==1){float3 c=max(color.rgb,0);color.rgb=select(c<=.0031308,c*12.92,1.055*pow(c,1.0/2.4)-.055)+OutputDither(p,1.0/255);}
    else if(padding1==2)color.rgb=HdrEncodePq(color.rgb)+OutputDither(p,1.0/1023);
    packed[p]=color;
}
