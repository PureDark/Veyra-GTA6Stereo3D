Texture2D<uint2> Source:register(t0);RWTexture2D<uint2> Dest:register(u0);cbuffer Args:register(b0){uint4 Info;}
[numthreads(8,8,1)]void main(uint2 p:SV_DispatchThreadID){
 if(any(p>=Info.xy))return;uint2 best=0;float distance=1e30;float2 center=(p+.5)*16;
 [unroll]for(int y=-1;y<=1;y++)[unroll]for(int x=-1;x<=1;x++){
  int2 q=int2(p)+int2(x,y)*int(Info.z);if(any(q<0)||any(q>=int2(Info.xy)))continue;
  uint2 candidate=Source[q];if(!any(candidate))continue;float2 d=float2(candidate)-.5-center;float score=dot(d,d);
  if(score<distance){distance=score;best=candidate;}
 }
 Dest[p]=best;
}
