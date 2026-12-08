Texture2D<float4> generated : register(t0);
Texture2D<float> currentDepth : register(t1);
Texture2D<float4> currentColor : register(t2);
Texture2D<uint> referenceFlags : register(t3);
RWTexture2D<float4> output : register(u0);
SamplerState linearClamp : register(s1);
cbuffer Args : register(b0) {
    float4x4 currentToReference;
    uint width,height,left,pad;
}
[numthreads(8,8,1)]
void main(uint2 pixel:SV_DispatchThreadID){
    if(pixel.x>=width||pixel.y>=height)return;
    const float2 uv=(pixel+.5)/float2(width,height);
    float4 result=float4(0,0,0,1);
    const float4 ref=mul(currentToReference,float4(uv*float2(2,-2)+float2(-1,1),0,1));
    if(ref.w>1e-8&&all(isfinite(ref))){
        const float2 source=ref.xy/ref.w*float2(.5,-.5)+.5;
        if(all(source>=0)&&all(source<1)){
            const uint2 at=min(uint2(source*float2(width,height)),uint2(width-1,height-1));
            // No generated geometry is available. Rotate rays only and leave
            // uncovered pixels black; never mislabel B depth as generated depth.
            if(referenceFlags[at]!=0&&(referenceFlags[at]&7)!=7)result=generated.SampleLevel(linearClamp,source,0);
        }
    }
    output[uint2(pixel.x+left,pixel.y)]=result;
}
