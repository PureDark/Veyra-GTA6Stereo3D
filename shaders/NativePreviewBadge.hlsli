#ifndef VEYRA_NATIVE_PREVIEW_BADGE
#define VEYRA_NATIVE_PREVIEW_BADGE
#include "NativePreviewBadgeMask.hlsli"
float PreviewBadgeCoverage(int2 p,uint mode){
    if(any(p<0)||p.x>=244||p.y>=84)return 0;
    uint at=(p.y+(mode-1)*84)*244+p.x;
    return float((PreviewBadgeMaskWords[at/8]>>((at%8)*4))&15)/15.0;
}
// Composited after presentation mapping, and before video YUV conversion.
// hdrMode: 0 sRGB, 1 linearColor scRGB, 2 PQ BT.2020.
float3 NativePreviewBadge(float3 color,float2 uv,float2 canvas,uint mode,uint hdrMode){
    if(mode<1||mode>2)return color;
    float scale=max(canvas.y/1080.0,0.25);
    float2 p=uv*canvas/scale-24.0;
    if(any(p < -1.0)||p.x>245||p.y>85)return color;
    const float radius=6.0;
    float2 q=abs(p-float2(122,42))-float2(122-radius,42-radius);
    float distance=length(max(q,0.0))+min(max(q.x,q.y),0.0)-radius;
    float coverage=saturate(0.5-distance*scale);
    float2 samplePoint=p-0.5;
    int2 base=int2(floor(samplePoint));float2 f=frac(samplePoint);
    float ink=lerp(lerp(PreviewBadgeCoverage(base,mode),PreviewBadgeCoverage(base+int2(1,0),mode),f.x),
                   lerp(PreviewBadgeCoverage(base+int2(0,1),mode),PreviewBadgeCoverage(base+1,mode),f.x),f.y);
    float3 linearColor=color;
    if(hdrMode==2)linearColor=HdrDecodePq(color);
    else if(hdrMode==0)linearColor=lerp(pow(max((color+0.055)/1.055,0.0),2.4),color/12.92,step(color,0.04045));
    float white=hdrMode?203.0/80.0:1.0;
    float3 background=float3(0.012,0.014,0.020)*white;
    float3 foreground=(p.y<44?0.95:0.60)*white;
    float3 badge=lerp(background,foreground,ink);
    linearColor=lerp(linearColor,badge,coverage*(0.96+0.04*ink));
    if(hdrMode==2)return HdrEncodePq(linearColor);
    if(hdrMode==0)return lerp(1.055*pow(max(linearColor,0.0),1.0/2.4)-0.055,linearColor*12.92,step(linearColor,0.0031308));
    return linearColor;
}
#endif
