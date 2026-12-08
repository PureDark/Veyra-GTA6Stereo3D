// Native camera remains on the GPU, including the Keep FOV calibration.
Buffer<float> transport : register(t0);
RWBuffer<float> result : register(u0);
cbuffer Params : register(b0) {
    float baseline,convergence,screenWidth,viewDistance,physicalIpd,referenceDepth,localScale;
    uint flags;
};
[numthreads(1,1,1)]
void main() {
    result[2]=0;result[3]=0;result[4]=0;result[5]=0;
    if((flags&1024)==0||transport[523]==0)return;
    float focal=transport[48];
    // Row-vector RH perspective: depth = -P22 + P32 / positiveViewDistance.
    float a=-transport[58],b=transport[62];
    if(!isfinite(a)||!isfinite(b)||b<=0||!isfinite(focal)||focal<=0)return;
    float eye=baseline,plane=convergence;
    if((flags&255)==5){
        float f=screenWidth*focal*.5;
        float perceived=(flags&256)?viewDistance*localScale*referenceDepth/f:viewDistance;
        float denominator=f+perceived-viewDistance;
        if(!isfinite(perceived)||screenWidth<=0||f<=0||perceived<=0||denominator<=1e-8)return;
        eye=physicalIpd*referenceDepth/perceived;plane=f*referenceDepth/denominator;
        if(f*eye/plane>physicalIpd*(1+1e-5))plane=f*eye/(physicalIpd*.98);
        if(eye<0||plane<.1||plane>100)return;
    }
    float scale=eye*focal/(2*b),center=a+b/plane;
    if(!isfinite(scale)||!isfinite(center))return;
    result[2]=1;result[3]=center;result[4]=(flags&512)?-scale:scale;result[5]=1;
}
