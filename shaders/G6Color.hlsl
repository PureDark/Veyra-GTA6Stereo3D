Texture2D<float4> color : register(t0);
Buffer<float> table : register(t1);
RWTexture2D<float4> cropped : register(u0);
SamplerState linearClamp : register(s1);
[numthreads(8,8,1)]
void main(uint2 p : SV_DispatchThreadID) {
    uint w,h; cropped.GetDimensions(w,h);
    if(any(p>=uint2(w,h)))return;
    float2 uv=(float2(p)+0.5)/float2(w,h);
    // v6 keeps the complete 1080p color image in the upper-left quarter.
    cropped[p]=color.SampleLevel(linearClamp,table[512]!=0?uv*0.5:uv,0);
}
