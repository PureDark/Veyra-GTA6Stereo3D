#include "SharpenColor.hlsli"
Texture2D<float4> source : register(t0);
RWTexture2D<float4> target : register(u0);
[numthreads(8,8,1)]
void main(uint2 p:SV_DispatchThreadID) {
    if(any(p>=uint2(width,height)))return;
    float4 c=source[p];target[p]=float4(Encode(c.rgb),c.a);
}
