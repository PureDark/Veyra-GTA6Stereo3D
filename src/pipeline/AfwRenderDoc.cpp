#include "veyra/pipeline/AfwRenderDoc.h"
#include "veyra/gfx/CommandSlotRing.h"
#include "veyra/Log.h"
#include <atomic>
#include <filesystem>
#include <format>
#include <vector>
#if __has_include(<renderdoc_app.h>)
#include <renderdoc_app.h>
#endif

namespace veyra::pipeline::afwdoc {
static std::atomic_bool pending{};
#if __has_include(<renderdoc_app.h>)
static RENDERDOC_API_1_6_0* api = nullptr;

static std::filesystem::path captureTemplate()
{
    std::wstring exe(32768, L'\0');
    DWORD length = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    if (!length || length >= exe.size()) return {};
    exe.resize(length);
    auto dir = std::filesystem::path(exe).parent_path() / "captures";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) return {};
    SYSTEMTIME now{};
    GetLocalTime(&now);
    auto stem = std::format("Veyra-AFW_{:04}-{:02}-{:02}_{:02}-{:02}-{:02}",
        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    for (unsigned index = 1; ; ++index) {
        auto name = index == 1 ? stem : std::format("{}_{}", stem, index);
        if (!std::filesystem::exists(dir / (name + "_capture.rdc"), ec))
            return ec ? std::filesystem::path{} : dir / name;
    }
}

static void reportCapture(uint32_t before, bool ended, const std::string& target)
{
    uint32_t length = 0;
    if (ended && api->GetNumCaptures() == before + 1 &&
        api->GetCapture(before, nullptr, &length, nullptr) && length > 1) {
        std::vector<char> filename(length);
        if (api->GetCapture(before, filename.data(), &length, nullptr)) {
            std::error_code ec;
            const auto bytes = std::filesystem::file_size(std::filesystem::u8path(filename.data()), ec);
            if (!ec && bytes > 0) {
                log::info("afw-capture", std::format("saved {} ({} bytes)", filename.data(), bytes));
                return;
            }
        }
    }
    log::error("afw-capture", std::format("no new capture file verified for template {}", target));
}
#endif

void initialize()
{
#if __has_include(<renderdoc_app.h>)
    HMODULE module = GetModuleHandleW(L"renderdoc.dll");
    if (!module) return;
    auto getApi = reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(module, "RENDERDOC_GetAPI"));
    if (!getApi || !getApi(eRENDERDOC_API_Version_1_6_0, reinterpret_cast<void**>(&api))) return;
    api->SetCaptureOptionU32(eRENDERDOC_Option_AllowUnsupportedVendorExtensions, 0x10de);
    api->SetCaptureKeys(nullptr, 0);
#endif
}

void request()
{
#if __has_include(<renderdoc_app.h>)
    if (api) {
        pending.store(true);
        log::info("afw-capture", "armed for next AFW evaluation");
        return;
    }
#endif
    log::info("afw-capture", "Launch Veyra with RenderDoc to enable the AFW capture shortcut");
}

bool takeRequest() { return pending.exchange(false); }

bool capture(gfx::CommandSlotRing& ring, ID3D12GraphicsCommandList* list, const std::function<void()>& evaluate)
{
#if __has_include(<renderdoc_app.h>)
    gfx::ComPtr<ID3D12Device> device;
    gfx::ComPtr<ID3D12Fence> fence;
    if (api && !api->IsFrameCapturing() && SUCCEEDED(list->GetDevice(IID_PPV_ARGS(&device))) &&
        SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
        auto path = captureTemplate().u8string();
        if (path.empty()) {
            log::error("afw-capture", "capture directory unavailable beside Veyra");
            evaluate();
            return true;
        }
        const std::string target(path.begin(), path.end());
        api->SetCaptureFilePathTemplate(target.c_str());
        const auto before = api->GetNumCaptures();
        if (!ring.submitCaptureSegment(list, fence.Get(), 1)) return false;
        api->StartFrameCapture(device.Get(), nullptr);
        const bool active = api->IsFrameCapturing() != 0;
        if (active) api->SetCaptureTitle("Veyra AFW");
        bool ok = ring.resumeCaptureList(list);
        if (ok) {
            evaluate();
            ok = ring.submitCaptureSegment(list, fence.Get(), 2);
        }
        if (active && ok) {
            const bool saved = api->EndFrameCapture(device.Get(), nullptr) != 0;
            reportCapture(before, saved, target);
        } else if (active) {
            api->DiscardFrameCapture(device.Get(), nullptr);
        } else {
            log::error("afw-capture", "RenderDoc could not start a capture for the AFW device");
        }
        return ok && ring.resumeCaptureList(list);
    }
#endif
    log::error("afw-capture", "capture unavailable or already active");
    evaluate();
    return true;
}
}
