// Native ReShade FX host for Veyra. No DXGI swap chain, hooks or overlay.
#include "runtime.hpp"
#include "ini_file.hpp"
#include "dll_log.hpp"
#include "state_block.hpp"
#include "hook_manager.hpp"
#include "d3d12/d3d12_impl_device.hpp"
#include "d3d12/d3d12_impl_command_queue.hpp"
#include "d3d12/d3d12_impl_command_list.hpp"
#include "d3d12/d3d12_impl_type_convert.hpp"
#include <memory>
#include <mutex>

HMODULE g_module_handle = nullptr;
HMODULE g_export_module_handle = nullptr;
std::filesystem::path g_target_executable_path;
std::filesystem::path g_reshade_dll_path, g_reshade_base_path;
bool is_windows7() { return false; }
bool is_uwp_app() { return false; }
// The native backend checks for hooks when calling COM methods. This library
// never installs any: native device/queue/list ownership remains with Veyra.
namespace reshade::hooks {
void ensure_export_module_loaded() { g_export_module_handle = GetModuleHandleW(L"d3d12.dll"); }
bool is_hooked(hook::address) { return false; }
hook::address call(hook::address, hook::address target) { return target; }
}
// ReShade's original state_block.cpp is a no-op on D3D12. Veyra explicitly
// rebinds its own compute state after the runtime dispatch.
namespace reshade::api {
void create_state_block(device*,state_block* out) { *out={0}; }
void destroy_state_block(device*,state_block) {}
void apply_state(command_list*,state_block) {}
void capture_state(command_list*,state_block) {}
}
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_module_handle = module; DisableThreadLibraryCalls(module); }
    return TRUE;
}

namespace {
class Surface final : public reshade::api::api_object_impl<ID3D12Resource*, reshade::api::swapchain> {
public:
    Surface(reshade::api::device* device, ID3D12Resource* texture)
        : api_object_impl(texture), device_(device) {}
    reshade::api::device* get_device() override { return device_; }
    void* get_hwnd() const override { return nullptr; }
    reshade::api::resource get_back_buffer(uint32_t) override { return {reinterpret_cast<uintptr_t>(_orig)}; }
    uint32_t get_back_buffer_count() const override { return 1; }
    uint32_t get_current_back_buffer_index() const override { return 0; }
    bool check_color_space_support(reshade::api::color_space space) const override { return space == get_color_space(); }
    reshade::api::color_space get_color_space() const override { return reshade::api::color_space::srgb_nonlinear; }
private:
    reshade::api::device* device_;
};
struct Host {
    std::unique_ptr<reshade::d3d12::device_impl> device;
    std::unique_ptr<reshade::d3d12::command_queue_impl> queue;
    std::unique_ptr<Surface> surface;
    std::unique_ptr<reshade::runtime> runtime;
    reshade::api::resource_view rtv{};
    ~Host() {
        if (runtime) { runtime->on_reset(); runtime.reset(); }
        if (rtv != 0) device->destroy_resource_view(rtv);
    }
};
}
#define EXPORT extern "C" __declspec(dllexport)
EXPORT void* VeyraReShadeCreate(ID3D12Device* device, ID3D12CommandQueue* queue, ID3D12Resource* texture,
    const wchar_t* config, reshade::api::effect_runtime** api) {
    if (!device || !queue || !texture || !config || !api) return nullptr;
    *api = nullptr;
    static std::once_flag paths;
    std::call_once(paths, [config] {
        wchar_t path[32768]{}; GetModuleFileNameW(g_module_handle, path, 32768);
        g_reshade_dll_path = path; g_reshade_base_path = g_reshade_dll_path.parent_path();
        GetModuleFileNameW(nullptr, path, 32768); g_target_executable_path = path;
        std::error_code ec;
        reshade::log::open_log_file(std::filesystem::path(config).parent_path() / (L"ReShade-" + std::to_wstring(GetCurrentProcessId()) + L".log"), ec);
    });
    auto host = std::make_unique<Host>();
    host->device = std::make_unique<reshade::d3d12::device_impl>(device);
    host->queue = std::make_unique<reshade::d3d12::command_queue_impl>(host->device.get(), queue);
    host->surface = std::make_unique<Surface>(host->device.get(), texture);
    host->runtime = std::make_unique<reshade::runtime>(host->surface.get(), host->queue.get(), config, false);
    if (!host->runtime->on_init()) return nullptr;
    if (!host->device->create_resource_view({reinterpret_cast<uintptr_t>(texture)}, reshade::api::resource_usage::render_target,
        reshade::api::resource_view_desc(reshade::api::format::r16g16b16a16_float), &host->rtv)) return nullptr;
    *api = host->runtime.get();
    return host.release();
}
EXPORT bool VeyraReShadeUpdate(void* context) {
    auto& host = *static_cast<Host*>(context);
    host.runtime->update_offscreen();
    return !host.runtime->is_loading();
}
EXPORT void VeyraReShadeRender(void* context, ID3D12GraphicsCommandList* list) {
    auto& host = *static_cast<Host*>(context);
    reshade::d3d12::command_list_impl commands(host.device.get(), list);
    host.runtime->render_effects(&commands, host.rtv, host.rtv);
}
EXPORT void VeyraReShadeDestroy(void* context) { delete static_cast<Host*>(context); }
