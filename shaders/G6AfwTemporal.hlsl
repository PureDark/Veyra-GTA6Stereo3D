// Native AFW outputs and DLSS history use different eye/time conventions.
Texture2D<float> Depth:register(t0);
Texture2D<float2> Motion:register(t1);
Texture2D<float> PreviousRealDepth:register(t2);
Texture2D<float4> Coverage:register(t3);
RWTexture2D<float2> OutputMotion:register(u0);
RWTexture2D<float> RejectHistory:register(u1);
cbuffer Args:register(b0){
 float4x4 CurrentToPreviousOutput;
 float4x4 PreviousRealToPreviousOutput;
 float4 Jitter; // current and previous real-frame offsets in native pixels
 uint4 Info; // width, height, real eye, history mode: 0 invalid, 1 adjacent, 2 same-eye
 float4 CurrentWorldW,PreviousWorldW,Blend,OldZ,OldW;
}
float2 uvOf(float4 q){return q.xy/q.w*float2(.5,-.5)+.5;}
float4 clipOf(float2 uv,float z){return float4(uv*float2(2,-2)+float2(-1,1),z,1);}
// An endpoint can be on screen but hidden behind the player in the old eye.
bool matchingDepth(float2 at,float4 current,out float depth){
 depth=0;
 if(!all(isfinite(at))||any(at<0)||any(at>=1))return false;
 float w=dot(OldW,current);if(w<=1e-8)return false;
 float expected=dot(OldZ,current)/w;
 float2 pixel=at*Info.xy-.5,fracPart=frac(pixel);int2 base=int2(floor(pixel));
 float sum=0;
 [unroll]for(uint k=0;k<4;k++){
  int2 offset=int2(k&1,k>>1),q=base+offset;
  if(any(q<0)||any(q>=int2(Info.xy)))continue;
  float z=PreviousRealDepth[q];float2 weights=lerp(1-fracPart,fracPart,float2(offset));
  float weight=weights.x*weights.y;
  if(isfinite(z)&&z>=0&&z<=1&&(z==0)==(current.z==0)&&abs(z-expected)<=max(abs(expected)*.05,1e-5)){
   depth+=weight*z;sum+=weight;
  }
 }
 if(sum<=.01)return false;depth/=sum;return true;
}
[numthreads(8,8,1)]void main(uint2 p:SV_DispatchThreadID){
 if(any(p>=Info.xy))return;
 float2 uv=(p+.5)/Info.xy,mv=0;float reject=Info.w?0:1;
 float z=Depth[p];if(!isfinite(z)||z<0||z>1){OutputMotion[p]=0;RejectHistory[p]=1;return;}
 if(Info.w&&Info.z){
  // Native motion points to the PREVIOUS REAL OTHER eye. Reconstruct that
  // endpoint before projecting into this eye's previous DLSS output camera.
  float2 at=uv+Motion[p]/Info.xy;
  float oldZ;bool valid=matchingDepth(at,clipOf(uv,z),oldZ);
  float4 previous=valid?mul(PreviousRealToPreviousOutput,clipOf(at,oldZ)):mul(CurrentToPreviousOutput,clipOf(uv,z));
  if(Info.w==2&&valid&&z>0){
   // N -> N-2 same-eye flow must end at the last N-1 DLSS output.
   // Interpolate world endpoints, not screen UV or differently scaled clips.
   float4 currentClip=clipOf(uv,z),oldClip=clipOf(at,oldZ);
   float cw=dot(CurrentWorldW,currentClip),pw=dot(PreviousWorldW,oldClip);
   if(cw>1e-8&&pw>1e-8)previous=lerp(mul(CurrentToPreviousOutput,currentClip)/cw,previous/pw,Blend.x);
   else {previous=mul(CurrentToPreviousOutput,currentClip);valid=false;}
  }
  if(previous.w>1e-8&&all(isfinite(previous)))mv=(uvOf(previous)-(uv-Jitter.xy/Info.xy))*Info.xy;
  else valid=false;
  reject=valid?0:1;
 }else if(Info.w){
  // AFW generated-eye flow already ends at this eye's previous real frame.
  // Remove raster jitter before feeding the per-eye temporal accumulator.
  mv=Motion[p]*Info.xy+Jitter.xy-Jitter.zw;
  uint provenance=uint(max(Coverage[p].w,0))>>2;
  reject=(provenance==1||provenance==2||provenance==6)?0:1;
  if(!reject){float oldZ;if(!matchingDepth(uv+Motion[p],clipOf(uv,z),oldZ))reject=1;}
  if(reject){float4 previous=mul(CurrentToPreviousOutput,clipOf(uv,z));mv=previous.w>1e-8?(uvOf(previous)-(uv-Jitter.xy/Info.xy))*Info.xy:0;}
 }
 if(!all(isfinite(mv))||any(abs(mv)>float2(Info.xy)*2)){mv=0;reject=1;}
 OutputMotion[p]=mv;RejectHistory[p]=reject;
}
