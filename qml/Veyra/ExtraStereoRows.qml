import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
ColumnLayout {
    id: presentationRows
    readonly property int depthModel: Number(veyra.preferences.stereoModel ?? 0)
    readonly property bool metric: depthModel >= 3 && depthModel <= 7
    readonly property int stereoOutput: Number(veyra.preferences.stereoOutput ?? 0)
    readonly property bool nativeDepth: depthModel === 7
    readonly property bool simulatedHmd: veyra.preferences.stereoSimulatedHmd ?? false
    readonly property bool windowCamera: (veyra.preferences.stereoCameraEnabled ?? false) && Number(veyra.preferences.stereoProjection ?? 0) === 1
    readonly property bool sandboxCamera: (veyra.preferences.stereoCameraEnabled ?? false) && Number(veyra.preferences.stereoProjection ?? 0) === 4
    readonly property bool keepFov: Number(veyra.preferences.stereoProjection ?? 0) === 5
    readonly property string visionProfile: Number(veyra.preferences.stereoVisionProtocol ?? 0) === 1 ? "Xpand" : String(veyra.preferences.stereoVisionHz ?? 120)
    component StereoNumber: VRow {
        id: numberRow
        required property string prefKey
        property real fallback: 0
        property real minimum: 0
        property real maximum: 100
        property real valueScale: 1
        property int decimals: 0
        property string suffix: ""
        readonly property real currentValue: Number(veyra.preferences[prefKey] ?? fallback)
        value: (currentValue * valueScale).toFixed(decimals) + suffix
        VSlider {
            implicitWidth: 180
            from: numberRow.minimum; to: numberRow.maximum; stepSize: 1
            value: numberRow.currentValue; valueFromModel: true
            inputScale: numberRow.valueScale; inputDecimals: numberRow.decimals
            defaultValue: numberRow.fallback; resettable: true
            onMoved: value => veyra.setPreference(numberRow.prefKey, Math.round(value))
        }
    }
    Layout.fillWidth: true
    spacing: 0
    VRow {
        label: qsTr("PS5 地址")
        DialogHost.VTextField { implicitWidth: 180; text: String(veyra.preferences.stereoCameraAddress ?? ""); onEdited: text => veyra.setPreference("stereoCameraAddress",text) }
    }
    VRow {
        label: qsTr("PS5 UDP 端口")
        DialogHost.VTextField { implicitWidth: 100; text: String(veyra.preferences.stereoCameraPort ?? 51826); onEdited: text => veyra.setPreference("stereoCameraPort",Number(text)) }
    }
    GripCalibration { visible: veyra.preferences.stereoOpenXr ?? false }
    VRow {
        label: "Stereo3D"
        hintBelow: true
        hint: presentationRows.stereoOutput === 4 ? (veyra.presentationStatus || qsTr("独立全屏输出；Esc 关闭。120 Hz 同步使用 240 Hz 显示模式。")) : qsTr("使用 LeiaSR 时，将播放窗口移到裸眼 3D 显示器。")
        VSelect {
            implicitWidth: 236
            title: qsTr("立体输出")
            options: [{id:"0",label:qsTr("关闭")},{id:"1",label:qsTr("左右分屏 SBS")},{id:"2",label:"LeiaSR"},{id:"3",label:qsTr("上下分屏 OU")},{id:"4",label:"NVIDIA 3D Vision"}]
            value: options[presentationRows.stereoOutput].label
            onPicked: id => veyra.setPreference("stereoOutput", Number(id))
        }
    }
    VRow {
        label: qsTr("显示 HDMI 人物 Mask")
        hintBelow: true
        hint: qsTr("白色为人物及头发，青色为车辆，黑色为背景，紫色棋盘表示没有有效掩码。可在关闭立体输出时查看。")
        VSwitch {
            checked: veyra.preferences.stereoPedMaskPreview ?? false
            onToggled: checked => veyra.setPreference("stereoPedMaskPreview", checked)
        }
    }
    VRow {
        visible: presentationRows.stereoOutput > 0
        label: qsTr("深度来源")
        VSelect {
            implicitWidth: 236; title: qsTr("深度来源")
            options: [{id:"0",label:"ZipDepth"},{id:"1",label:"DA V2"},{id:"2",label:"Video DA"},
                      {id:"3",label:qsTr("DAV2 Metric Small · 室内")},{id:"4",label:qsTr("DAV2 Metric Small · 室外")},
                      {id:"5",label:"Metric Video Depth Anything Small"},{id:"6",label:"Microsoft MoGe-2 Small"},{id:"7",label:"GTA6 HDMI (G6D2)"}]
            value: options[presentationRows.depthModel].label
            onPicked: id => veyra.setPreference("stereoModel", Number(id))
        }
    }
    VRow {
        visible: presentationRows.stereoOutput > 0
        label: qsTr("交换左右眼")
        VSwitch { checked: veyra.preferences.stereoSwapEyes ?? false; onToggled: checked => veyra.setPreference("stereoSwapEyes",checked) }
    }
    ColumnLayout {
        visible: presentationRows.nativeDepth && presentationRows.stereoOutput > 0
        Layout.fillWidth: true; spacing: 0
        VRow {
            label: qsTr("游戏立体重建")
            hintBelow: true
            hint: Number(veyra.preferences.stereoAfwMode ?? 1) === 5 ? qsTr("游戏保持单目渲染；根据深度生成双眼，并利用背景与车辆历史补洞。") : qsTr("通过 UDP 同步游戏相机；仅在帧号与矩阵一致时合成另一眼。连接中断会恢复原相机。")
            VSwitch { checked: veyra.preferences.stereoCameraEnabled ?? false; onToggled: checked => veyra.setPreference("stereoCameraEnabled",checked) }
        }
        VRow {
            objectName: "stereo-simulated-hmd-row"
            label: qsTr("模拟 HMD")
            hintBelow: true
            hint: presentationRows.simulatedHmd ? (veyra.openXrStatus || qsTr("等待播放")) : qsTr("使用虚拟头显姿态与视场角测试 AER／AFW／DIBR，无需连接头显。")
            VSwitch {
                objectName: "stereo-simulated-hmd-enable"
                checked: presentationRows.simulatedHmd
                onToggled: checked => {
                    if (checked) {
                        veyra.setPreference("stereoCameraEnabled", true)
                    }
                    veyra.setPreference("stereoSimulatedHmd", checked)
                }
            }
        }
        ColumnLayout {
            visible: presentationRows.simulatedHmd
            Layout.fillWidth: true; spacing: 0
            VRow {
                objectName: "stereo-simulated-vrik-row"
                label: qsTr("模拟上半身 VRIK")
                hintBelow: true
                hint: qsTr("仅在第一人称接管头、脊柱和双臂。第三人称或过场时暂停；可用下方快捷键手动移动模拟双手。")
                VSwitch {
                    objectName: "stereo-simulated-vrik-enable"
                    checked: veyra.preferences.stereoSimulatedVrik ?? false
                    onToggled: checked => veyra.setPreference("stereoSimulatedVrik", checked)
                }
            }
            VRow {
                objectName: "stereo-simulated-hands-row"
                visible: veyra.preferences.stereoSimulatedVrik ?? false
                label: qsTr("模拟手柄")
                hintBelow: true
                hint: veyra.simulatedHandStatus + "\n" + qsTr("Alt＋左键拖动：左右／上下；Alt＋右键拖动：左右／前后。Alt＋H 切换手，Alt＋R 归位；按住 Shift 精细移动。仅在 Veyra 窗口中生效。")
                RowLayout {
                    VButton { text: qsTr("切换手"); onClicked: veyra.switchSimulatedHand() }
                    VButton { text: qsTr("归位"); onClicked: veyra.resetSimulatedHand() }
                    VButton { text: qsTr("自动摆手"); onClicked: veyra.resumeSimulatedHands() }
                }
            }
            VRow {
                label: qsTr("模拟头显")
                hintBelow: true
                hint: qsTr("对称视锥近似：Quest 3 为 110° × 96°，Pico 4 为 105° × 105°；按横纵 FOV 压入 1080p，平面预览会有拉伸。")
                VSelect {
                    objectName: "stereo-simulated-hmd-profile"
                    implicitWidth: 236; title: qsTr("模拟头显")
                    options: [{id:"0",label:"Quest 3"},{id:"1",label:"Pico 4"}]
                    value: options[Number(veyra.preferences.stereoSimulatedHmdProfile ?? 0)].label
                    onPicked: id => veyra.setPreference("stereoSimulatedHmdProfile", Number(id))
                }
            }
            VRow {
                label: qsTr("头部运动")
                VSelect {
                    objectName: "stereo-simulated-hmd-motion"
                    implicitWidth: 236; title: qsTr("头部运动")
                    options: [{id:"0",label:qsTr("静止")},{id:"1",label:qsTr("平移")},{id:"2",label:qsTr("转头")},{id:"3",label:qsTr("平移＋转头")}]
                    value: options[Number(veyra.preferences.stereoSimulatedHmdMotion ?? 0)].label
                    onPicked: id => veyra.setPreference("stereoSimulatedHmdMotion", Number(id))
                }
            }
            StereoNumber { label: qsTr("模拟瞳距"); prefKey: "stereoPhysicalIpdMm"; fallback: 64; minimum: 0; maximum: 100; suffix: " mm" }
            VRow {
                label: qsTr("重新开始运动")
                Button { text: qsTr("归中"); onClicked: veyra.setPreference("stereoCameraRecenter", (Number(veyra.preferences.stereoCameraRecenter ?? 0)+1)%1000000000) }
            }
        }
        VRow {
            visible: veyra.preferences.stereoCameraEnabled ?? false; label: qsTr("重建模式")
            hintBelow: true; hint: Number(veyra.preferences.stereoAfwMode ?? 1) === 7 ? qsTr("双眼使用同一张原图，不重建深度。") : Number(veyra.preferences.stereoAfwMode ?? 1) === 5 ? qsTr("背景历史排除人物和车辆；车辆预测单独保存。可接 PureDark 双眼帧生成。") : qsTr("组合模式需要已验证的原生运动矢量；未就绪时使用交替眼重投影。")
            VSelect {
                implicitWidth: 236; title: qsTr("重建模式")
                options: [{id:"0",label:qsTr("AER · 交替渲染")},{id:"1",label:qsTr("交替眼重投影")},{id:"2",label:qsTr("前帧重投影")},{id:"3",label:qsTr("组合重投影")},{id:"4",label:qsTr("增强组合重投影")},{id:"5",label:qsTr("单目 DIBR · 背景恢复")},{id:"6",label:qsTr("增强交替眼重投影 · 交替眼优先")},{id:"7",label:qsTr("MONO · 原图双眼")}]
                value: options[Number(veyra.preferences.stereoAfwMode ?? 1)].label
                onPicked: id => veyra.setPreference("stereoAfwMode",Number(id))
            }
        }
        VRow {
            visible: Number(veyra.preferences.stereoAfwMode ?? 1) === 7
            label: qsTr("MONO 感知距离")
            hintBelow: true; hint: qsTr("仅影响头显双眼分离；Veyra 预览保持原始单幅画面。0 表示无穷远。")
            VSelect {
                implicitWidth: 116
                options: [{id:"1500",label:qsTr("1.5 米")},{id:"3000",label:qsTr("3 米")},{id:"0",label:qsTr("无穷远")}]
                value: Number(veyra.preferences.stereoMonoDistanceMm ?? 3000) === 0 ? qsTr("无穷远") : (Number(veyra.preferences.stereoMonoDistanceMm ?? 3000)/1000).toFixed(2) + qsTr(" 米")
                onPicked: id => veyra.setPreference("stereoMonoDistanceMm",Number(id))
            }
            VSlider {
                implicitWidth: 150; from: 0; to: 10000; stepSize: 100
                value: Number(veyra.preferences.stereoMonoDistanceMm ?? 3000); valueFromModel: true
                inputScale: 0.001; inputDecimals: 1; defaultValue: 3000; resettable: true
                onMoved: value => veyra.setPreference("stereoMonoDistanceMm",Math.round(value/100)*100)
            }
        }
        ColumnLayout {
            visible: (veyra.preferences.stereoCameraEnabled ?? false) && Number(veyra.preferences.stereoAfwMode ?? 1) !== 7
            Layout.fillWidth: true; spacing: 0
            VRow {
                label: qsTr("AFW Debug 显示")
                hintBelow: true
                hint: Number(veyra.preferences.stereoAfwMode ?? 1) === 5 ? qsTr("绿色为当前画面，蓝色为背景历史，黄色为车辆预测，红色为空间补洞。") : qsTr("组合重投影显示像素来源着色。Ctrl + 小键盘减号切换运动矢量、遮罩、深度等调试画面；AER 不执行重投影。")
                VSwitch { checked: veyra.preferences.stereoAfwDebug ?? false; onToggled: checked => veyra.setPreference("stereoAfwDebug",checked) }
            }
            VRow {
                visible: Number(veyra.preferences.stereoAfwMode ?? 1) !== 5
                label: qsTr("重投影前清空")
                hintBelow: true; hint: qsTr("清空目标眼；关闭时保留历史像素填补空洞。")
                VSwitch { checked: veyra.preferences.stereoAfwClearBeforeWarp ?? false; onToggled: checked => veyra.setPreference("stereoAfwClearBeforeWarp",checked) }
            }
            VRow {
                visible: Number(veyra.preferences.stereoAfwMode ?? 1) !== 5
                label: qsTr("AFW 4K 边沿对齐")
                hintBelow: true; hint: qsTr("按 4K 颜色轮廓吸附 1080p 深度与运动矢量，减少前景边缘 1~2px 虚线毛刺（可单独开关对比）。")
                VSwitch { checked: veyra.preferences.stereoAfwEdgeSnap ?? false; onToggled: checked => veyra.setPreference("stereoAfwEdgeSnap",checked) }
            }
            VRow {
                visible: Number(veyra.preferences.stereoAfwMode ?? 1) === 4
                label: qsTr("AFW 遮挡背景恢复")
                hintBelow: true
                hint: qsTr("原版组合重投影缺少可靠像素时，使用曾经可见的背景补洞。填充区边缘会与同一表面的重投影颜色渐变衔接。")
                VSwitch { checked: veyra.preferences.stereoAfwHighQuality ?? false; onToggled: checked => veyra.setPreference("stereoAfwHighQuality",checked) }
            }
            StereoNumber {
                visible: Number(veyra.preferences.stereoAfwMode ?? 1) !== 5
                label: qsTr("忽略运动阈值"); prefKey: "stereoAfwIgnoreMotion"
                fallback: 250; minimum: 10; maximum: 10000; valueScale: 0.01; decimals: 2
            }
        }
    }
    ColumnLayout {
        visible: presentationRows.stereoOutput > 0 && presentationRows.nativeDepth && (veyra.preferences.stereoCameraEnabled ?? false) && Number(veyra.preferences.stereoAfwMode ?? 1) === 5
        Layout.fillWidth: true; spacing: 0
        VRow { label: qsTr("L0 背景历史"); VSwitch { checked: veyra.preferences.stereoMonoStatic ?? true; onToggled: checked => veyra.setPreference("stereoMonoStatic",checked) } }
        VRow { enabled: veyra.preferences.stereoMonoStatic ?? true; label: qsTr("L1 深层背景"); VSwitch { checked: veyra.preferences.stereoMonoL1 ?? true; onToggled: checked => veyra.setPreference("stereoMonoL1",checked) } }
        VRow { label: qsTr("车辆短时外推"); VSwitch { checked: veyra.preferences.stereoMonoVehicles ?? true; onToggled: checked => veyra.setPreference("stereoMonoVehicles",checked) } }
        VRow {
            label: qsTr("记录空洞测量"); hintBelow: true
            hint: qsTr("按人物、车辆、静态和未知边界记录空洞宽度及各层填补量；测量会增加 GPU 开销。")
            VSwitch { checked: veyra.preferences.stereoMonoMeasure ?? false; onToggled: checked => veyra.setPreference("stereoMonoMeasure",checked) }
        }
    }
    ColumnLayout {
        visible: presentationRows.stereoOutput > 0 && presentationRows.metric && !presentationRows.simulatedHmd
        Layout.fillWidth: true; spacing: 0
        VRow {
            label: qsTr("投影预设")
            hintBelow: true
            hint: qsTr("Keep FOV 按输入的画面 FOV、屏幕宽度和观看距离计算眼距与会聚。")
            VSelect {
                implicitWidth: 236; title: qsTr("投影预设")
                options: (veyra.preferences.stereoCameraEnabled ?? false) ?
                    [{id:"0",label:qsTr("手动参数")},{id:"1",label:qsTr("Keep FOV · 参考深度在屏幕")},{id:"2",label:qsTr("Keep FOV · 保持局部比例")},{id:"3",label:qsTr("物理窗口")},{id:"4",label:"Sandbox"}] :
                    [{id:"0",label:qsTr("手动参数")},{id:"1",label:qsTr("Keep FOV · 参考深度在屏幕")},{id:"2",label:qsTr("Keep FOV · 保持局部比例")}]
                value: options[(veyra.preferences.stereoCameraEnabled ?? false) && Number(veyra.preferences.stereoProjection ?? 0) === 1 ? 3 : presentationRows.sandboxCamera ? 4 : presentationRows.keepFov ? 1 + Number(veyra.preferences.stereoKeepFovConstraint ?? 0) : 0].label
                onPicked: id => { veyra.setPreference("stereoKeepFovConstraint",id === "2" ? 1 : 0); veyra.setPreference("stereoProjection",id === "0" ? 0 : id === "3" ? 1 : id === "4" ? 4 : 5) }
            }
        }
        VRow {
            label: qsTr("画面水平 FOV")
            hint: presentationRows.nativeDepth ? qsTr("优先使用 HDMI 同帧相机矩阵；矩阵无效时使用以下手动参数。") : ""
            hintBelow: true
            RowLayout {
                VSwitch { visible: presentationRows.depthModel === 6 && !presentationRows.keepFov; checked: veyra.preferences.stereoAutoFov ?? true; onToggled: checked => veyra.setPreference("stereoAutoFov",checked) }
                DialogHost.VTextField {
                    enabled: presentationRows.keepFov || presentationRows.depthModel !== 6 || !(veyra.preferences.stereoAutoFov ?? true)
                    implicitWidth: 90; text: String(veyra.preferences.stereoFov ?? 90)
                    onEdited: text => veyra.setPreference("stereoFov",Math.round(Number(text)))
                }
            }
        }
        StereoNumber { visible: veyra.preferences.stereoCameraEnabled ?? false; label: qsTr("水平 FOV 偏移"); prefKey: "stereoCameraFovOffset"; fallback: 0; minimum: -45; maximum: 45; suffix: "°" }
        StereoNumber { visible: (veyra.preferences.stereoCameraEnabled ?? false) && Number(veyra.preferences.stereoProjection ?? 0) === 1; label: qsTr("世界比例"); prefKey: "stereoWorldScale"; fallback: 100; minimum: 10; maximum: 100; suffix: "%" }
        StereoNumber { visible: presentationRows.sandboxCamera; label: qsTr("相机比例"); prefKey: "stereoCameraScale"; fallback: 100; minimum: 10; maximum: 1000; valueScale: 0.01; decimals: 2; suffix: " ×" }
        StereoNumber { visible: presentationRows.windowCamera || presentationRows.sandboxCamera; label: qsTr("相机距离偏移"); prefKey: "stereoCameraDistanceMm"; fallback: 0; minimum: -10000; maximum: 10000; valueScale: 0.001; decimals: 3; suffix: " m" }
        ColumnLayout {
            visible: (veyra.preferences.stereoCameraEnabled ?? false) && presentationRows.nativeDepth && presentationRows.stereoOutput === 2
            Layout.fillWidth: true; spacing: 0
            VRow { label: Number(veyra.preferences.stereoAfwMode ?? 1) === 5 ? qsTr("PC 端头部跟随") : qsTr("头部跟随"); VSwitch { checked: veyra.preferences.stereoHeadFollow ?? false; onToggled: checked => veyra.setPreference("stereoHeadFollow",checked) } }
            StereoNumber { visible: veyra.preferences.stereoHeadFollow ?? false; label: qsTr("跟随幅度"); prefKey: "stereoHeadGain"; fallback: 100; minimum: 0; maximum: 200; suffix: "%" }
            StereoNumber { visible: veyra.preferences.stereoHeadFollow ?? false; label: qsTr("移动范围"); prefKey: "stereoHeadLimitMm"; fallback: 150; minimum: 0; maximum: 200; suffix: " mm" }
            StereoNumber { visible: veyra.preferences.stereoHeadFollow ?? false; label: qsTr("平滑程度"); prefKey: "stereoHeadSmoothing"; fallback: 30; minimum: 0; maximum: 98; suffix: "%" }
            VRow { visible: veyra.preferences.stereoHeadFollow ?? false; label: qsTr("头部归中"); Button { text: qsTr("归中"); onClicked: veyra.setPreference("stereoCameraRecenter", (Number(veyra.preferences.stereoCameraRecenter ?? 0)+1)%1000000000) } }
        }
        StereoNumber { visible: !presentationRows.keepFov && !presentationRows.windowCamera && !presentationRows.sandboxCamera; label: qsTr("虚拟眼距"); prefKey: "stereoEyeSeparationMm"; fallback: 64; maximum: 800; suffix: " mm" }
        StereoNumber { visible: !presentationRows.keepFov && !presentationRows.windowCamera && !presentationRows.sandboxCamera; label: qsTr("会聚距离"); prefKey: "stereoConvergenceMm"; fallback: 3000; minimum: 100; maximum: 20000; valueScale: 0.001; decimals: 3; suffix: " m" }
        StereoNumber { visible: presentationRows.keepFov; label: qsTr("参考深度"); prefKey: "stereoReferenceDepthMm"; fallback: 3000; minimum: 100; maximum: 20000; valueScale: 0.001; decimals: 3; suffix: " m" }
        StereoNumber { visible: presentationRows.keepFov && Number(veyra.preferences.stereoKeepFovConstraint ?? 0) === 1; label: qsTr("参考比例"); prefKey: "stereoReferenceScale"; fallback: 100; minimum: 10; maximum: 100; valueScale: 0.01; decimals: 2; suffix: " ×" }
        StereoNumber { visible: presentationRows.keepFov || presentationRows.windowCamera || presentationRows.sandboxCamera; label: qsTr("全屏画面物理宽度"); prefKey: "stereoScreenWidthMm"; fallback: 600; minimum: 100; maximum: 3000; suffix: " mm" }
        StereoNumber { visible: presentationRows.keepFov || presentationRows.windowCamera || presentationRows.sandboxCamera; label: qsTr("观看距离"); prefKey: "stereoViewingDistanceMm"; fallback: 600; minimum: 100; maximum: 2500; suffix: " mm" }
        StereoNumber { visible: presentationRows.keepFov || presentationRows.windowCamera || presentationRows.sandboxCamera; label: qsTr("实际瞳距"); prefKey: "stereoPhysicalIpdMm"; fallback: 64; minimum: 0; maximum: 100; suffix: " mm" }
        VRow {
            visible: presentationRows.nativeDepth; label: qsTr("近裁剪面")
            hint: qsTr("单位：米。默认 0.1 仅为校准起点，需与游戏投影一致。")
            DialogHost.VTextField { implicitWidth: 100; text: String(Number(veyra.preferences.stereoNativeNearUm ?? 100000)/1000000); onEdited: text => veyra.setPreference("stereoNativeNearUm",Math.round(Number(text)*1000000)) }
        }
        VRow {
            visible: presentationRows.nativeDepth; label: qsTr("远裁剪面")
            hint: qsTr("单位：米；0 表示无限远。")
            DialogHost.VTextField { implicitWidth: 100; text: String(Number(veyra.preferences.stereoNativeFarMm ?? 0)/1000); onEdited: text => veyra.setPreference("stereoNativeFarMm",Math.round(Number(text)*1000)) }
        }
        VRow {
            visible: presentationRows.nativeDepth; label: "Reversed Z"
            VSwitch { checked: veyra.preferences.stereoNativeReversed ?? true; onToggled: checked => veyra.setPreference("stereoNativeReversed",checked) }
        }
    }
    StereoNumber { visible: presentationRows.stereoOutput > 0 && !presentationRows.metric; label: qsTr("相对视差强度"); prefKey: "stereoStrength"; fallback: 20; maximum: 40; valueScale: 0.1; decimals: 1; suffix: "%" }
    StereoNumber { visible: presentationRows.stereoOutput > 0 && !presentationRows.metric; label: qsTr("相对会聚位置"); prefKey: "stereoConvergence"; fallback: 50; maximum: 100; suffix: "%" }
    ColumnLayout {
        visible: presentationRows.stereoOutput === 4
        Layout.fillWidth: true; spacing: 0
        VRow {
            label: qsTr("眼镜协议")
            VSelect {
                implicitWidth: 236; title: qsTr("眼镜协议")
                options: [{id:"0",label:"NVIDIA 3D Vision"},{id:"1",label:"XPAND (Panasonic IR)"}]
                value: options[Number(veyra.preferences.stereoVisionProtocol ?? 0)].label
                onPicked: id => veyra.setPreference("stereoVisionProtocol",Number(id))
            }
        }
        VRow {
            visible: Number(veyra.preferences.stereoVisionProtocol ?? 0) === 0
            label: qsTr("同步频率预设")
            hintBelow: true
            hint: qsTr("每档分别保存曝光、偏移和发射器眼序。240 Hz 启动先以 200 / 220 Hz 各唤醒 1 秒。Esc 关闭输出窗口并恢复原显示模式。")
            VSeg {
                options: [{id:"120",label:"120 Hz"},{id:"180",label:"180 Hz"},{id:"200",label:"200 Hz"},{id:"240",label:"240 Hz"}]
                current: String(veyra.preferences.stereoVisionHz ?? 120)
                onPicked: id => veyra.setPreference("stereoVisionHz",Number(id))
            }
        }
        VRow {
            visible: presentationRows.visionProfile === "120"
            label: qsTr("插入黑帧")
            hint: qsTr("240 Hz 显示：左、黑、右、黑；关闭为左、左、右、右。")
            VSwitch { checked: veyra.preferences.stereoVisionBlack ?? true; onToggled: checked => veyra.setPreference("stereoVisionBlack",checked) }
        }
        StereoNumber { label: qsTr("快门曝光"); prefKey: "stereoVisionExposure"+presentationRows.visionProfile; fallback: 3000; minimum: 500; maximum: 7000; suffix: " µs" }
        StereoNumber { label: qsTr("同步偏移"); prefKey: "stereoVisionOffset"+presentationRows.visionProfile; fallback: presentationRows.visionProfile === "120" ? 4500 : presentationRows.visionProfile === "Xpand" ? 0 : -800; minimum: -8000; maximum: 8000; suffix: " µs" }
        VRow {
            label: qsTr("交换发射器同步")
            VSwitch { checked: veyra.preferences["stereoVisionSwap"+presentationRows.visionProfile] ?? true; onToggled: checked => veyra.setPreference("stereoVisionSwap"+presentationRows.visionProfile,checked) }
        }
        VRow {
            label: qsTr("显示输入／立体帧率")
            VSwitch { checked: veyra.preferences.stereoVisionRates ?? true; onToggled: checked => veyra.setPreference("stereoVisionRates",checked) }
        }
    }
}
