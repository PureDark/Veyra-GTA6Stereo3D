#pragma once
#include <d3d12.h>
#include <dxgi1_6.h>
#include <array>
#include <cstdint>
namespace pd {inline constexpr unsigned MaxGeneratedFrames=16;}
namespace pbz {
// Host adapter: only the fields consumed by PBZ's standalone scanout backend.
struct Frame {
 ID3D12GraphicsCommandList* commands{};ID3D12Resource* color{};ID3D12Fence* completionFence{};
 uint64_t completionValue{},frameId{},sourceQpc{};bool hdr{},colorSpaceKnown{},reset{};
 DXGI_COLOR_SPACE_TYPE colorSpace=DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
 struct {bool reset{},nativePairReady{};uint64_t epoch{},scene{};} stereo;
 struct NativeInput {bool reset{};};std::array<NativeInput,2> nativeInputs;
};
}
