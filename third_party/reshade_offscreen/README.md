# Veyra native ReShade offscreen host

ReShade native D3D12 backend and FX compiler/runtime at the commit in UPSTREAM.json.
No DXGI swapchain, Present, injection hooks, add-ons or overlay are created. A
one-texture `api::swapchain` facade supplies the surface description required by
the native runtime. The effects use upstream ReShade FX sources.

`offscreen.patch` only adapts runtime lifetime to the host:

- advance effect loading and time without on_present/input/screenshot handling;
- accept small offscreen textures instead of the window swapchain size heuristic;
- use D3D12 root constants for the small uniform blocks, preserving parameter
  snapshots when Veyra records multiple frames before GPU completion (56 DWORD limit).

Build in an x64 MSVC developer shell, with CMake, Ninja, Python and SDK fxc on PATH:

```powershell
python prepare.py --upstream <pinned-recursive-reshade-checkout> --output <empty-prepared-source>
cmake -S . -B <runtime-build> -G Ninja -DCMAKE_BUILD_TYPE=Release -DR=<prepared-source> -DD=<checkout>/deps
cmake --build <runtime-build> --target veyra_reshade_runtime --parallel 2
```

The upstream checkout is read-only and its working changes are not archived.
Initialized dependency commit IDs must match UPSTREAM.json. ReShade is MIT; its
dependency licenses remain in the pinned dependency tree. Deploy the DLL next to
Veyra, `third_party/reshade_effects` as `reshade-effects`, and a Windows SDK
redistributable D3Dcompiler_47.dll supporting shader model 5.1. Older DLLs with the
same filename can reject vs_5_1. Optional Veyra CMake VEYRA_RESHADE_RUNTIME copies
the DLL and effects after linking the player.

Veyra calls the effect_runtime API to select techniques and set uniforms. The
host exports only creation, update, render and destruction entry points. The
host uses the existing direct command list/queue and returns the texture in
RENDER_TARGET state. Veyra restores its compute bindings afterwards. Graph
initialization/destruction may wait; per-frame filtering does not read pixels
to the CPU or introduce fence waits.

SDR runs in the effect's expected working space. HDR uses a bounded proxy and
applies the decoded difference to the original linear image, retaining alpha,
negative values and highlight range. This is an HDR adaptation of these SDR
effects, not a claim that their original algorithms support unbounded HDR.

FX source, authors, licenses and SHA256 hashes are in ../reshade_effects. The optional
Clarity effect must be supplied separately.
