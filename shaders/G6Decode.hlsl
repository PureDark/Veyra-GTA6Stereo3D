#include "G6Transport.hlsli"
RWBuffer<float> depth : register(u0);
RWBuffer<float> motion : register(u1);
RWBuffer<float> uiMask : register(u2);
groupshared uint3 sums[G6_BLOCK];
groupshared uint blockValid;
#ifdef G6_RGB_SINGLE
groupshared uint pedBytes[36];
uint readClassByte(uint t,uint base) {
    if(t<36) {
        bool ok;
        uint value=streamByte(base+t,ok);
        pedBytes[t]=ok?value:256u;
    }
    GroupMemoryBarrierWithGroupSync();
    if(t==0) {
        uint a=1,b=0,invalid=0,expected=0;
        [unroll] for(uint j=0;j<G6_PED_BLOCK_BYTES;++j) {
            uint value=pedBytes[j];
            invalid|=value>>8;
            a+=value;
            b+=a;
        }
        [unroll] for(uint k=0;k<4;++k) {
            uint value=pedBytes[G6_PED_BLOCK_BYTES+k];
            invalid|=value>>8;
            expected|=value<<(8*k);
        }
        // a <= 8161; b can exceed 65521.
        pedBytes[32]=(invalid==0 && (a|((b%65521)<<16))==expected);
    }
    GroupMemoryBarrierWithGroupSync();
    uint code=0;
    if(t<G6_PED_BLOCK_BYTES && pedBytes[32]!=0)code=pedBytes[t]+1;
    return code;
}

#endif
[numthreads(G6_BLOCK,1,1)]
void main(uint t:SV_GroupIndex,uint3 group:SV_GroupID) {
    uint i=group.x*G6_BLOCK+t,n=min(G6_BLOCK,G6_COUNT-group.x*G6_BLOCK);
    uint z=0,mv=0,a=0,b=0,bad=table[512]==0;
    if(t<n)[unroll]for(uint k=0;k<7;++k){bool ok;uint v=streamByte(i*7+k,ok);bad|=!ok;a+=v;b+=(7*(n-t)-k)*v;if(k<3)z|=v<<(k*8);else mv|=v<<((k-3)*8);}
    sums[t]=uint3(a,b,bad);GroupMemoryBarrierWithGroupSync();
    [unroll]for(uint offset=G6_BLOCK/2;offset>0;offset>>=1){if(t<offset){sums[t].xy+=sums[t+offset].xy;sums[t].z|=sums[t+offset].z;}GroupMemoryBarrierWithGroupSync();}
    if(t==0){uint expected=0,invalid=0;
        [unroll]for(uint k=0;k<4;++k){bool ok;expected|=streamByte(G6_PAYLOAD+group.x*4+k,ok)<<(8*k);invalid|=!ok;}
        uint actual=((sums[0].x+1)%65521)|(((sums[0].y+n*7)%65521)<<16);blockValid=!(invalid|sums[0].z)&&actual==expected;}
    GroupMemoryBarrierWithGroupSync();
    // The HUD plane stays binary. The suffix holds one exact float per eight
    // scene pixels: zero means unavailable, 1..256 encode a checked PED byte.
    // Replace every block on every frame, including legacy/invalid headers.
    uint pedCode=0,vehicleCode=0;
#ifdef G6_RGB_SINGLE
    if(table[525]==1 && table[523]==1 && blockValid!=0) {
        uint base=G6_PED_BYTES+group.x*36;
        pedCode=readClassByte(t,base);
        if(table[526]==1) {
            GroupMemoryBarrierWithGroupSync(); // All lanes consumed the PED shared bytes.
            vehicleCode=readClassByte(t,base+G6_BLOCKS*36);
            if(vehicleCode==0)vehicleCode=257; // Advertised vehicle block failed.
        }
    }
#endif
    if(group.x==0 && t<2) {
        uint crc=(table[525]==1 && table[523]==1)?asuint(table[16+255]):0;
        uiMask[G6_COUNT+G6_COUNT/8+t]=float((crc>>(16*t))&65535u);
    }
    if(t<G6_PED_BLOCK_BYTES)uiMask[G6_COUNT+group.x*G6_PED_BLOCK_BYTES+t]=float(pedCode)+float(vehicleCode)*(1.0/512.0); // Exact in R32F; integer part preserves the PED reader ABI.
    if(t>=n)return; // All lanes MUST reach every barrier in the partial last block.
    const bool hasUi=table[524]==1;
    uiMask[i]=blockValid&&hasUi&&(z&0x800000)?1:0;
    if(hasUi)z&=0x7fffff;
    float d=asfloat(z<<7);float2 v=float2(f16tof32(mv&65535),f16tof32(mv>>16));
    // Diagnostic build: +Inf means block check failure, -Inf means invalid source value.
    // Consumers still reject both through isfinite(); accepted samples are unchanged.
    depth[i]=asfloat(blockValid&&z<0xff0000&&isfinite(d)&&d>=0&&d<=1?asuint(d):(blockValid?0xff800000u:0x7f800000u));
    motion[2*i]=asfloat(blockValid&&all(isfinite(v))?asuint(v.x):(blockValid?0xff800000u:0x7f800000u));
    motion[2*i+1]=asfloat(blockValid&&all(isfinite(v))?asuint(v.y):(blockValid?0xff800000u:0x7f800000u));
}
