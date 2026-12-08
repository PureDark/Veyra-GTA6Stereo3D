# 实时单目视频转立体

在专业模式的「显示 → 立体输出」中选择「左右分屏」或「LeiaSR」。默认关闭，深度模型默认 ZipDepth Base。视差强度按单眼全宽计，屏幕平面控制零视差的位置。

处理顺序为 **SR / NR 和残差合成 → 实际帧的深度推理与双眼重投影 → SBS 帧生成 → 显示**。真实帧在增强图的工作分辨率上生成半宽 SBS，直接写入补帧后端的输入纹理。左右眼各占原帧的一半宽度，补帧的像素总数与单目相同。启用外部光流的图内补帧后端使用对应眼的运动向量，包含前后真实帧的视差变化。遮挡空洞及切镜处使用零引导。以 30 FPS 输入做 2× 补帧时，每秒约执行 30 次深度估计。开启、关闭或切换模型时会重置补帧历史。

SBS 模式直接显示这对眼图。LeiaSR 从同一张真实或生成的 SBS 中取出左右眼，再对当前窗口交织。窗口缩放不重建深度模型。实时录制及虚拟摄像机若读取该播放图的处理结果，取得的也是交织前的 SBS。独立导出图默认沿用自己的配置。XeSS 交换链补帧暂不与立体输出组合。

连续画面用颜色引导深度上采样并扩展前景轮廓，双眼按亚像素覆盖率合成。

按住默认对比键 V 可查看平面原画，松开恢复原来的显示模式。左右分屏在按住时显示一张全宽原画，LeiaSR 保持交织器开启，左右眼使用同一张原图。仅在原图参考帧就绪后切换。按住看原画期间只呈现有输入原图的真实帧。

## 模型

把使用的模型文件放到播放器旁的 `runtime/models/stereo/`。模型与 SDK 独立于源码仓库；播放器运行时只需要 ONNX 文件和 Windows ML。下表列出推理尺寸。重投影在增强图分辨率上计算，之后按各眼覆盖率打包。

