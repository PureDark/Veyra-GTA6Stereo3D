Buffer<float> depth : register(t0);
Buffer<float> sceneCut : register(t1);
RWBuffer<float> bounds : register(u0);
cbuffer Params : register(b0) { uint count, resetHistory; };
groupshared float lo[256], hi[256];
[numthreads(256,1,1)]
void main(uint i : SV_GroupIndex) {
    float a=1e30, b=-1e30;
    for (uint j=i; j<4096; j+=256) {
        float d=depth[(uint)((j+0.5)*(count/4096.0))];
        if (isfinite(d)) { a=min(a,d); b=max(b,d); }
    }
    lo[i]=a; hi[i]=b;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride=128; stride; stride>>=1) {
        if (i<stride) { lo[i]=min(lo[i],lo[i+stride]); hi[i]=max(hi[i],hi[i+stride]); }
        GroupMemoryBarrierWithGroupSync();
    }
    if (i==0) {
        float2 next = lo[0]<=hi[0] ? float2(lo[0],hi[0]) : float2(0,0);
        if (!resetHistory && sceneCut[0]==0) {
            float2 prev=float2(bounds[0],bounds[1]);
            if (max(abs(prev.x-next.x),abs(prev.y-next.y)) < max(prev.y-prev.x,1e-6)*0.35)
                next=lerp(prev,next,0.2);
        }
        bounds[0]=next.x; bounds[1]=next.y;
    }
}
