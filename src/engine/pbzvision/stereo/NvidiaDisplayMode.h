#pragma once
#include <windows.h>

namespace pbz::stereo::vision::displaymode {
// S_FALSE while the worker switches modes; S_OK only after physical signal
// verification. OS display changes never run under the Present/backend mutex.
HRESULT Request(HWND window,unsigned outputHz);
void Release();
}
