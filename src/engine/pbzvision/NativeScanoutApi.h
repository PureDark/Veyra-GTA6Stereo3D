#pragma once
#include <d3d12.h>
#include <dxgi1_6.h>
namespace pd {
struct NativeScanoutCallbacks {unsigned size=sizeof(NativeScanoutCallbacks),version=1;void* context{};
HRESULT(__stdcall* attach)(void*,ID3D12CommandQueue*,IDXGISwapChain4*,HWND){};void(__stdcall* detach)(void*){};};
}
