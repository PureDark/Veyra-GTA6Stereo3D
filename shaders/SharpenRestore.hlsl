#include "SharpenColor.hlsli"
Texture2D<float4> source : register(t0);
Texture2D<float4> filtered : register(t1);
Texture2D<float4> reference : register(t2);
RWTexture2D<float4> target : register(u0);
[numthreads(8,8,1)]
void main(uint2 p:SV_DispatchThreadID) {
    if(any(p>=uint2(width,height)))return;
    float4 original=source[p];
    float3 delta=Decode(filtered[p].rgb)-Decode(reference[p].rgb);
    if(!all(isfinite(delta)))delta=0;
    target[p]=float4(clamp(original.rgb+delta,-65504,65504),original.a);
}
