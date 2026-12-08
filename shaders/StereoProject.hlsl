Texture2D<float4> guide : register(t0);
Texture2D<float4> mono : register(t1);
Texture2D<float> envelope : register(t2);
Buffer<float> calibration : register(t3);
SamplerState linearClamp : register(s1);
RWTexture2D<uint> lowerTap : register(u0);
RWTexture2D<uint> upperTap : register(u1);
RWTexture2D<float> sourceShift : register(u2);
cbuffer Params : register(b0) { uint width,height,dw,dh; float strength,convergence; uint passFlags,transfer; };
#include "StereoColor.hlsli"

// The quadratic kernel goes continuously to zero as a tap leaves the footprint.
float spatialWeight(float x) {
    x=abs(x);
    float tail=max(1.5-x,0);
    return x<0.5 ? 0.75-x*x : 0.5*tail*tail;
}
float guidedDepth(uint2 p) {
    float2 uv=(float2(p)+0.5)*float2(dw,dh)/float2(width,height)-0.5;
    int2 center=int2(floor(uv+0.5));
    float3 rgb=modelRgb(mono[p].rgb,transfer);
    float weighted=0, weights=0;
    [unroll] for (int y=-1;y<=1;++y) {
        float wy=spatialWeight(center.y+y-uv.y);
        [unroll] for (int x=-1;x<=1;++x) {
            int2 tap=center+int2(x,y);
            float4 sample=guide[clamp(tap,int2(0,0),int2(dw,dh)-1)];
            float3 delta=sample.rgb-rgb;
            float weight=wy*spatialWeight(tap.x-uv.x)*exp2(-min(16.0,64*dot(delta,delta)));
            weighted+=sample.a*weight;
            weights+=weight;
        }
    }
    // Interpolate the model-grid dilation to keep antialiased silhouette pixels
    // on the foreground surface as the contour crosses a model texel.
    float front=envelope.SampleLevel(linearClamp,(float2(p)+0.5)/float2(width,height),0);
    return (passFlags&8)?saturate(weighted/weights):max(front-0.025,saturate(weighted/weights));
}
void splat(uint2 src,float x,uint eyeOffset,uint key) {
    int low=(int)floor(x);
    uint highWeight=(uint)round(frac(x)*255);
    if (highWeight<255 && low>=0 && low<int(width))
        InterlockedMax(lowerTap[uint2(eyeOffset+low,src.y)],key|((255-highWeight)<<14));
    if (highWeight && low+1>=0 && low+1<int(width))
        InterlockedMax(upperTap[uint2(eyeOffset+low+1,src.y)],key|(highWeight<<14));
}
[numthreads(8,8,1)]
void main(uint2 p : SV_DispatchThreadID) {
    if (any(p>=uint2(width,height))) return;
    if (passFlags & 1) {
        lowerTap[p]=0;
        upperTap[p]=0;
        lowerTap[p+uint2(width,0)]=0;
        upperTap[p+uint2(width,0)]=0;
        return;
    }
    float q=guidedDepth(p);
    float scale=(passFlags & 4) ? strength/calibration[1] : strength;
    float center=convergence;
    if((passFlags&8)&&calibration[2]>0){scale=calibration[4];center=calibration[3];}
    float shift=clamp((q-center)*width*scale*0.5,-48,48);
    if (passFlags & 2) sourceShift[p]=shift;
    // High bits order surfaces front to back. Zero denotes an uncovered pixel.
    uint key=((1u+(uint)round(q*1022))<<22)|p.x;
    splat(p,p.x+shift,0,key);
    splat(p,p.x-shift,width,key);
}
