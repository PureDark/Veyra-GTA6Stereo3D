#pragma once
#include "G6PadProtocol.h"
#include <array>
#include <algorithm>
#include <cmath>
namespace veyra::pipeline {
struct XrControllerInput {float x=0,y=0,trigger=0;bool modifier=false,click=false,primary=false,secondary=false;};
inline g6p_input xrMapControllerInput(const std::array<XrControllerInput,2>& hands){
    g6p_input result{};result.enabled=1;
    auto axis=[](float v){v=std::clamp(v,-1.f,1.f);const float a=std::abs(v);return a<=.15f?0.f:std::copysign((a-.15f)/.85f,v);};
    auto byte=[](float v){return uint8_t(std::lround(128+v*(v<0?128:127)));};
    for(unsigned e=0;e<2;++e){
        const auto& h=hands[e];
        if(!std::isfinite(h.x)||!std::isfinite(h.y)||!std::isfinite(h.trigger)){result={};for(auto& a:result.sticks)a=128;return result;}
        // Right grip is dedicated to aim. Only left grip is a modifier;
        // aiming must never suppress the right stick or change R2 into R1.
        const bool dpad=e==0&&hands[0].modifier;
        result.sticks[e*2]=dpad?128:byte(axis(h.x));result.sticks[e*2+1]=dpad?128:byte(axis(-h.y));
        if(dpad){
            if(h.x>.55f)result.buttons|=G6P_RIGHT;if(h.x<-.55f)result.buttons|=G6P_LEFT;
            if(h.y>.55f)result.buttons|=G6P_UP;if(h.y<-.55f)result.buttons|=G6P_DOWN;
        }
        if(!e){
            if(h.trigger>.1f)result.buttons|=G6P_L1;
        }else{
            if(h.modifier){result.buttons|=G6P_L2;result.triggers[0]=255;}
            if(hands[0].modifier){
                if(h.trigger>.1f)result.buttons|=G6P_R1;
            }else{
                result.triggers[1]=uint8_t(std::lround(std::clamp(h.trigger,0.f,1.f)*255));
                if(h.trigger>.1f)result.buttons|=G6P_R2;
            }
        }
        if(h.click)result.buttons|=e?G6P_R3:G6P_L3;
        if(h.primary)result.buttons|=e?G6P_CROSS:G6P_SQUARE;
        if(h.secondary)result.buttons|=e?G6P_CIRCLE:G6P_TRIANGLE;
    }
    return result;
}
}
