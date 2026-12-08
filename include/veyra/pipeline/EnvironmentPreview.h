#pragma once
#include <atomic>
namespace veyra::pipeline {
// Session-only display switch; never resets the source history or geometry cache.
inline std::atomic<bool> environmentPreviewEnabled{false};
inline bool toggleEnvironmentPreview() {
    bool before=environmentPreviewEnabled.load(std::memory_order_relaxed);
    while(!environmentPreviewEnabled.compare_exchange_weak(before,!before,std::memory_order_relaxed)){}
    return !before;
}
}
