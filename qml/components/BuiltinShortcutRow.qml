import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
RowLayout {
    id: root
    property string label
    property string recorderObjectName
    property int key: 0
    property int modifiers: 0
    property string registrationStatus

    signal recorded(int keyValue, int modifierValue)
    signal cleared()

    Layout.fillWidth: true
    Label { text: root.label; Layout.preferredWidth: 120 }
    HotkeyRecorder {
        objectName: root.recorderObjectName
        key: root.key
        modifiers: root.modifiers
        onRecorded: function(keyValue, modifierValue) { root.recorded(keyValue, modifierValue) }
        onCleared: root.cleared()
    }
    Label {
        text: root.registrationStatus
        color: root.registrationStatus === "Registered globally"
               ? settings.palette["#74d3aa"] : settings.palette["#e7b879"]
        font.pixelSize: 10
    }
}
