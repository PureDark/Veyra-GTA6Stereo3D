import QtQuick
import QtQuick.Layouts

ColumnLayout {
    id: editor
    required property var params
    property bool showPosition: true
    signal edited(string key, double amount)
    spacing: 6
    VRow {
        label: qsTr("算法")
        VSelect {
            objectName: "sharpen-method"
            options: [{id:"0",label:"AMD CAS"},{id:"1",label:"NVIDIA NIS"},
                {id:"2",label:"LumaSharpen"},{id:"3",label:"AdaptiveSharpen"},{id:"4",label:"Clarity"}]
            value: options[editor.params.method ?? 0].label
            onPicked: id => editor.edited("method",Number(id))
        }
    }
    VRow {
        visible: editor.showPosition
        label: qsTr("执行位置")
        VSeg {
            objectName: "sharpen-position"
            options: [{id:"0",label:qsTr("NR 前")},{id:"1",label:qsTr("NR 后")}]
            current: String(editor.params.position ?? 0)
            onPicked: id => editor.edited("position",Number(id))
        }
    }
    Text {
        Layout.fillWidth: true
        text: editor.showPosition ? qsTr("NR 前：先锐化再重建。NR 后：锐化重建结果。未开启 NR 时仍可使用。") : qsTr("按节点连接顺序执行。")
        color: Theme.t3; font.family: Theme.fontUi; font.pixelSize: 11; wrapMode: Text.WordWrap
    }
    Repeater {
        model: editor.params.parameters ?? []
        delegate: VRow {
            id: row
            required property var modelData
            label: modelData.label
            value: Number(modelData.value).toFixed(modelData.integral?0:3)
            VSlider {
                objectName: "sharpen-" + row.modelData.key
                implicitWidth: 140
                valueFromModel: true
                from: row.modelData.minimum; to: row.modelData.maximum
                value: row.modelData.value
                resettable: true; defaultValue: row.modelData.initial
                onMoved: value => editor.edited(row.modelData.key,row.modelData.integral?Math.round(value):Math.round(value*1000)/1000)
            }
        }
    }
}
