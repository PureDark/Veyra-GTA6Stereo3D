Texture2D<float4> mono : register(t0);
RWBuffer<float> tensor : register(u0);
SamplerState linearClamp : register(s1);
cbuffer Params : register(b0) { uint width, height, temporal, resetHistory, transfer; };
#include "StereoColor.hlsli"
Buffer<float> sceneCut : register(t1);
[numthreads(8,8,1)]
void main(uint2 p : SV_DispatchThreadID) {
    if (any(p >= uint2(width,height))) return;
    float3 rgb = modelRgb(mono.SampleLevel(linearClamp, (float2(p)+0.5)/float2(width,height), 0).rgb,transfer);
    uint plane = width*height, i = p.y*width+p.x;
    [unroll] for (uint c=0; c<3; ++c) {
        uint j = i + c*plane;
        if (temporal) {
            tensor[j] = sceneCut[0]!=0 ? rgb[c] : tensor[j + 3*plane];
            tensor[j + 3*plane] = rgb[c];
        } else tensor[j] = rgb[c];
    }
}
