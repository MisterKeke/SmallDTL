import QtQuick
import QtQuick.Controls

Dialog {
    id: root
    property string operationDetails: ""

    title: "File operation details"
    modal: true
    anchors.centerIn: parent
    width: Math.max(360, Math.min(parent.width - 32, 700))
    height: Math.max(260, Math.min(parent.height - 60, 440))
    standardButtons: Dialog.Close
    contentItem: TextArea {
        width: root.width - 48
        height: root.height - 110
        text: root.operationDetails
        readOnly: true
        wrapMode: TextEdit.WrapAnywhere
        selectByMouse: true
        background: Rectangle { color: settings.palette["#191a20"]; border.color: settings.palette["#2d2e37"] }
    }
}
