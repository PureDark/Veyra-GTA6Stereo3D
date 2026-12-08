#pragma once
namespace veyra::engine {
struct NativeDlssSettings {
    bool enabled=false;
    unsigned model=0;
    bool valid() const { return model<3; }
    bool operator==(const NativeDlssSettings&) const = default;
};
}
