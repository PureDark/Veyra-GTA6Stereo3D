#define G6_CALIBRATE
#include "G6Transport.hlsli"
groupshared uint cameraGood[256];
cbuffer Expected : register(b0) { uint expectedId;uint paired; }
bool headers(out uint frame,out uint4 extent,out uint profile,out uint uiFormat) {
    bool valid=paired!=0;
    #ifdef G6_RGB_SINGLE
    for(uint c=0;c<3;++c)for(uint k=0;k<127;++k)valid=valid&&table[544+c*128+k+1]-table[544+c*128+k]>=1.0;
#else
    for(uint f=0;f<2;++f){
        for(uint phase=0;phase<16;++phase)for(uint k=0;k<127;++k){uint at=544+f*2176+phase*128+k;valid=valid&&table[at+1]-table[at]>=3.0;}
        for(uint phase=0;phase<4;++phase)for(uint k=0;k<31;++k){uint at=544+f*2176+2048+phase*32+k;valid=valid&&table[at+1]-table[at]>=3.0;}
    }
    #endif
    uint words[16];for(uint k=0;k<16;++k)words[k]=0;
    uint crc=0xffffffff;
    for(uint b=0;b<64;++b){
        uint v[3];bool ok[3];
        [unroll]for(uint r=0;r<3;++r){
            v[r]=0;ok[r]=true;
            [unroll]for(uint bit=0;bit<8;++bit){
                float c=yCode(1,uint2(r*1024+(b*8+bit)*2,2148));
                bool one=c>500;ok[r]=ok[r]&&(one?c>700:c<300);v[r]|=uint(one)<<bit;
            }
        }
        bool ab=ok[0]&&ok[1]&&v[0]==v[1],ac=ok[0]&&ok[2]&&v[0]==v[2],bc=ok[1]&&ok[2]&&v[1]==v[2];
        uint value=ab||ac?v[0]:v[1];valid=valid&&(ab||ac||bc);words[b/4]|=value<<((b&3)*8);
        if(b<60){crc^=value;[unroll]for(uint bit=0;bit<8;++bit)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1)));}
    }
    // Each capability is used only after the header majority vote and CRC.
    uiFormat=words[13]&7u;
    frame=words[2];extent=uint4(words[3],words[4],words[7],words[8]);profile=words[14];
    #ifdef G6_RGB_SINGLE
    const uint maxFormat=0x00071827;
    const uint wireMagic=0x38443647,wireKind=0x308;
#else
    const uint maxFormat=0x00071821;
    const uint wireMagic=0x37443647,wireKind=0x207;
