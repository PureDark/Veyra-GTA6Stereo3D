Texture2D<float4> ui : register(t0);
RWTexture2D<float4> panel : register(u0);
cbuffer Args : register(b0){uint width,height,sdr,pad;}
[numthreads(8,8,1)]
void main(uint2 p:SV_DispatchThreadID){
    if(any(p>=uint2(width,height)))return;
    float4 c=ui[p];
    if(sdr)c.rgb=lerp(1.055*pow(max(c.rgb,0),1.0/2.4)-0.055,c.rgb*12.92,step(c.rgb,0.0031308));
    panel[p]=c.a>.5?float4(c.rgb,1):0;
}
