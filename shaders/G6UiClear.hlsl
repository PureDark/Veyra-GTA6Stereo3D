Texture2D<float4> ui : register(t0);
RWTexture2D<float4> scene : register(u0);
cbuffer Args : register(b0){uint width,height,pad0,pad1;}
[numthreads(8,8,1)]
void main(uint2 p:SV_DispatchThreadID){
    if(any(p>=uint2(width,height)))return;
    uint w,h;ui.GetDimensions(w,h);
    uint2 at=min(uint2((p+.5)*float2(w,h)/float2(width,height)),uint2(w-1,h-1));
    if(ui[at].a>.5)scene[p]=float4(0,0,0,1);
}
