# GTA VI Stereo3D 使用与构建

本分支将 PS5 端的 `GTA6-Stereo3D.elf` 与 Windows 端的 Veyra 配对。PS5 通过 HDMI 向采集卡发送游戏画面、深度和运动数据。Veyra 通过局域网向 PS5 发送模式、相机和头显姿态等控制信息。本文对应 **PPSA38500，游戏版本 01.002.001**。

## 第一次使用

1. 将 PS5 的 HDMI 输出接入 Windows PC 的 4K 采集卡，PS5 和 PC 接入同一局域网。先完全退出 GTA VI。PS5 需要已有可运行自制 ELF 的环境，以及运行中的兼容 ps5debug 服务。
2. 用现有的 Payload Manager 启动匹配的 `GTA6-Stereo3D.elf`。已有 `gta6-stereo3d` 本地槽位的用户可以更新该槽里的同名文件，再重新启动载入器。保持 ELF 运行，让它等待下一次游戏启动。
3. 在 PC 上启动本分支的 `veyra_qml_ui.exe`。进入专业模式的 **PureDark** 页，输入 **PS5 地址**，UDP 端口默认 **51826**。在「PS5 游戏设置」里选择画质预设。基础版 PS5 首次使用建议关闭「PS5 Pro 光追预设」，等状态显示 PS5 已保存，再启动 GTA VI。之后改这个预设也需要完全退出并重新启动游戏。
4. 在 Veyra 选择采集卡作为视频源，保留 3840×2160 原始尺寸。P010 路径使用两次 HDMI 刷新传一组画面和数据。使用原生 RGB24/BGR24 单刷新路径时，PS5 关闭 HDR，输出 4K SDR RGB，采集链需保留 RGB 字节并关闭中间缩放。先用 P010 建立可用的采集链，再试采集卡支持的 RGB 模式。
5. 在 **PureDark** 页开启「PS5 数据＋相机模式」。要先确认立体效果，在「立体输出」选「左右分屏 SBS」，「深度来源」选 **GTA6 HDMI (G6D2)**。轮廓的远近关系反了，可以开启「交换左右眼」。使用头显时先启动对应的 OpenXR runtime，再启用 Veyra 的头显输出。AFW 和立体插帧分别需要匹配的插件 DLL。

载入器的运行日志位于 `/data/gta6-render-debug/temporal.log`。如果界面一直等待 PS5，先检查 ELF、PS5 地址和 UDP 端口。如果控制状态已连通但无原生深度，检查数据模式、采集尺寸及像素格式。基础机开启 Pro 画质后若在加载期间退出，可在游戏关闭时关闭该选项，等保存后重启游戏。

**验证范围**　当前 ELF 含基础机 Pro 预设的 heap 2 扩容改动。此前实机曾在基础预设下进入游戏，旧版 Pro 预设曾在加载时退出。本次已从此目录重建并逐字节核对最新 ELF，扩容后的 Pro 档画面与帧率仍待实机验证。

## Windows 播放器

在仓库根目录构建 Veyra。以下是 PowerShell 示例，需要 Visual Studio 2022 x64 开发环境、x86 和 x64 C++ 工具、带 DXC 的 Windows SDK、CMake、Ninja 及 Qt 6 的 MSVC x64 套件。将 `C:/deps` 下的示例路径替换成本机依赖位置。含中文的 SDK 路径在某些 MSVC/Ninja 组合下会使链接器误读响应文件；使用纯英文依赖路径即可避开。

```powershell
cmake --preset x64-release `
  -DCMAKE_PREFIX_PATH=C:/deps/Qt/6.9.3/msvc2022_64 `
  -DVEYRA_FFMPEG_ROOT=C:/deps/ffmpeg `
  -DVEYRA_ENABLE_LIBDOVI=OFF `
  -DVEYRA_NVENC_HEADERS_ROOT=C:/deps/nv-codec-headers `
  -DVEYRA_DLSS_SDK_ROOT=C:/deps/DLSS-310.7 `
  -DVEYRA_ENABLE_EXPERIMENTAL_DLSSNR=ON `
  -DVEYRA_AFW_ROOT=C:/deps/PDAFWPlugin `
  -DVEYRA_AFW_GLM=C:/deps/glm/include `
  -DVEYRA_PD_FG_ROOT=C:/deps/PDFrameGenVR
