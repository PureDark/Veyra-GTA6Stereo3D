Texture2D<float> Depth:register(t0);Texture2D<float4> Coverage:register(t1);RWTexture2D<uint2> Seeds:register(u0);
cbuffer Args:register(b0){uint4 Info;}
[numthreads(8,8,1)]void main(uint2 tile:SV_DispatchThreadID){
 if(any(tile>=Info.zw))return;uint2 best=0;float bestDepth=2;bool bestStatic=false;
 [loop]for(uint y=0;y<16;y++)[loop]for(uint x=0;x<16;x++){
  uint2 p=tile*16+uint2(x,y);if(any(p>=Info.xy))continue;
  uint tag=uint(max(Coverage[p].w,0)),kind=tag>>2;float z=Depth[p];
  if(!(kind==1||kind==2||kind==4||kind==5||kind==6)||!isfinite(z)||z<0||z>1)continue;
  bool background=(tag&3)==2;
  if(!any(best)||(background&&!bestStatic)||(background==bestStatic&&z<bestDepth)){best=p+1;bestDepth=z;bestStatic=background;}
 }
 Seeds[tile]=best;
}
