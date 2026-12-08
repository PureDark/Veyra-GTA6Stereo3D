Texture2D<float4> reconstructed : register(t0);
Texture2D<float4> original : register(t1);
Texture2D<uint2> state : register(t2);
RWTexture2D<float4> output : register(u0);
cbuffer Args : register(b0) { uint4 unused; }
[numthreads(8,8,1)]
void main(uint3 p:SV_DispatchThreadID){output[p.xy]=state.Load(int3(0,0,0)).x?original.Load(int3(p.xy,0)):reconstructed.Load(int3(p.xy,0));}
