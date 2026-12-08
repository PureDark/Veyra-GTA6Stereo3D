# 锐化与原生 ReShade 离屏运行时

画质 → 锐化是独立卡片，默认关闭。支持 AMD CAS、NVIDIA NIS、
LumaSharpen、AdaptiveSharpen、Clarity；使用原始 ReShade .fx，不显示 ReShade 菜单。
列表模式可选 NR 前（默认）/NR 后；无 NR 时也执行。节点模式按连接顺序执行。
每种算法参数独立保存，重置本页会关闭并恢复默认值。

源代码：SharpenSettings、SharpenPass、SharpenEditor.qml。
原生运行时构建方法及补丁见 third_party/reshade_offscreen/README.md。
参数归入效果链与预设；需要时写入预设 v23、会话 v18，旧文件仍可读取。
导出 worker 的共享设置协议升级为 v16，主程序与 worker 使用同一个 exe。

Clarity 由使用者按上游许可单独取得，放到播放器旁的 `reshade-effects/Clarity.fx`。对应版本与校验值见 [UPSTREAM.json](../third_party/reshade_effects/UPSTREAM.json)。
