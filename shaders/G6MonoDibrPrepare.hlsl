// CAM2 transport adapter only. Admission and history are owned by PDAFWPlugin.
Buffer<float> depth : register(t0);
Buffer<float> motion : register(t1);
Buffer<float> ui : register(t2);
RWTexture2D<float> outDepth : register(u0);
RWTexture2D<float2> outMotion : register(u1);
RWTexture2D<uint> outSemantic : register(u2);
cbuffer Args : register(b0) {
    uint width,height,motionConvention,pad0;
    float2 pad1;uint hasUi,pad2;float2 pad3;uint hasMaskStorage,expectedCameraCrc;
}
[numthreads(8,8,1)]
void main(uint2 p:SV_DispatchThreadID){
    if(any(p>=uint2(width,height)))return;
    uint i=p.y*width+p.x,flags=0;
    float d=depth[i];float2 mv=float2(motion[2*i],motion[2*i+1]);
    if(isfinite(d)&&d>=0&&d<=1)flags|=1;
    if(all(isfinite(mv))&&(motionConvention==1||motionConvention==2))flags|=2;
    if(motionConvention==2)mv*=float2(width,height);
    if(hasUi&&ui[i]>.5)flags|=64;
    if(hasMaskStorage){
        uint end=width*height+(width*height)/8;
        uint crc=uint(ui[end])|(uint(ui[end+1])<<16);
        if(crc==expectedCameraCrc){
            float code=ui[width*height+(i>>3)];
            uint ped=uint(code),vehicle=uint(round(frac(code)*512));
            // 0 is unknown; vehicle 257 is an advertised but damaged mask.
            if(ped>=1&&ped<=256){flags|=4;if(((ped-1)>>(i&7))&1)flags|=8;}
            if(vehicle>=1&&vehicle<=256){flags|=16;if(((vehicle-1)>>(i&7))&1)flags|=32;}
        }
    }
    outDepth[p]=(flags&1)?d:-1;
    outMotion[p]=(flags&2)?mv:0;
    outSemantic[p]=flags;
}
