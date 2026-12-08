Texture2D<uint> badBlocks : register(t0);
Buffer<float> table : register(t1);
RWTexture2D<uint2> state : register(u0);
cbuffer Args : register(b0) { uint reset; uint padding0; uint padding1; uint padding2; }
groupshared uint bad[256],globalBad[256];
[numthreads(256,1,1)]
void main(uint lane:SV_GroupIndex) {
    uint v=0,g=0;
    for(uint i=lane;i<32400;i+=256){uint b=badBlocks.Load(int3(i%240,i/240,0));v+=b&127;g|=b>>31;}
    bad[lane]=v;globalBad[lane]=g;GroupMemoryBarrierWithGroupSync();
    for(uint n=128;n>0;n/=2){if(lane<n){bad[lane]+=bad[lane+n];globalBad[lane]|=globalBad[lane+n];}GroupMemoryBarrierWithGroupSync();}
    // Small damaged blocks only reject local history. A wrong frame identity
    // or widespread loss still cannot supply a valid temporal reconstruction.
    if(lane==0)state[uint2(0,0)]=uint2(globalBad[0]||bad[0]>1920*1080/4,
        (reset||asuint(table[140])!=0)?1:state[uint2(0,0)].x);
}
