Texture2D<float4> Color:register(t0);Texture2D<float> Depth:register(t1);Texture2D<float2> Motion:register(t2);Texture2D<float4> Coverage:register(t3);Texture2D<uint2> Seeds:register(t4);
RWTexture2D<float4> FilledColor:register(u0);RWTexture2D<float> FilledDepth:register(u1);RWTexture2D<float2> FilledMotion:register(u2);RWTexture2D<float4> FilledCoverage:register(u3);cbuffer Args:register(b0){uint4 Info;}
bool valid(uint2 p){uint kind=uint(max(Coverage[p].w,0))>>2;return kind==1||kind==2||kind==4||kind==5||kind==6;}
[numthreads(8,8,1)]void main(uint2 p:SV_DispatchThreadID){
 if(any(p>=Info.xy))return;uint2 donor=p;
 if(!valid(p)){
  bool found=false,background=false;float z=2;
  [unroll]for(int y=-1;y<=1;y++)[unroll]for(int x=-1;x<=1;x++){
   int2 q=int2(p)+int2(x,y);if(any(q<0)||any(q>=int2(Info.xy))||!valid(q))continue;
   float d=Depth[q];bool bg=(uint(max(Coverage[q].w,0))&3)==2;
   if(!found||(bg&&!background)||(bg==background&&d<z)){donor=q;z=d;background=bg;found=true;}
  }
  if(!found){uint2 seed=Seeds[min(p/16,Info.zw-1)];if(any(seed))donor=seed-1;}
 }
 FilledColor[p]=Color[donor];FilledDepth[p]=Depth[donor];
 // The donor supplies local velocity. Its spatial distance is not temporal motion.
 FilledMotion[p]=Motion[donor];
 float4 aux=Coverage[donor];uint kind=uint(max(aux.w,0))>>2;
 if(any(donor!=p)&&(kind==1||kind==2||kind==6))aux.w=(uint(aux.w)&3)==2 ? 18 : 25;
 FilledCoverage[p]=aux;
}
