#pragma once
#include <algorithm>
#include <cmath>

namespace pbz::stereo::vision {
struct ExposureTiming {
    static constexpr float MinDuration=500.f,MaxDuration=7000.f,DefaultDuration=3000.f;
    // Negative offsets use the queued eye's predicted VSync; non-negative
    // offsets use display confirmation. Neither range depends on duration.
    static constexpr float MinOffset=-8000.f,MaxOffset=8000.f,DefaultOffset=4500.f;
    static float Duration(float us){return std::isfinite(us)?std::clamp(us,MinDuration,MaxDuration):DefaultDuration;}
    static float Offset(float us){return std::isfinite(us)?std::clamp(us,MinOffset,MaxOffset):DefaultOffset;}
};
}
