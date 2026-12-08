#pragma once
#include <functional>
struct ID3D12GraphicsCommandList;
namespace veyra::gfx { class CommandSlotRing; }
namespace veyra::pipeline::afwdoc {
void initialize();
void request();
bool takeRequest();
bool capture(gfx::CommandSlotRing& ring, ID3D12GraphicsCommandList* list, const std::function<void()>& evaluate);
}
