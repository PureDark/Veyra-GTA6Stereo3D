import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
ColumnLayout {
    id: root
    property int hand: 1
    readonly property string side: hand === 0 ? "L" : "R"
    Layout.fillWidth: true
    spacing: 4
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

    Text { text: qsTr("手柄握持校准"); color: Theme.t1; font.pixelSize: Theme.fsSmall }
    VRow {
        label: qsTr("校准手")
        VSelect {
            options: [{id:"0",label:qsTr("左手")},{id:"1",label:qsTr("右手")}]
            value: options[root.hand].label
            onPicked: id => root.hand = Number(id)
        }
    }
    Repeater {
        model: ["X", "Y", "Z"]
        delegate: StereoNumber {
            required property string modelData
            label: qsTr("旋转 ") + modelData
            prefKey: "stereoGrip" + root.side + "Rot" + modelData + "deg"
            fallback: 0; minimum: -180; maximum: 180; suffix: "°"
        }
    }
    Repeater {
        model: ["X", "Y", "Z"]
        delegate: StereoNumber {
            required property string modelData
            label: qsTr("位置 ") + modelData
            prefKey: "stereoGrip" + root.side + "Pos" + modelData + "mm"
            fallback: 0; minimum: -300; maximum: 300; suffix: " mm"
        }
    }
    Text {
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.t2; font.pixelSize: Theme.fsSmall
        text: qsTr("实时生效并自动保存。旋转按手柄局部 X→Y→Z 轴应用；位置使用手柄原始局部轴。先调旋转，再调位置。双击数值可输入，方向键可微调。")
    }
    Button {
        text: qsTr("重置当前手")
        onClicked: {
            for (const axis of ["X", "Y", "Z"]) {
                veyra.setPreference("stereoGrip" + root.side + "Rot" + axis + "deg", 0)
                veyra.setPreference("stereoGrip" + root.side + "Pos" + axis + "mm", 0)
            }
        }
    }
}