cmake --build --preset x64-release --target veyra_qml_ui --parallel 2
```

- FFmpeg 需要 `include`、`lib`、`bin` 及本配置启用的滤镜库。示例关闭用于 Dolby Vision 媒体的 libdovi。需要此功能时启用 `VEYRA_ENABLE_LIBDOVI`，并将 `VEYRA_LIBDOVI_ROOT` 指向带头文件、导入库及 DLL 的安装目录。NVENC 头文件使用 n13.0.19.0。AFW 根目录需含 `src/PDAFWPlugin.h`，帧生成根目录需含 `include/PDFrameGenVR_NGX.h` 和同套 ABI 头文件。两者是独立项目，需自行提供与运行时匹配的开发文件。
- 编译 OpenXR 输出时，安装 OpenXR SDK 和 loader。若 CMake 未找到它们，显式传入 `VEYRA_OPENXR_INCLUDE` 和 `VEYRA_OPENXR_IMPORT`。LeiaSR 需要另设 `VEYRA_SRLIB_ROOT`。实验性 DLSS NR 通过 `VEYRA_ENABLE_EXPERIMENTAL_DLSSNR=ON` 启用，并使用对应的 NGX SDK 和运行库。
- 将同版本 Qt、FFmpeg 和所用功能的运行库放在播放器可加载的位置。可在 Qt 环境执行下列命令部署 Qt，再将 FFmpeg 的 DLL 放在 EXE 旁。使用 AFW 时将 `PDAFWPlugin.dll` 放在 EXE 旁，立体插帧使用 `PDFrameGenVR.dll`。OpenXR 还需要可加载的 `openxr_loader.dll`。

```powershell
windeployqt --qmldir qml out/build/x64-release/veyra_qml_ui.exe
./out/build/x64-release/veyra_qml_ui.exe --data-dir ./out/stereo-profile
```

## PS5 ELF

本目录包含载入器、原生渲染模块、着色器、几何查询、相机与 VRIK 源码。构建脚本重新编译并链接这些组件。Windows 参考构建使用 **LLVM 17.0.3**（含 AMDGPU 后端、LLD、llvm-nm、llvm-objcopy、llvm-readobj）、Python 3 和已安装的 [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk)。

将下列匹配游戏版本的本地输入放在同一目录。表内着色器长度为构建所用的有效前缀。构建脚本校验着色器前缀以及各处代码签名。

| 本地文件 | 用途 |
| --- | --- |
| `ps5-code-400000.bin` | 从虚拟地址 `0x400000` 起的游戏代码段，用于读取版本签名 |
| `shader-106cc24a00.bin` / `shader-106c684c00.bin` | HDR / SDR 场景着色器，分别取 `0x234` / `0x288` 字节 |
| `shader-1059c4e000.bin` / `shader-1059c5a600.bin` | HDR / SDR 界面着色器，分别取 `0x400` / `0x90` 字节 |
| `shader-1059c4d200.bin` | 最终 HDR 输出着色器，取 `0x638` 字节 |

在仓库根目录执行以下命令。SDK 根目录需含 `ldscripts`、`target/include` 和 `target/lib`。

```powershell
python GTA6Stereo3D/build.py --sdk C:/deps/ps5-payload-sdk --llvm "C:/Program Files/LLVM/bin" --inputs C:/local/gta6-inputs --verify-reference
```

输出为 `GTA6Stereo3D/out/GTA6-Stereo3D.elf`。脚本同时运行安装器和帧时间测试。`--verify-reference` 检查本版本的原生目标文件和最终 ELF，最终 SHA-256 为 `6c420c508daa8a36c966b9d0cb498aeeecd58abf95b2f712ec88b896dccf1823`。修改代码或使用不同编译器时可省略此参数。
