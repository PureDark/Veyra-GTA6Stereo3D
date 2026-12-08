SamplerState linearClamp : register(s1);
Texture2D<float4> original : register(t0);
Texture2D<float4> reconstructed : register(t1);
Texture2D<float4> mask : register(t2);
Texture2D<float> depthTex : register(t3);
Texture2D<float2> motionTex : register(t4);
Texture2D<uint> coverage : register(t5);
Texture2D<float4> combined : register(t6);
Buffer<float> transportMask : register(t7);
Texture2D<float> nativeHistoryMask : register(t8);
RWTexture2D<float4> color : register(u0);
RWTexture2D<float> depth : register(u1);
RWTexture2D<float2> motion : register(u2);
RWTexture2D<uint> flags : register(u3);
cbuffer Args : register(b0){uint width,height,realEye,coverageKind,mode,interval,clear;uint adjacentInput;float2 gridDelta,nativeJitterPixels;uint hasTransportMask,cameraCrc,hasNativeEndpoints;float nativeFraction;float4x4 currentToNative,nativeToAdjacent;}
[numthreads(8,8,1)] void main(uint2 p:SV_DispatchThreadID){
    if(any(p>=uint2(width,height)))return;
    if(coverageKind==5){
        uint2 n=uint2(clamp((p+.5)*float2(1920,1080)/float2(width,height)+nativeJitterPixels,0,float2(1919,1079)));
        bool hud=mask[min(uint2((p+.5)*float2(1920,1080)/float2(width,height)),uint2(1919,1079))].a>.5;
        float2 packedUv=(p+.5)/float2(width,height);
        if(clear)packedUv.y=(packedUv.y+mode)*.5;else packedUv.x=(packedUv.x+mode)*.5;
        color[p]=original.SampleLevel(linearClamp,packedUv,0);
        float z=hasNativeEndpoints?depthTex[n]:-1;
        float2 mv=hasNativeEndpoints?motionTex[n]/float2(1920,1080):0;
        bool known=isfinite(z)&&z>0&&z<=1;
        bool valid=hasNativeEndpoints&&nativeHistoryMask[n]<.5;
        uint bits=(valid?1:3)|(known?8:0);
        if(interval&&valid&&all(isfinite(mv))&&all(abs(mv)<1))bits|=16;
        flags[p]=hud?7:bits;depth[p]=!hud&&known?z:0;motion[p]=!hud&&(bits&16)?mv:0;
        return;
    }
    bool sharedGuides=realEye&&(hasTransportMask&2)!=0;
    uint2 nativeAt=uint2(clamp((p+.5)*float2(1920,1080)/float2(width,height)+nativeJitterPixels,0,float2(1919,1079)));
    uint2 at=sharedGuides?nativeAt:p;
    if(coverageKind==4){
        bool hud=mask[at].a>.5;
        float z=depthTex[at];float2 v=motionTex[at]/float2(1920,1080);
        bool hasDepth=isfinite(z)&&z>=0&&z<=1;
        bool hasMotion=interval&&nativeHistoryMask[at]<.5&&all(isfinite(v))&&all(abs(v)<1);
        color[p]=original[p];
        depth[p]=!hud&&hasDepth?z:0;
        motion[p]=!hud&&hasMotion?v:0;
        flags[p]=hud?7:(6|(hasDepth?(z==0?32:8):0)|(hasMotion?16:0));
        return;
    }
    float4 m=mask[p];
    bool hud=m.a>.5;
    color[p]=realEye||hud?original[p]:reconstructed[p];
    float d=depthTex[at];float2 mv=0;
    uint source=6;
    if(!realEye){
        if(coverageKind==2)source=uint(combined[p].w)>>2;
        else if(coverageKind==3)source=coverage[p];
        else{
            uint count=coverage[p];
            source=count==0?(clear?0:3):(count&128)?4:mode==2?2:1;
        }
    }
    bool observed=realEye?m.r<.5:(source==1||source==2||source==5);
    bool known=observed&&isfinite(d)&&d>=0&&d<=1;
    // Unclassified zero in a repaired/generated eye can mean a missing source depth.
    bool sky=known&&d==0&&(realEye||source==5);
    uint bits=source;
    if(known&&d>0)bits|=8;
    if(sky)bits|=32;
    if(realEye && m.b>.25&&m.b<.75)bits|=64;
    if(realEye && (hasTransportMask&1)){
        const uint base=1920*1080,end=base+base/8;
        uint crc=uint(transportMask[end])|(uint(transportMask[end+1])<<16);
        uint2 at=uint2(clamp((p+.5)*float2(1920,1080)/float2(width,height)+nativeJitterPixels,0,float2(1919,1079)));
        uint i=at.y*1920+at.x;float code=transportMask[base+(i>>3)];
        uint vehicle=uint(round(frac(code)*512));
        if(crc==cameraCrc && vehicle>=1 && vehicle<=256 && (((vehicle-1)>>(i&7))&1))bits|=64|128;
    }
    // Current-eye splats can carry an object endpoint from N-2 even after its
    // camera is mapped into A. Previous-eye splats originate in A itself.
    bool compatible=source==2 || source==5 || (source==1 && adjacentInput);
    if(!realEye && interval && compatible && (bits&8)){
        float2 candidate=motionTex[p]+gridDelta;
        if(any(motionTex[p]!=0)&&all(isfinite(candidate))&&all(abs(candidate)<1)){mv=candidate;bits|=16;}
    }
    // Convert game B->C motion (C may be N-2 or the opposite eye) into spatial
    // endpoints in A's view. Apply the time ratio only to residual object motion.
    if(realEye && hasNativeEndpoints && !hud && (bits&8) && m.g<.5 && (!sharedGuides||nativeHistoryMask[at]<.5)){
        float2 size=float2(width,height),uv=(p+.5)/size;
        float2 pixels=motionTex[at]*(sharedGuides?size/float2(1920,1080):1);
        if((sharedGuides||any(pixels!=0))&&all(isfinite(pixels))&&all(abs(pixels)<size)){
            float4 atC=mul(currentToNative,float4(uv*float2(2,-2)+float2(-1,1),d,1));
            if(atC.w>1e-6){
                float4 movedC=atC;
                movedC.xy=((uv+pixels/size)*float2(2,-2)+float2(-1,1))*atC.w;
                float4 staticA=mul(nativeToAdjacent,atC),oldA=mul(nativeToAdjacent,movedC);
                if(min(staticA.w,oldA.w)>1e-6){
                    float2 atA=lerp(staticA.xy/staticA.w,oldA.xy/oldA.w,nativeFraction)*float2(.5,-.5)+.5;
                    float2 candidate=atA-uv+gridDelta;
                    if(all(isfinite(candidate))&&all(abs(candidate)<1)){mv=candidate;bits|=16;}
                }
            }
        }
    }
    flags[p]=hud?7:bits;depth[p]=!hud&&(bits&8)?d:0;motion[p]=hud?0:mv;
}
