Texture2D<float4> original : register(t0);
RWTexture2D<float4> pair : register(u0);
cbuffer Params : register(b0) { uint width, height, packed; };

SamplerState linearClamp : register(s1);

[numthreads(8,8,1)]
void main(uint2 pixel : SV_DispatchThreadID) {
    if (any(pixel >= uint2(width,height))) return;
    if (packed) {
        float2 uv=(float2(pixel)+0.5)/float2(width,height);
        float boundary=(width/2)/float(width);
        float halfTexel=0.5/width;
        float left=clamp(uv.x*boundary,halfTexel,boundary-halfTexel);
        float right=clamp(boundary+uv.x*(1-boundary),boundary+halfTexel,1-halfTexel);
        pair[pixel]=original.SampleLevel(linearClamp,float2(left,uv.y),0);
        pair[pixel+uint2(width,0)]=original.SampleLevel(linearClamp,float2(right,uv.y),0);
        return;
    }
    float4 color=original[pixel];
    pair[pixel]=color;
    pair[pixel+uint2(width,0)]=color;
}
