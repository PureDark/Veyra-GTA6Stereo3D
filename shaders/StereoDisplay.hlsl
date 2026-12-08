Texture2D<float4> pair : register(t0);
SamplerState linearClamp : register(s0);
struct Vertex { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
Vertex vsMain(uint id : SV_VertexID) {
    Vertex v;
    v.uv=float2((id<<1)&2,id&2);
    v.pos=float4(v.uv*float2(2,-2)+float2(-1,1),0,1);
    return v;
}
float4 psMain(Vertex v) : SV_Target {
    uint pairWidth,height; pair.GetDimensions(pairWidth,height);
    uint width=pairWidth/2, boundary=width/2;
    bool right=v.pos.x>=boundary;
    float u=(v.pos.x-(right ? boundary : 0))/max(1u,right ? width-boundary : boundary);
    return pair.SampleLevel(linearClamp,float2((float(right)+u)*0.5,v.uv.y),0);
}
