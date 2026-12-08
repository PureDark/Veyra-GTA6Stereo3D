#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
namespace veyra::engine {
enum class SharpenMethod : uint8_t { Cas, Nis, Luma, Adaptive, Clarity };
enum class SharpenPosition : uint8_t { BeforeNr, AfterNr };
struct SharpenParameter { const char* name; const char* label; float initial, minimum, maximum; bool integral; };
struct SharpenEffect { const char* file; const char* technique; const char* label; uint32_t count; std::array<SharpenParameter,16> parameters; };
inline constexpr std::array<SharpenEffect,5> kSharpenEffects{{
    {"CAS.fx","ContrastAdaptiveSharpen","AMD CAS",2, {{
        {"Contrast","对比度适应",0.000000000f,0.000000000f,1.000000000f,false},
        {"Sharpening","锐化强度",1.000000000f,0.000000000f,1.000000000f,false},
    }}},
    {"BaBa_Sharpen_NIS.fx","BaBa_NVSharpen::BaBa_NVSharpen","NVIDIA NIS",1, {{
        {"SharpStrength","锐化强度",2.000000000f,0.000000000f,4.000000000f,false},
    }}},
    {"LumaSharpen.fx","LumaSharpen","LumaSharpen",5, {{
        {"sharp_strength","锐化强度",0.650000000f,0.100000000f,3.000000000f,false},
        {"sharp_clamp","锐化上限",0.035000000f,0.000000000f,1.000000000f,false},
        {"pattern","采样模式",1.000000000f,0.000000000f,3.000000000f,true},
        {"offset_bias","采样半径",1.000000000f,0.000000000f,6.000000000f,false},
        {"show_sharpen","显示锐化差值",0.000000000f,0.000000000f,1.000000000f,true},
    }}},
    {"AdaptiveSharpen.fx","AdaptiveSharpen","AdaptiveSharpen",11, {{
        {"curve_height","锐化强度",1.000000000f,0.010000000f,2.000000000f,false},
        {"curveslope","曲线斜率",0.500000000f,0.010000000f,2.000000000f,false},
        {"L_overshoot","亮部过冲限制",0.003000000f,0.001000000f,0.100000000f,false},
        {"L_compr_low","亮部低值压缩",0.167000000f,0.000000000f,1.000000000f,false},
        {"L_compr_high","亮部高值压缩",0.334000000f,0.000000000f,1.000000000f,false},
        {"D_overshoot","暗部过冲限制",0.009000000f,0.001000000f,0.100000000f,false},
        {"D_compr_low","暗部低值压缩",0.250000000f,0.000000000f,1.000000000f,false},
        {"D_compr_high","暗部高值压缩",0.500000000f,0.000000000f,1.000000000f,false},
        {"scale_lim","缩放限制",0.100000000f,0.010000000f,1.000000000f,false},
        {"scale_cs","缩放曲线",0.056000000f,0.000000000f,1.000000000f,false},
        {"pm_p","边缘响应",0.700000000f,0.010000000f,1.000000000f,false},
    }}},
    {"Clarity.fx","Clarity","Clarity",10, {{
        {"ClarityRadius","模糊半径档位",3.000000000f,0.000000000f,4.000000000f,true},
        {"ClarityOffset","半径倍率",2.000000000f,1.000000000f,5.000000000f,false},
        {"ClarityBlendMode","混合模式",2.000000000f,0.000000000f,6.000000000f,true},
        {"ClarityBlendIfDark","暗部阈值",50.000000000f,0.000000000f,255.000000000f,true},
        {"ClarityBlendIfLight","亮部阈值",205.000000000f,0.000000000f,255.000000000f,true},
        {"ClarityViewBlendIfMask","显示亮度遮罩",0.000000000f,0.000000000f,1.000000000f,true},
        {"ClarityStrength","清晰度强度",0.400000000f,0.000000000f,1.000000000f,false},
        {"ClarityDarkIntensity","暗边强度",0.400000000f,0.000000000f,1.000000000f,false},
        {"ClarityLightIntensity","亮边强度",0.000000000f,0.000000000f,1.000000000f,false},
        {"ClarityViewMask","显示清晰度遮罩",0.000000000f,0.000000000f,1.000000000f,true},
    }}},
}};
struct SharpenSettings {
    bool enabled=false;
    SharpenMethod method=SharpenMethod::Cas;
    SharpenPosition position=SharpenPosition::BeforeNr;
    std::array<std::array<float,16>,5> values=[] {
        std::array<std::array<float,16>,5> result{};
        for(size_t m=0;m<result.size();++m)
            for(size_t p=0;p<kSharpenEffects[m].count;++p)result[m][p]=kSharpenEffects[m].parameters[p].initial;
        return result;
    }();
    bool operator==(const SharpenSettings&) const=default;
    bool configured() const { return *this!=SharpenSettings{}; }
    SharpenSettings active() const { return enabled?*this:SharpenSettings{}; }
    bool sameStructure(const SharpenSettings& b) const {
        return enabled==b.enabled&&(!enabled||(method==b.method&&position==b.position));
    }
    std::string validate() const {
        if(size_t(method)>=kSharpenEffects.size()||unsigned(position)>1)return "invalid sharpening method/position";
        for(size_t m=0;m<values.size();++m)for(size_t p=0;p<kSharpenEffects[m].count;++p) {
            const auto v=values[m][p];const auto& range=kSharpenEffects[m].parameters[p];
            if(!std::isfinite(v)||v<range.minimum||v>range.maximum||(range.integral&&std::floor(v)!=v))return "invalid sharpening parameter";
        }
        return {};
    }
};
inline void writeSharpen(std::ostream& out,const SharpenSettings& s) {
    out<<int(s.enabled)<<' '<<int(s.method)<<' '<<int(s.position);
    for(size_t m=0;m<s.values.size();++m)for(size_t p=0;p<kSharpenEffects[m].count;++p)out<<' '<<s.values[m][p];
}
inline bool readSharpen(std::istream& in,SharpenSettings& s) {
    int enabled,method,position;
    if(!(in>>enabled>>method>>position)||enabled<0||enabled>1||method<0||method>4||position<0||position>1)return false;
    s.enabled=enabled!=0;s.method=SharpenMethod(method);s.position=SharpenPosition(position);
    for(size_t m=0;m<s.values.size();++m)for(size_t p=0;p<kSharpenEffects[m].count;++p)if(!(in>>s.values[m][p]))return false;
    return s.validate().empty();
}
}
