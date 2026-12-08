Texture2D<float4> colorIn : register(t0);
Texture2D<float> depthIn : register(t1);
Texture2D<float2> motionIn : register(t2);
Texture2D<uint> flagsIn : register(t3);
Texture2D<float> previousDepth : register(t4);
Texture2D<uint> previousFlags : register(t5);
RWTexture2D<float4> colorOut : register(u0);
RWTexture2D<float> depthOut : register(u1);
RWTexture2D<float2> motionOut : register(u2);
RWTexture2D<uint> flagsOut : register(u3);
SamplerState linearClamp : register(s1);
cbuffer Args : register(b0) {
    float4x4 rawToReference, referenceToRaw, previousRawToReference;
    uint2 size; uint continuous, unused; float2 jitterDelta; float2 pad;
}
bool project(float4x4 transform,float2 uv,float depth,out float3 result){
    float4 p=mul(transform,float4(uv*float2(2,-2)+float2(-1,1),depth,1));
    result=float3(p.xy/max(p.w,1e-8)*float2(.5,-.5)+.5,p.z/max(p.w,1e-8));
    return p.w>0 && all(isfinite(result)) && all(result.xy>=0) && all(result.xy<1);
}
[numthreads(8,8,1)]
void main(uint2 pixel:SV_DispatchThreadID){
    if(any(pixel>=size))return;
    const float2 dest=(pixel+.5)/size;
    float3 raw,mapped;
    colorOut[pixel]=float4(0,0,0,1);depthOut[pixel]=0;motionOut[pixel]=0;flagsOut[pixel]=0;
    // Solve the inverse warp using source depth along the destination ray.
    // Never extend a foreground edge into a disocclusion by clamp sampling.
    if(!project(referenceToRaw,dest,0,raw))return;
    uint2 index=0;uint flags=0;float depth=0;bool matched=false;
    [loop]for(uint i=0;i<5;++i){
        index=min(uint2(raw.xy*size),size-1);flags=flagsIn[index];depth=depthIn[index];
        if((flags&7)==7)return; // Explicit HUD exclusion; depth zero alone means sky.
        if(!project(rawToReference,raw.xy,depth,mapped))return;
        if(all(abs(mapped.xy-dest)*size<.65)){matched=true;break;}
        if(!project(referenceToRaw,dest,mapped.z,raw))return;
    }
    if(!matched)return;
    colorOut[pixel]=colorIn.SampleLevel(linearClamp,raw.xy,0);
    if((flags&8)!=0)depthOut[pixel]=saturate(mapped.z);
    uint result=flags&~16u;
    if(continuous&&(flags&16)!=0){
        float2 prior=raw.xy+motionIn[index]-jitterDelta;
        if(all(prior>=0)&&all(prior<1)){
            uint2 old=min(uint2(prior*size),size-1);
            if((previousFlags[old]&(8|32))!=0&&project(previousRawToReference,prior,previousDepth[old],mapped)){
                motionOut[pixel]=mapped.xy-dest;result|=16;
            }
        }
    }
    flagsOut[pixel]=result;
}
