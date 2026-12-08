Texture2D<float4> color : register(t0);
Buffer<float> depth : register(t1);
Buffer<float> motion : register(t2);
Buffer<float> table : register(t3);
Texture2D<float2> previousMotion : register(t4);
Buffer<float> uiMask : register(t5);
Texture2D<float> previousDepth : register(t6);
SamplerState linearClamp : register(s1);
RWTexture2D<float4> nativeColor : register(u0);
RWTexture2D<float> nativeDepth : register(u1);
RWTexture2D<float2> nativeMotion : register(u2);
RWTexture2D<uint> badBlocks : register(u3);
RWTexture2D<float2> rawMotion : register(u4);
RWTexture2D<float> historyMask : register(u5);
RWTexture2D<float4> uiColor : register(u6);
cbuffer Args : register(b0) {
    uint reset,paired,pairId,cameraCrc;uint convention,stereo,flowContinuous,geometryValid;
    row_major float4x4 toPrevious,toSameEye;
    float2 previousSameJitter;uint motionHistory,rasterMotion;
    uint separateUi;uint3 pad;
}
groupshared uint invalid;
bool sampleValid(int2 p,out float d,out float2 mv) {
    d=0;mv=0;
    if(any(p<0)||any(p>=int2(1920,1080)))return false;
    uint i=p.y*1920+p.x;d=depth[i];mv=float2(motion[i*2],motion[i*2+1]);
    return isfinite(d)&&d>=0&&d<=1&&all(isfinite(mv));
}
[numthreads(8,8,1)]
void main(uint3 p:SV_DispatchThreadID,uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
    if(lane==0)invalid=0;
    GroupMemoryBarrierWithGroupSync();
    float d;float2 mv;
    bool globalValid=paired && table[512]!=0 && table[522]!=0 && table[523]!=0 &&
        asuint(table[513])==pairId && (!cameraCrc || asuint(table[271])==cameraCrc) && (asuint(table[18])&37)==37;
    bool valid=sampleValid(int2(p.xy),d,mv)&&globalValid;
    bool usable=valid;
    if(globalValid&&!valid){
        // A 256-record transport block covers at most two native rows.
        // Prefer adjacent rows; keep corrupt samples out of temporal history.
        const int2 offsets[8]={int2(0,-1),int2(0,1),int2(0,-2),int2(0,2),
                              int2(-1,0),int2(1,0),int2(-2,0),int2(2,0)};
        [unroll]for(uint k=0;k<8;++k){
            float nd;float2 nm;
            if(!usable&&sampleValid(int2(p.xy)+offsets[k],nd,nm)){d=nd;mv=nm;usable=true;}
        }
    }
    if(!usable){d=0;mv=0;}
    float2 raw=convention==2?mv*float2(1920,1080):mv;
    if(stereo&&motionHistory==0&&(asuint(table[18])&2)!=0){
        // The game velocity pass excludes the off-axis lens centre. Restore
        // that displacement BEFORE sampling/composing the other-eye flow.
        float2 currentLens=float2(table[56],table[57])-float2(table[128],table[129]);
        float2 previousLens=float2(table[104],table[105])-float2(table[130],table[131]);
        if(rasterMotion){
            // Cache both legs in unjittered pixel units; raster flow already contains lens displacement.
            raw+=(float2(table[128],table[129])-float2(table[130],table[131]))*float2(-960,540);
        }else raw+=(currentLens-previousLens)*float2(960,-540);
    }
    rawMotion[p.xy]=valid?raw:asfloat(uint2(0x7fc00000,0x7fc00000));
    bool historyValid=!reset;
    if(stereo&&motionHistory==0){
        // Compose N -> N-1 with N-1 -> N-2 at the reprojected coordinate.
        // Scaling one vector by two is incorrect at motion boundaries.
        float2 currentJitter=asfloat(uint2(asuint(table[128]),asuint(table[129])))*float2(-960,540);
        float2 previousJitter=asfloat(uint2(asuint(table[130]),asuint(table[131])))*float2(-960,540);
        float2 at=float2(p.xy)+.5+raw+previousJitter-currentJitter;
        bool inside=all(at>=.5)&&all(at<=float2(1919.5,1079.5));
        float2 older=0,cameraFallback=0;
        bool correspondence=flowContinuous&&inside;
        if(geometryValid){
            float2 uv=(float2(p.xy)+.5)/float2(1920,1080);
            float4 clip=float4(uv*float2(2,-2)+float2(-1,1),d,1);
            float4 previousClip=mul(clip,toPrevious),sameClip=mul(clip,toSameEye);
            bool geometry=previousClip.w>1e-6&&all(isfinite(previousClip));
            if(sameClip.w>1e-6&&all(isfinite(sameClip)))
                cameraFallback=(sameClip.xy/sameClip.w*float2(.5,-.5)+.5-uv)*float2(1920,1080)+currentJitter-previousSameJitter;
            float expected=geometry?previousClip.z/previousClip.w:0;
            float weight=0;
            if(correspondence&&geometry){
                // Bilinear interpolation may straddle a silhouette. Only blend
                // samples of the same surface; the other eye may not see it.
                int2 base=int2(floor(at-.5));float2 f=frac(at-.5);
                [unroll]for(uint k=0;k<4;++k){
                    int2 offset=int2(k&1,k>>1),q=base+offset;
                    if(any(q<0)||any(q>=int2(1920,1080)))continue;
                    float z=previousDepth.Load(int3(q,0));float2 v=previousMotion.Load(int3(q,0));
                    float2 w=lerp(1-f,f,float2(offset));float amount=w.x*w.y;
                    if(isfinite(z)&&all(isfinite(v))&&abs(z-expected)<=max(abs(expected)*.02,1e-5)){
                        older+=v*amount;weight+=amount;
                    }
                }
            }
            correspondence=correspondence&&weight>.01;
            if(correspondence)older/=weight;
        }else correspondence=false;
        historyValid=historyValid&&correspondence&&all(isfinite(older));
        // No matching surface means no reliable two-step object flow. Use the
        // same-eye camera mapping only as a finite guide and reject its history.
        mv=historyValid?raw+older:cameraFallback;
    }else mv=raw;
    // Reprojection outside the source is a local disocclusion, not a corrupt
    // transport frame. Reject only that pixel history, keeping valid neighbors.
    historyMask[p.xy]=valid&&historyValid?0:1;
    if(!valid)InterlockedAdd(invalid,1);
    // Ingress expanded the TL carrier image by integer replication. This load
    // recovers its exact native pixel, with no second filtering or resampling.
    float4 original=color.Load(int3(p.xy*2,0));
    bool ui=globalValid&&table[524]==1&&uiMask[p.y*1920+p.x]!=0;
    uiColor[p.xy]=ui?float4(original.rgb,1):0;
    nativeColor[p.xy]=separateUi&&ui?float4(0,0,0,1):original;
    nativeDepth[p.xy]=separateUi&&ui?0:d;
    nativeMotion[p.xy]=separateUi&&ui?0:(usable?mv:0);
    if(separateUi&&ui)historyMask[p.xy]=1;
    GroupMemoryBarrierWithGroupSync();
    if(lane==0)badBlocks[group.xy]=invalid|(globalValid?0:0x80000000u);
}
