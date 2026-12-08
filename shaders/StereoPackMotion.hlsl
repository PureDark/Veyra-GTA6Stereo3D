// Map current->previous mono pixel motion into the packed eye that owns this pixel.
Texture2D<float2> monoMotion : register(t0);
Texture2D<uint> lowerTap : register(t1);
Texture2D<uint> upperTap : register(t2);
Texture2D<float> previousShift : register(t3);
Texture2D<float> currentShift : register(t4);
Buffer<float> sceneCut : register(t5);
RWTexture2D<float2> packedMotion : register(u0);
SamplerState linearClamp : register(s1);
cbuffer Params : register(b0) { uint width,height; };

[numthreads(8,8,1)]
void main(uint2 p : SV_DispatchThreadID) {
    if (any(p>=uint2(width,height))) return;
    bool right=p.x>=width/2;
    uint start=right ? width/2 : 0, extent=right ? width-start : width/2;
    float x=(p.x-start+0.5)*width/extent-0.5;
    uint eyeX=clamp(round(x),0.0,float(width-1));
    uint2 tap=uint2(eyeX+(right ? width : 0),p.y);
    uint key=max(lowerTap[tap],upperTap[tap]);
    if (!key || sceneCut[0]!=0) { packedMotion[p]=0; return; }
    float2 source=float2(key&16383,p.y);
    float2 flow=monoMotion[uint2(source)];
    float2 prev=source+flow;
    if (!all(isfinite(flow))) { packedMotion[p]=0; return; }
    float delta=previousShift.SampleLevel(linearClamp,(prev+0.5)/float2(width,height),0)-currentShift[uint2(source)];
    float prevX=clamp(eyeX+flow.x+(right ? -delta : delta),0.0,float(width-1));
    packedMotion[p]=float2((prevX-eyeX)*extent/width,flow.y);
}
