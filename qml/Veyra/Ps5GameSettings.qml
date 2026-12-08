import QtQuick
import QtQuick.Layouts

VAccordion {
    objectName: "puredark-ps5-card"
    Layout.fillWidth: true
    glyph: "display"; hue: "#87C4FF"
    title: qsTr("PS5 游戏设置")
    enabledSwitch: false
    open: true
    VRow {
        label: qsTr("PS5 Pro 光追预设")
        hintBelow: true
        hint: veyra.ps5ProPresetStatus || qsTr("等待 Stereo3D ELF 连接")
        VSwitch {
            objectName: "ps5-pro-rt-switch"
            checked: veyra.preferences.ps5ProRtPreset ?? true
            onToggled: checked => veyra.setPreference("ps5ProRtPreset", checked)
        }
    }
    VRow {
        objectName: "ps5-data-mode-row"
        label: qsTr("PS5 数据＋相机模式")
        hintBelow: true
        hint: veyra.ps5DataStatus || qsTr("等待 PS5 连接")
        VSwitch {
            objectName: "ps5-data-mode-switch"
            checked: veyra.ps5DataMode === 1
            onToggled: checked => veyra.setPS5DataMode(checked)
        }
    }
}