| 选项 | 文件 | 模型输入 | 官方源码版本 |
|---|---|---|---|
| ZipDepth | `zipdepth.onnx` | 384 × 224，RGB 单帧 | [ZipDepth Base，MIT](https://github.com/fabiotosi92/ZipDepth/tree/91f3fd21e131641f51e8d35736d1958350180e3a) |
| DA V2 | `dav2-small.onnx` | 392 × 224，RGB 单帧 | [Depth Anything V2 Small，Apache-2.0](https://github.com/DepthAnything/Depth-Anything-V2/tree/a561b849ebae10a6f5ef49e26c83cbbcd36c71bf) |
| Video DA | `vda-small.onnx` | 392 × 224，前一帧和当前帧 | [Video Depth Anything Small，Apache-2.0](https://github.com/DepthAnything/Video-Depth-Anything/tree/4f5ae23172ba60fd7bc11ef671cca678842c7072) |
| DAV2 Metric Small · 室内 | `dav2-metric-indoor.onnx` | 392 × 224，单帧 | [Hypersim，20 m](https://huggingface.co/depth-anything/Depth-Anything-V2-Metric-Hypersim-Small) |
| DAV2 Metric Small · 室外 | `dav2-metric-outdoor.onnx` | 392 × 224，单帧 | [Virtual KITTI 2，80 m](https://huggingface.co/depth-anything/Depth-Anything-V2-Metric-VKITTI-Small) |
| Metric Video Depth Anything Small | `vda-metric-small.onnx` | 392 × 224，前一帧和当前帧 | [官方米制权重](https://huggingface.co/depth-anything/Metric-Video-Depth-Anything-Small) |
| Microsoft MoGe-2 Small | `moge-2-small.onnx` | 392 × 224，单帧，448 tokens | [官方 ViT-S Normal ONNX](https://huggingface.co/Ruicheng/moge-2-vits-normal-onnx) |

四个米制选项各自只运行一个网络。MoGe-2 的「游戏水平 FOV」默认自动；GPU 从有效点图同时估计水平视场角和光轴平移，连续帧平滑焦距变化，切镜时重置。深度变化不足时沿用最近估计，起播或切镜时缺少可靠估计则使用 90°。已知游戏水平 FOV 时选择「手动」并输入 30°–150°，切回自动后保留手动值。其他米制模型使用手动 FOV，初值为 90°。默认虚拟眼距为 64 mm，零视差面为 3 m。单眼全宽坐标中的两眼总视差为 `fx × B × (1/Z − 1/Z₀)`；半宽 SBS 存储时横向像素数减半。近于 0.5 m 的深度按 0.5 m 处理，最大单眼偏移为 48 个全宽像素。使用固定逆深度范围，物体的视差不随其他物体进出画面而重新归一化。单目预测的米数可能与游戏引擎距离不同。

MoGe-2 提供点图、尺度、法线和有效区域。GPU 用有效点的 XYZ 和水平 FOV 拟合相机光轴上的平移，再用校正后的 Z 投影；有效区域之外按远背景处理。空间滤波对法线方向相近的邻点赋予更高权重，并区分有效面与背景。[官方 ONNX 接口](https://github.com/microsoft/MoGe/blob/main/docs/onnx.md)

两种 Video DA 均使用官方 Small 时序网络的双帧窗口，只输出当前帧深度。起播和切镜用当前帧初始化历史。这个版本的推理开销与时间一致性应按双帧窗口测量，官方 32 帧离线及 KV 缓存流式模型的测速不适用于此双帧实现。

在独立 Python 环境安装 PyTorch 2.8、torchvision 0.23、onnx、onnxruntime、opencv-python-headless、einops、easydict、matplotlib 和 tqdm。可选装 onnxsim 精简 ZipDepth 导出图。MoGe-2 专用导出需要 onnxsim。下载各官方仓库和对应权重，执行：

```powershell
python scripts/stereo/export_depth.py zipdepth --repo ../ZipDepth --weights ../ZipDepth/checkpoints/zipdepth_base.pth --output-dir runtime/models/stereo
python scripts/stereo/export_depth.py dav2-small --repo ../Depth-Anything-V2 --weights ../depth_anything_v2_vits.pth --output-dir runtime/models/stereo
python scripts/stereo/export_depth.py vda-small --repo ../Video-Depth-Anything --weights ../video_depth_anything_vits.pth --output-dir runtime/models/stereo
python scripts/stereo/export_depth.py dav2-metric-indoor --repo ../Depth-Anything-V2 --weights ../depth_anything_v2_metric_hypersim_vits.pth --output-dir runtime/models/stereo
python scripts/stereo/export_depth.py dav2-metric-outdoor --repo ../Depth-Anything-V2 --weights ../depth_anything_v2_metric_vkitti_vits.pth --output-dir runtime/models/stereo
python scripts/stereo/export_depth.py vda-metric-small --repo ../Video-Depth-Anything --weights ../metric_video_depth_anything_vits.pth --output-dir runtime/models/stereo
python scripts/stereo/export_moge.py ../moge-2-vits-normal-onnx/model.onnx runtime/models/stereo
```

## 构建与检查

构建 Windows 播放器时，`-DVEYRA_SRLIB_ROOT=<PBZStereo3D/third_party/SR-lib>` 启用 LeiaSR。外部目录需包含 DX12 的 `SR.hpp`、`SR.cpp` 和配套 SDK。运行 LeiaSR 需要目标机器安装 SR Runtime。SBS 可独立构建。缺少模型或初始化失败时播放器显示原画，原因记录于日志的 `depth-stereo` 项。

构建 `veyra_depth_stereo_tests` 后，执行 `veyra_depth_stereo_tests.exe <模型目录> <0..6>`。它在 D3D12 上跑真实模型，用 GPU 回读检查零视差的两眼相同和开启后的像素位移；回读仅用于测试。

可运行 `python tests/integration/metric_stereo_planes.py <GPU测试程序> <临时目录>` 验证米制视差。它构造 1、3、12 米三个平面，分别通过米制 Z 和带 0.7 米光轴偏移、无效点的 MoGe 点图输入。两条路径在 640 × 360 SBS、90° FOV、128 mm 眼距、3 m 零视差面下测得 +14、0、−6 个压缩后像素，与理论值误差均小于 1 个像素。

在具备 NR 和 DLSS 运行时的 NVIDIA 机器上，另可运行 `veyra_stereo_fg_tests.exe`。它使用播放包的着色器、模型及运行时，在呈现器之前读回真实帧和生成帧，逐眼测量移动物体的位置。测试还会在运行中关闭并重新开启立体输出，检查补帧历史边界。

Odyssey 3D Hub 1.6.1 安装目录中的三份 `.onnx.bin` 是三星封装的模型。当前检查到的转换封装只导出 Start、Stop、GetFPS，未确认可将应用自己的纹理送入 MDE 并取回深度的接口。


自动 FOV 的 GPU 回归还使用已知水平视场角为 70°、110° 的三平面点图，两组回读的视差与各自相机的理论值均相差不到一个半宽 SBS 像素。单平面样本分别检查了无历史时的 90° 回退和 70° 手动覆盖。

## 米制模型验证（2026-11-19）

RTX 5090、392 × 224 推理、640 × 360 合成运动轮廓、128 mm 眼距。四个新选项均通过零视差、非零视差、平面对比、切镜和移动轮廓 GPU 回读检查。跳过前五帧后的 45 帧内，从输入准备到 SBS 合成及读回的中位耗时分别为室内 3.40 ms、室外 3.50 ms、视频 5.37 ms、MoGe-2 5.80 ms。MoGe-2 专用 ONNX 与官方动态图在同一张自然画面、448 tokens 下的七通道平均绝对误差为 0.0000051。

使用播放器文件入口播放同一段 4K30 素材，启用 NR、MoGe-2 和 DLSS 2×。最终版本中 H.264 的 SBS 和 LeiaSR 两组均约每秒推理 30 次，每个约一秒的 DXGI 采样窗口记录 60–61 次提交。此前在调整轮廓支持范围前，同段 MJPEG 的两种输出约每秒提交 45–48 次，日志记录部分生成帧过期。以上均为文件播放，未测采集端到面板的显示时延。

## NR 后、补帧前的 GPU 验证（2026-11-19）

在 RTX 5090 上输入 32 张 960 × 540 真实帧。开启 NR、ZipDepth、光流及 DLSS 2× 后，NR 与深度推理次数均为 32。跳过预热后检查了 28 张生成帧，在两个半幅里都找到了移动的前景。其中心离相邻真实帧运动中点的平均误差为 0.15625 个 SBS 像素，平均双眼视差为 4.85714 像素。测试启用 D3D12 调试层，同时检查切换布局后的首帧不会混用单目和 SBS 历史。

同机用便携播放器播放 3840 × 2160、30 FPS 文件，增强图也为 3840 × 2160。同时启用 NR、ZipDepth、DLSS 2× 和 LeiaSR。深度计数从 120 增至 240 用时约 4 秒，正常播放阶段约每秒提交 60 帧。按住 V 时切回真实帧频率，松开后恢复补帧呈现，暂停时也能切换。此项测量来自软件提交计数，未测 HDMI 输入到面板扫描的端到端延迟。

## 最初的呈现端实现验证（2026-11-19）

本机 RTX 5090、Windows x64、MSVC 2022、Qt 6.9.3 和 PBZStereo3D 的 SR-lib 1.34.10。独立开发构建使用已安装 2.1.9 版本的 FFmpeg DLL，配套头文件取自项目发布的 FFmpeg 9.0.1 对应源码。本机测试包未启用 libdovi、PS5、Moonlight、Xbox 等可选模块。

- 构建目标 `veyra_qml_ui` 和 `veyra_depth_stereo_tests` 通过。独立测试包的 96 个 DXIL、播放器 EXE 和三个 ONNX 已与构建或导出结果核对。
- GPU 像素测试使用 640 × 360 合成画面。三个模型在零视差时左右眼均无差异。强度 4% 时，左右半图的 115,200 对像素中，ZipDepth、DA V2、Video DA 分别有 87,655、90,468、90,414 对不同。
- 通过播放器正常文件入口打开仓库附带的 1080p 视频，ZipDepth 的两种输出均有持续呈现记录。最终构建用 DA V2 + SBS、Video DA + LeiaSR 复测，窗口缩放后继续呈现，两个进程均正常退出。HDMI 采集端到端延迟和面板实际分眼效果仍需实机观察。
