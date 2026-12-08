Buffer<float> image : register(t0);
Buffer<float> depth : register(t1);
Buffer<float> bounds : register(t2);
Buffer<float> sceneCut : register(t3);
Texture2D<float4> history : register(t4);
RWTexture2D<float4> guide : register(u0);
cbuffer Params : register(b0) { uint width,height,temporalModel,resetHistory; float convergence; uint mode; };

bool geometryValid(uint k) {
    float z=depth[k+2]+bounds[0];
    return depth[k+6]>0.5 && isfinite(z) && z>0;
}
float3 surfaceNormal(uint k) {
    return float3(depth[k+3],depth[k+4],depth[k+5]);
}
bool readGuide(uint i, uint k, out float q) {
    if(mode==2) {
        bool ok=geometryValid(k);
        q=ok ? saturate(0.5/(depth[k+2]+bounds[0])) : 0;
        return ok;
    }
    float raw=depth[i];
    if(mode==1) {
        bool ok=isfinite(raw) && raw>0;
        q=ok ? saturate(0.5/raw) : convergence;
        return ok;
    }
    if((mode&255)==3) {
        bool reversed=bounds[2]>0?bounds[5]>0:(mode&256)==0;
        float plane=bounds[2]>0?bounds[3]:convergence;
        q=isfinite(raw)?(reversed?raw:1-raw):plane;
        return isfinite(raw)&&raw>=0&&raw<=1;
    }
    float span=bounds[1]-bounds[0];
    bool ok=span>(mode==3 ? 1e-12 : 1e-6) && isfinite(raw);
    q=ok ? saturate((raw-bounds[0])/span) : convergence;
    return ok;
}

[numthreads(8,8,1)]
void main(uint2 p : SV_DispatchThreadID) {
    if (any(p>=uint2(width,height))) return;
    uint plane=width*height, i=p.y*width+p.x;
    uint rgbIndex=i+(temporalModel ? 3*plane : 0);
    float3 rgb=float3(image[rgbIndex],image[rgbIndex+plane],image[rgbIndex+2*plane]);
    uint center=7*i;
    float q;
    bool valid=readGuide(i,center,q);
    // Pool depth estimates from the same colored surface past the model's soft edge.
    // Work at inference resolution so the support stays consistent at 1080p and 4K.
    if (valid && (mode&255)!=3) {
        float sum=0, weights=0;
        [unroll] for (int dy=-2;dy<=2;++dy) {
            [unroll] for (int dx=-2;dx<=2;++dx) {
                int2 tap=clamp(int2(p)+2*int2(dx,dy),int2(0,0),int2(width,height)-1);
                uint j=tap.y*width+tap.x;
                uint ref=7*j;
                uint k=j+(temporalModel ? 3*plane : 0);
                float3 delta=rgb-float3(image[k],image[k+plane],image[k+2*plane]);
                float weight=exp2(-36*dot(delta,delta)-0.22*(dx*dx+dy*dy));
                if (mode==2) {
                    bool a=geometryValid(center), b=geometryValid(ref);
                    if (a!=b) weight=0;
                    else if (a) {
                        float cosine=saturate(dot(surfaceNormal(center),surfaceNormal(ref)));
                        weight*=cosine*cosine*cosine*cosine;
                    }
                }
                float sampleDepth;
                if (readGuide(j,ref,sampleDepth)) {
                    sum+=weight*sampleDepth;
                    weights+=weight;
                }
            }
        }
        if(weights>1e-6) q=sum/weights;
    }
    if (valid && (mode&255)!=3 && !resetHistory && sceneCut[0]==0) {
        // Reuse nearby depth only when its original RGB still matches this sample.
        // A one-cell search follows small translations without tracking eye images.
        float weightedDepth=0, weightSum=0, bestMatch=0;
        [unroll] for (int y=-1;y<=1;++y) {
            [unroll] for (int x=-1;x<=1;++x) {
                float4 prev=history[clamp(int2(p)+int2(x,y),int2(0,0),int2(width,height)-1)];
                float3 delta=rgb-prev.rgb;
                float match=exp2(-160*dot(delta,delta));
                float w=match*match/(1+4*(x*x+y*y));
                weightedDepth+=prev.a*w;
                weightSum+=w;
                bestMatch=max(bestMatch,match);
            }
        }
        float prior=weightedDepth/max(weightSum,1e-7);
        float agree=1-smoothstep(0.16,0.42,abs(q-prior));
        q=lerp(q,prior,0.88*bestMatch*agree);
    }
    guide[p]=float4(rgb,q);
}
