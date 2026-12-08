#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace pbz::stereo::vision {
// Updated once per original game Present, independently of menu visibility or
// the scanout worker. Reading it never takes the menu/config/render locks.
inline std::atomic<uint64_t>& SourceFrameCount(){static std::atomic<uint64_t> count{};return count;}
// Call at one consistent phase of each whole stereo cycle. QPC avoids the
// coarse GetTickCount64 bucket moving across one eye/pair boundary (58/62).
// Repeated content never increments pairs; no clamp to the nominal rate.
struct PairRateSample {
    int64_t at{};uint64_t source{},pairs{},real{},generated{};bool initialized{};
    double gameFps{},pairFps{},fgFps{};
    bool Observe(int64_t now,int64_t frequency,uint64_t nextSource,uint64_t nextPairs,uint64_t nextReal,uint64_t nextGenerated){
        if(frequency<=0)return false;
        if(!initialized){at=now;source=nextSource;pairs=nextPairs;real=nextReal;generated=nextGenerated;initialized=true;return false;}
        const auto elapsed=now-at;if(elapsed<frequency/2)return false;
        const auto scale=double(frequency)/double(elapsed);
        gameFps=double(nextSource-source)*scale;pairFps=double(nextPairs-pairs)*scale;
        fgFps=nextGenerated!=generated?double(nextReal-real+nextGenerated-generated)*scale:0.;
        at=now;source=nextSource;pairs=nextPairs;real=nextReal;generated=nextGenerated;return true;
    }
};
struct RateHUD {
    uint32_t scale{2},enabled{};
    std::array<uint32_t,8> text{};
    bool operator==(const RateHUD&)const=default;
    static RateHUD Make(bool enabled,unsigned height,bool valid,double game,double pairs){
        RateHUD result;result.enabled=enabled;result.scale=std::clamp(height/540u,2u,4u);
        char rows[2][32]{};
        if(valid&&std::isfinite(game)&&std::isfinite(pairs)){
            std::snprintf(rows[0],sizeof(rows[0]),"GAME %5.1f FPS",std::clamp(game,0.,999.9));
            std::snprintf(rows[1],sizeof(rows[1]),"PAIR %5.1f /S",std::clamp(pairs,0.,999.9));
        }else{
            std::snprintf(rows[0],sizeof(rows[0]),"GAME  --.- FPS");
            std::snprintf(rows[1],sizeof(rows[1]),"PAIR  --.- /S");
        }
        for(unsigned row=0;row<2;++row)for(unsigned i=0;i<16;++i)
            result.text[row*4+i/4]|=uint32_t(static_cast<unsigned char>(rows[row][i]))<<((i%4)*8);
        return result;
    }
};
// Appended to the eye extraction shader. Both eyes use identical text at the
// screen plane; no ImGui frame, additional texture, draw or full-screen copy.
inline constexpr char RateHUDShader[]=R"(
uint2 RateGlyph(uint c){
    switch(c){
    case 48: return uint2(0xae62e,0x3a33); // 0
    case 49: return uint2(0x210c4,0x3884); // 1
    case 50: return uint2(0x4422e,0x7c44); // 2
    case 51: return uint2(0x7420f,0x3e10); // 3
    case 52: return uint2(0x4a988,0x211f); // 4
    case 53: return uint2(0x7843f,0x3e10); // 5
    case 54: return uint2(0x7842e,0x3a31); // 6
    case 55: return uint2(0x2221f,0x842); // 7
    case 56: return uint2(0x7462e,0x3a31); // 8
    case 57: return uint2(0xf462e,0x3a10); // 9
    case 71: return uint2(0xe862e,0x3a31); // G
    case 65: return uint2(0xfc62e,0x4631); // A
    case 77: return uint2(0xad771,0x4631); // M
    case 69: return uint2(0x7843f,0x7c21); // E
    case 80: return uint2(0x7c62f,0x421); // P
    case 82: return uint2(0x7c62f,0x4525); // R
    case 73: return uint2(0x2108e,0x3884); // I
    case 70: return uint2(0x7843f,0x421); // F
    case 83: return uint2(0x7043e,0x3e10); // S
    case 47: return uint2(0x22210,0x422); // /
    case 46: return uint2(0x0,0x3180); // .
    case 45: return uint2(0xf8000,0x0); // -
    default:return 0;
    }
}
float4 RateOverlay(float4 scene,float2 pixel){
    [branch] if(!hudEnabled||any(pixel<24)||any(pixel>=24+float2(100,22)*hudScale))return scene;
    uint2 p=(uint2(pixel)-24)/hudScale;
    bool ink=false;
    if(all(p>=2)){
        p-=2;
        uint row=p.y/9,col=p.x/6;
        if(row<2&&col<16&&p.x%6<5&&p.y%9<7){
            uint4 packed=row?hudRow1:hudRow0;
            uint c=(packed[col/4]>>((col%4)*8))&255;
            uint2 glyph=RateGlyph(c);
            uint y=p.y%9;
            ink=(((y<4?glyph.x:glyph.y)>>((y%4)*5+p.x%6))&1)!=0;
        }
    }
    // HDR output is already PQ encoded here: white=203 nits, background=2 nits.
    float level=encoding==0?(ink?.9:.025):(ink?.580689:.188207);
    return float4(level.xxx,1);
}
)";
}

