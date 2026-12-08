Texture2D<float4> guide : register(t0);
RWTexture2D<float> envelope : register(u0);
cbuffer Params : register(b0) { uint width,height,metric; };

[numthreads(8,8,1)]
void main(uint2 p : SV_DispatchThreadID) {
    if (any(p>=uint2(width,height))) return;
    // Larger normalized inverse depth denotes the nearer surface in Veyra.
    // The larger metric baseline needs an additional model texel of support
    // at moving silhouettes before the full-resolution subpixel splat.
    float front=guide[p].a;
    if(metric==2){envelope[p]=front;return;} // Native depth has no AI silhouette dilation.
    [unroll] for (int y=-2;y<=2;++y) {
        [unroll] for (int x=-2;x<=2;++x) {
            if (!metric && (abs(x)>1 || abs(y)>1)) continue;
            int2 tap=clamp(int2(p)+int2(x,y),int2(0,0),int2(width,height)-1);
            front=max(front,guide[tap].a);
        }
    }
    envelope[p]=front;
}
