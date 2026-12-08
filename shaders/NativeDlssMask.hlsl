Texture2D<uint2> state : register(t0);
RWTexture2D<float> biasCurrent : register(u0);
cbuffer Args : register(b0) { uint4 unused; }
[numthreads(8,8,1)]
void main(uint3 p:SV_DispatchThreadID){if(any(state.Load(int3(0,0,0))))biasCurrent[p.xy]=1;}
