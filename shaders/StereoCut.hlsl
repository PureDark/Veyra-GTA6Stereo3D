#include "StereoColor.hlsli"
Texture2D<float4> mono : register(t0);
Buffer<float> previous : register(t1);
RWBuffer<float> sceneCut : register(u0);
SamplerState linearClamp : register(s1);
cbuffer Params : register(b0) { uint width,height,temporal,resetHistory,transfer; };
groupshared float difference[256];
[numthreads(256,1,1)]
void main(uint i : SV_GroupIndex) {
    if (resetHistory) { if (i==0) sceneCut[0]=1; return; }
    uint plane=width*height, base=temporal ? 3*plane : 0;
    float sum=0;
    for (uint j=i; j<2048; j+=256) {
        uint2 p=uint2(((j%64)+0.5)*width/64, ((j/64)+0.5)*height/32);
        uint k=base+p.y*width+p.x;
        float3 prior=float3(previous[k],previous[k+plane],previous[k+2*plane]);
        float3 current=modelRgb(mono.SampleLevel(linearClamp,(float2(p)+0.5)/float2(width,height),0).rgb,transfer);
        sum+=dot(abs(prior-current),float3(0.299,0.587,0.114));
    }
    difference[i]=sum;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride=128; stride; stride>>=1) {
        if (i<stride) difference[i]+=difference[i+stride];
        GroupMemoryBarrierWithGroupSync();
    }
    if (i==0) sceneCut[0]=difference[0]>0.22*2048 ? 1 : 0;
}
