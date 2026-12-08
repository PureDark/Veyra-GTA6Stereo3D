Buffer<float> depth : register(t0);
Buffer<float> motion : register(t1);
Buffer<float> ui : register(t2);
Texture2D<float4> colorTex : register(t3);
RWTexture2D<float> outDepth : register(u0);
RWTexture2D<float2> outMotion : register(u1);
RWTexture2D<float4> outUi : register(u2);
cbuffer Args : register(b0) { uint width,height,motionConvention,reconstructed;float2 jitter;uint hasUi,edgeSnap;float2 lensMotion;uint hasPedStorage,expectedCameraCrc; }

bool validDepth(float d){return isfinite(d)&&d>=0&&d<=1;}

uint2 snapNative(uint2 p,uint2 native,float dCenter){
    float dMin=1.0f,dMax=0.0f;
    [unroll] for(int dy=-1;dy<=1;++dy){
        [unroll] for(int dx=-1;dx<=1;++dx){
            int2 cand=clamp(int2(native)+int2(dx,dy),int2(0,0),int2(1919,1079));
            float d=dx==0&&dy==0?dCenter:depth[cand.y*1920+cand.x];
            if(validDepth(d)){dMin=min(dMin,d);dMax=max(dMax,d);}
        }
    }
    if(!(dMax>dMin+max(dMax*0.12f,0.001f)))return native;

    float3 cSelf=colorTex[p].rgb;
    float bestScore=asfloat(0x7f800000u);
    uint2 bestNative=native;
    [unroll] for(int dy=-1;dy<=1;++dy){
        [unroll] for(int dx=-1;dx<=1;++dx){
            int2 cand=clamp(int2(native)+int2(dx,dy),int2(0,0),int2(1919,1079));
            float d=dx==0&&dy==0?dCenter:depth[cand.y*1920+cand.x];
            if(!validDepth(d))continue;
            float2 candAt=(float2(cand)+0.5f-(reconstructed?jitter:0.0f))*float2(width,height)/float2(1920,1080);
            uint2 candP=uint2(clamp(candAt,0.0f,float2(width-1,height-1)));
            float3 diff=abs(cSelf-colorTex[candP].rgb);
            float score=dot(diff,float3(0.299f,0.587f,0.114f))+length(diff)*0.5f+0.015f*float(dx*dx+dy*dy);
            if(score<bestScore){bestScore=score;bestNative=uint2(cand);}
        }
    }
    return bestNative;
}
// Native codes are 0 unknown, 1 clear, 2 PED. B on the prepared eye is
// 1 known background, 0.5 PED, 0 unknown. Alpha remains the original HUD.
uint pedClassAt(uint2 pos){
    uint i=pos.y*1920+pos.x;
    float packed=ui[1920*1080+(i>>3)];uint code=uint(packed);
#ifdef VEYRA_CAPTURE_HQ
    uint vehicle=uint(round(frac(packed)*512));
    bool clearVehicle=vehicle>=1&&vehicle<=256&&(((vehicle-1)>>(i&7))&1u)==0;
    if(code>=1&&code<=256&&(((code-1)>>(i&7))&1u)==0&&clearVehicle)return 3;
#endif
    if(code==0)return 0;
    return (((code-1)>>(i&7))&1u)!=0?2u:1u;
}
float pedAdmission(float2 nativeAt,uint2 chosen,float depthSample,float2 velocity){
    if(!hasPedStorage || !validDepth(depthSample) || !all(isfinite(velocity)))return 0;
    uint crcBase=1920*1080+(1920*1080)/8;
    uint videoCrc=uint(ui[crcBase])|(uint(ui[crcBase+1])<<16);
    if(videoCrc!=expectedCameraCrc)return 0;
    // Include every texel with nonzero bilinear weight in the native scene
    // footprint, as well as a potentially different edge-snap depth donor.
    float2 center=nativeAt-.5f;
    int2 lo=clamp(int2(floor(center)),int2(0,0),int2(1919,1079));
    int2 hi=clamp(int2(ceil(center)),int2(0,0),int2(1919,1079));
    uint classes=(1u<<pedClassAt(chosen)) | (1u<<pedClassAt(uint2(lo)));
    if(hi.x!=lo.x)classes|=1u<<pedClassAt(uint2(hi.x,lo.y));
    if(hi.y!=lo.y)classes|=1u<<pedClassAt(uint2(lo.x,hi.y));
    if(all(hi!=lo))classes|=1u<<pedClassAt(uint2(hi));
    // Codes 248 and 255 both retain the existing person-clear contract (> .75).
    // Only 248 certifies vehicle-clear over the entire aligned footprint too.
    if(classes==8u)return 248./255.;
    return (classes&4u)?0.5f:((classes&~10u)==0?1.0f:0.0f);
}
#ifdef VEYRA_CAPTURE_HQ
// The target is a reconstructed, unjittered colour image. Choose a surface on
// its grid, then interpolate depth and velocity only across that surface.
void sampleReconstructedGuides(uint2 p,float2 at,inout uint selected,inout float z,inout float2 mv){
    float2 center=at-.5f;
    int2 base=int2(floor(center));
    float2 fraction=frac(center);
    uint indices[4];
    float zs[4],weights[4];
    float low=1,high=0;
    [unroll] for(uint k=0;k<4;k++){
        int2 off=int2(k&1,k>>1);
        int2 q=clamp(base+off,0,int2(1919,1079));
        indices[k]=q.y*1920+q.x;
        zs[k]=depth[indices[k]];
        float2 w=lerp(1-fraction,fraction,float2(off));
        weights[k]=w.x*w.y;
        if(weights[k]>0 && validDepth(zs[k])){low=min(low,zs[k]);high=max(high,zs[k]);}
    }
    // Preserve the explicitly selected edge-snap surface, when enabled.
    if(!edgeSnap && high-low>max(.02f*high,1e-6f)){
        float3 rgb=colorTex[p].rgb;
        float best=1e20f;
        [unroll] for(uint k=0;k<4;k++){
            if(weights[k]<=0 || !validDepth(zs[k]) || !all(isfinite(float2(motion[indices[k]*2],motion[indices[k]*2+1]))))continue;
            uint2 q=uint2(indices[k]%1920,indices[k]/1920);
            float2 outAt=(float2(q)+.5f-jitter)*float2(width,height)/float2(1920,1080);
            uint2 outP=uint2(clamp(outAt,0,float2(width-1,height-1)));
            float score=dot(abs(colorTex[outP].rgb-rgb),float3(.299,.587,.114))+.012f*(1-weights[k]);
            if(score<best){best=score;selected=indices[k];z=zs[k];}
        }
        mv=float2(motion[selected*2],motion[selected*2+1]);
    }
    float zSum=0,zWeight=0,vWeight=0;
    float2 vSum=0;
    [unroll] for(uint k=0;k<4;k++){
        float w=weights[k],d=zs[k];
        if(w<=0 || !validDepth(d) || (d==0)!=(z==0) || abs(d-z)>max(.02f*z,1e-6f))continue;
        zSum+=w*d;zWeight+=w;
        float2 v=float2(motion[indices[k]*2],motion[indices[k]*2+1]);
        float2 delta=(v-mv)*(motionConvention==2?float2(1920,1080):float2(1,1));
        if(all(isfinite(v)) && all(abs(delta)<=1.f)){vSum+=w*v;vWeight+=w;}
    }
    if(zWeight>0)z=zSum/zWeight;
    if(vWeight>0)mv=vSum/vWeight;
}
#endif
[numthreads(8,8,1)]
void main(uint2 p:SV_DispatchThreadID){
    if(any(p>=uint2(width,height)))return;
    float2 at=(float2(p)+.5)*float2(1920,1080)/float2(width,height)+(reconstructed?jitter:0);
    uint2 native=uint2(clamp(at,0,float2(1919,1079)));
    uint i=native.y*1920+native.x;
    float d=depth[i];
    bool originalDepthValid=validDepth(d);
#ifdef VEYRA_CAPTURE_HQ
    bool nativeDepthMeasured=originalDepthValid;
#endif
    [branch] if(edgeSnap!=0){
        uint2 bestNative=snapNative(p,native,d);
        uint bestIdx=bestNative.y*1920+bestNative.x;
        if(bestIdx!=i){i=bestIdx;d=depth[i];}
    }
    float2 mv=float2(motion[i*2],motion[i*2+1]);
#ifdef VEYRA_CAPTURE_HQ
    if(reconstructed && originalDepthValid && validDepth(d) && all(isfinite(mv)))
        sampleReconstructedGuides(p,at,i,d,mv);
#endif
    float admission=originalDepthValid?pedAdmission(at,uint2(i%1920,i/1920),d,mv):0;
#ifdef VEYRA_CAPTURE_HQ
    bool depthMeasured=validDepth(d), motionMeasured=all(isfinite(mv));
    // Only missing depths pay for the 3x3 search. Require coherent geometry
    // and a matching output colour before borrowing a native depth sample.
    if(!depthMeasured){
        float low=1,high=0,chosen=0,best=1e20;uint support=0;
        float3 centerColor=colorTex[p].rgb;
        for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
            int2 q=int2(native)+int2(x,y);
            if(any(q<0)||any(q>=int2(1920,1080))||(x==0&&y==0))continue;
            float nz=depth[q.y*1920+q.x];if(!validDepth(nz))continue;
            low=min(low,nz);high=max(high,nz);
            float2 at=(float2(q)+.5-(reconstructed?jitter:0))*float2(width,height)/float2(1920,1080);
            float3 color=colorTex[uint2(clamp(at,0,float2(width-1,height-1)))].rgb;
            float difference=max(abs(centerColor.r-color.r),max(abs(centerColor.g-color.g),abs(centerColor.b-color.b)));
            if(difference>0.08)continue;
            support++;
            float score=difference+.001*(x*x+y*y);
            if(score<best){best=score;chosen=nz;}
        }
        d=support>=3 && high-low<=max(.01*high,1e-6)?chosen:0;
    }
    outDepth[p]=d;
    float2 pixels=motionConvention==2?mv*float2(1920,1080):mv;
    outMotion[p]=motionMeasured && (motionConvention==1||motionConvention==2)?(pixels+lensMotion)*float2(width,height)/float2(1920,1080):0;
    uint2 uiAt=min(uint2((float2(p)+.5)*float2(1920,1080)/float2(width,height)),uint2(1919,1079));
    outUi[p]=float4(!nativeDepthMeasured || !depthMeasured,!motionMeasured,admission,hasUi&&ui[uiAt.y*1920+uiAt.x]>.5?1:0);

#else
    bool valid=isfinite(d)&&d>=0&&d<=1&&all(isfinite(mv));
    outDepth[p]=valid?d:0;
    // Explicit protocol semantics; unknown vectors never enter AFW.
    // AFW consumes output-resolution pixels and normalizes internally.
    float2 pixels=motionConvention==2?mv*float2(1920,1080):mv;
    outMotion[p]=valid&&(motionConvention==1||motionConvention==2)?(pixels+lensMotion)*float2(width,height)/float2(1920,1080):0;
    // HUD was composited after scene jitter. Its screen coordinates stay fixed.
    uint2 uiAt=min(uint2((float2(p)+.5)*float2(1920,1080)/float2(width,height)),uint2(1919,1079));
    outUi[p]=float4(!valid||!originalDepthValid,!all(isfinite(mv)),admission,hasUi&&ui[uiAt.y*1920+uiAt.x]>.5?1:0);
#endif
}