#endif
    return valid&&words[0]==wireMagic&&words[1]==wireKind&&frame==expectedId&&
        all(extent==uint4(1920,1080,1920,1080))&&words[5]==G6_WIDTH&&words[6]==G6_HEIGHT&&
        words[9]==G6_PAYLOAD&&words[10]==G6_PAYLOAD&&words[11]==G6_BLOCK&&words[12]==G6_BLOCKS&&
        (words[13]>=0x00071820&&words[13]<=maxFormat&&(uiFormat&6u)!=4u)&&profile>=1&&profile<=2&&words[15]==~crc;
}
[numthreads(256,1,1)]
void main(uint t:SV_GroupIndex) {
#ifdef G6_RGB_SINGLE
    if(t<128)for(uint c=0;c<3;++c){
        float sum=0;uint n=0;
        for(uint y=2128+c*4;y<2132+c*4;++y)for(uint x=t*4;x<3840;x+=512)
            for(uint dx=0;dx<4&&x+dx<3840;++dx){sum+=rgbCode(uint2(x+dx,y),c);++n;}
        table[544+c*128+t]=sum/n;
    }
    DeviceMemoryBarrierWithGroupSync();
#else
        for(uint frame=0;frame<2;++frame){
        if(t<128)for(uint phase=0;phase<16;++phase){
            float sum=0;uint n=0;
            for(uint x=4*t+(phase&3);x<3840;x+=512){sum+=yCode(frame,uint2(x,2128+(phase>>2)));++n;}
            table[544+frame*2176+phase*128+t]=sum/n;
        }
        if(t<32)for(uint channel=0;channel<2;++channel)for(uint phase=0;phase<2;++phase){
            float sum=0;uint n=0;
            for(uint y=2132;y<2148;y+=2)if(((y/2)&1)==phase)for(uint bx=0;bx<960;++bx){
                uint symbol=channel?((bx*7+(y/2)*11)&31):(bx&31);
                if(symbol==t){sum+=uvCode(frame,uint2(bx*2+1,y/2),channel);++n;}
            }
            table[544+frame*2176+2048+channel*64+phase*32+t]=sum/n;
        }
    }
    DeviceMemoryBarrierWithGroupSync();
    // The carrier is affine in raw Y. Neutral calibration pixels are rounded
    // to integer P010 codes; using each rounded value as a decision centre
    // creates ties for payload pixels with different chroma. Fit each dither
    // phase independently, retaining the measured slope/offset and rejecting
    // a non-affine or collapsed signal instead of relaxing payload checks.
    if(t<16)for(uint frame=0;frame<2;++frame){
        uint base=544+frame*2176+t*128;
        float sum=0,cross=0;
        for(uint k=0;k<128;++k){float code=table[base+k];sum+=code;cross+=(float(k)-63.5)*code;}
        float mean=sum/128.0,slope=cross/174752.0,error=0;
        for(uint k=0;k<128;++k)error=max(error,abs(table[base+k]-(mean+slope*(float(k)-63.5))));
        bool good=slope>=3.0&&error<=1.5;
        for(uint k=0;k<128;++k)table[base+k]=good?mean+slope*(float(k)-63.5):0;
    }
    DeviceMemoryBarrierWithGroupSync();
    #endif
    if(t==0){uint id,profile,uiFormat;uint4 ext;bool valid=headers(id,ext,profile,uiFormat);
        table[524]=valid?(uiFormat&1u):0; // Existing HUD capability remains a boolean.
        table[525]=valid?((uiFormat>>1)&1u):0;
        table[526]=valid?(uiFormat>>2):0;
        table[512]=valid?1:0;table[513]=asfloat(id);table[514]=valid?7:0;table[515]=G6_WIDTH;table[516]=G6_HEIGHT;
        table[517]=ext.x;table[518]=ext.y;table[519]=ext.z;table[520]=ext.w;table[521]=profile;
        uint meta[16];for(uint k=0;k<16;++k)meta[k]=0;
        uint crc=0xffffffff;bool good=valid;
        for(uint k=0;k<64;++k){bool ok;uint v=streamByte(G6_METADATA+k,ok);good=good&&ok;meta[k/4]|=v<<((k&3)*8);
            if(k<60){crc^=v;[unroll]for(uint bit=0;bit<8;++bit)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1)));}}
        good=good&&meta[0]==0x374d3647&&meta[1]==id&&meta[6]==3136&&meta[7]==1024&&meta[8]==64&&meta[9]==3&&meta[15]==~crc;
        for(uint k=0;k<16;++k)table[k]=asfloat(good?meta[k]:0u);
        table[522]=good?1:0;
    }
    DeviceMemoryBarrierWithGroupSync();
    // Three independently sampled copies; majority recovery before CRC32.
    if(t<256){
        uint word=0;bool good=table[522]!=0;
        for(uint k=0;k<4;++k){
            uint v[3];bool ok[3];
            [unroll]for(uint r=0;r<3;++r)v[r]=streamByte(G6_METADATA+64+r*1024+t*4+k,ok[r]);
            bool ab=ok[0]&&ok[1]&&v[0]==v[1],ac=ok[0]&&ok[2]&&v[0]==v[2],bc=ok[1]&&ok[2]&&v[1]==v[2];
            word|=(ab||ac?v[0]:v[1])<<(k*8);good=good&&(ab||ac||bc);
        }
        table[16+t]=asfloat(word);cameraGood[t]=good?1:0;
    }
    DeviceMemoryBarrierWithGroupSync();
    if(t==0){
        bool good=table[522]!=0;uint crc=0xffffffff;
        for(uint k=0;k<256;++k){good=good&&cameraGood[k]!=0;
            if(k<255){uint word=asuint(table[16+k]);
                [unroll]for(uint b=0;b<4;++b){crc^=(word>>(b*8))&255;
                    [unroll]for(uint bit=0;bit<8;++bit)crc=(crc>>1)^(0xedb88320u&(0u-(crc&1)));}}
        }
        good=good&&asuint(table[16])==0x324d4143&&asuint(table[17])==2&&(asuint(table[18])&29)==29&&
            asuint(table[19])==1024&&asuint(table[20])==expectedId&&asuint(table[21])==asuint(table[2])&&
            asuint(table[22])==asuint(table[3])&&asuint(table[25])==uint(table[517])&&asuint(table[26])==uint(table[518])&&
            asuint(table[28])==asuint(table[4])&&asuint(table[29])==asuint(table[5])&&asuint(table[271])==~crc;
        for(uint k=32;k<80;++k)good=good&&isfinite(table[k]);
        good=good&&table[48]>.05&&table[53]>.05&&table[59]==-1&&table[63]==0&&table[62]>0;
        table[523]=good?1:0;
        if(!good)for(uint k=16;k<272;++k)table[k]=0; // No stale camera after loss/corruption.
    }
}
