// Values are the transport checksum result for eight native scene pixels.
Buffer<float> maskBytes : register(t0);
RWTexture2D<float4> outputTexture : register(u0);
cbuffer Args : register(b0) { uint width,height,layoutMode,expectedCameraCrc; }

[numthreads(8,8,1)]
void main(uint2 p:SV_DispatchThreadID)
{
    if(any(p>=uint2(width,height))) return;
    float2 uv=(float2(p)+0.5)/float2(width,height);
    if(layoutMode==3)uv.y=frac(uv.y*2); // Over-under.
    else if(layoutMode!=0)uv.x=frac(uv.x*2); // SBS, Leia and Vision consume two equal views.
    uint2 native=min(uint2(uv*float2(1920,1080)),uint2(1919,1079));
    uint i=native.y*1920+native.x;
    const uint crcBase=1920u*1080u/8u;
    uint videoCrc=uint(maskBytes[crcBase])|(uint(maskBytes[crcBase+1])<<16);
    float packed=maskBytes[i>>3];
    uint ped=uint(packed);
    uint vehicle=uint(frac(packed)*512.0); // 0 legacy, 1..256 checked byte, 257 corrupt.
    uint bit=1u<<(i&7u);
    float3 color=0;
    if(videoCrc!=expectedCameraCrc || ped==0 || vehicle==257)
        color=(((native.x>>4)^(native.y>>4))&1u)?float3(1,0,1):float3(.18,0,.18);
    else if(((ped-1u)&bit)!=0)color=1;
    else if(vehicle!=0 && ((vehicle-1u)&bit)!=0)color=float3(0,1,1);
    outputTexture[p]=float4(color,1);
}
