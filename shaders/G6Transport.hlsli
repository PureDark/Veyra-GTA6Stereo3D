// v7: first refresh has 1080p color, both refreshes carry one continuous stream.
#define G6_WIDTH 1920
#define G6_HEIGHT 1080
#define G6_COUNT (G6_WIDTH*G6_HEIGHT)
#define G6_BLOCK 256
#define G6_BLOCKS (G6_COUNT/G6_BLOCK)
#define G6_PAYLOAD (G6_COUNT*7)
#define G6_METADATA (G6_PAYLOAD+G6_BLOCKS*4)
#define G6_PED_BYTES (G6_METADATA+3136)
#define G6_PED_BLOCK_BYTES 32
#define G6_MIXED_PIXELS (3840*2128-1924*1082)
#define G6_PIXELS (G6_MIXED_PIXELS+3840*2128)
#define G6_Y_BITS (G6_PIXELS*7)
#define G6_TABLE_FLOATS 4896
#ifdef G6_RGB_SINGLE
Texture2D<float4> rgbPacked : register(t0); // Untouched BGR bytes in RGBA8 texels.
float rgbCode(uint2 p,uint c){uint byte=p.x*3+(2-c);return round(rgbPacked.Load(int3(byte/4,p.y,0))[byte&3]*255.0);}
#else
Texture2D<float> mixedY : register(t0);
#endif
Texture2D<float2> mixedUV : register(t2);
Texture2D<float> dataY : register(t3);
Texture2D<float2> dataUV : register(t4);
#ifdef G6_CALIBRATE
RWBuffer<float> table : register(u0);
#else
Buffer<float> table : register(t1);
#endif
float yCode(uint frame,uint2 p){
#ifdef G6_RGB_SINGLE
return rgbCode(p,1)*4.0;
#else
return round((frame?dataY.Load(int3(p,0)):mixedY.Load(int3(p,0)))*65535.0/64.0);
#endif
}
float uvCode(uint frame,uint2 p,uint c){float2 v=frame?dataUV.Load(int3(p,0)):mixedUV.Load(int3(p,0));return round(v[c]*65535.0/64.0);}
uint nearest(float code,uint base,uint maximum,out bool ok){
    uint lo=0,hi=maximum;
    [loop]while(lo<hi){uint mid=(lo+hi)/2;if(code>0.5*(table[base+mid]+table[base+mid+1]))lo=mid+1;else hi=mid;}
    ok=abs(code-table[base+lo])<=2.0;return lo;
}
uint ySymbol(uint i,out bool ok){
    uint frame=i>=G6_MIXED_PIXELS;i-=frame?G6_MIXED_PIXELS:0;
    uint2 p;
    if(!frame&&i<1916*1082)p=uint2(1924+i%1916,i/1916);
    else {i-=frame?0:1916*1082;p=uint2(i%3840,i/3840+(frame?0:1082));}
    return nearest(yCode(frame,p),544+frame*2176+((p.y&3)*4+(p.x&3))*128,127,ok);
}
uint uvSymbol(uint i,uint channel,out bool ok){
    uint frame=i>=G6_MIXED_PIXELS/8;i-=frame?G6_MIXED_PIXELS/8:0;
    uint2 p;
    if(!frame&&i<479*541)p=uint2(481+i%479,i/479);
    else {i-=frame?0:479*541;p=uint2(i%960,i/960+(frame?0:541));}
    // Chroma sample at luma x+2 is inside the 4x2 cell's filter footprint.
    return nearest(uvCode(frame,uint2(p.x*2+1,p.y),channel),544+frame*2176+2048+channel*64+(p.y&1)*32,31,ok);
}
uint streamByte(uint offset,out bool ok){
#ifdef G6_RGB_SINGLE
    uint bit=offset*8,result=0,used=0;ok=true;
    [loop]while(used<8){
        uint s=bit/7,channel=s%3,index=s/3,shift=bit%7,n=min(7-shift,8-used);
        uint2 p=index<1916*1082?uint2(1924+index%1916,index/1916):uint2((index-1916*1082)%3840,1082+(index-1916*1082)/3840);
        bool good;uint symbol=nearest(rgbCode(p,channel),544+channel*128,127,good);
        ok=ok&&good&&index<G6_MIXED_PIXELS;
        result|=((symbol>>shift)&((1u<<n)-1))<<used;bit+=n;used+=n;
    }
    return result;
#else
    uint bit=offset*8,result=0,used=0;ok=true;
    [loop]while(used<8){
        uint shift,n,symbol;bool good;
        if(bit<G6_Y_BITS){shift=bit%7;n=min(7-shift,8-used);symbol=ySymbol(bit/7,good);}
        else {uint uv=bit-G6_Y_BITS;shift=uv%5;n=min(5-shift,8-used);symbol=uvSymbol(uv/10,(uv%10)/5,good);}
        result|=((symbol>>shift)&((1u<<n)-1))<<used;ok=ok&&good;used+=n;bit+=n;
    }
    return result;
#endif
}
