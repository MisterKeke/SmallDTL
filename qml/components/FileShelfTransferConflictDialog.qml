import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    property var transferPlan: []
    property string transferDestination: ""
    property bool transferMove: false

    signal planChanged(var plan)
    signal transferRequested(var plan, string destination, bool move)

    title: transferMove ? "Resolve move conflicts" : "Resolve copy conflicts"
    modal: true
    anchors.centerIn: parent
    width: Math.min(parent.width - 24, 650)
    standardButtons: Dialog.Cancel | Dialog.Ok
    onAccepted: transferRequested(transferPlan, transferDestination, transferMove)
    contentItem: ColumnLayout {
        spacing: 8
        Label { Layout.fillWidth: true; text: "These destination names already exist. Choose what to do for each item."; wrapMode: Text.WordWrap }
        Repeater {
            model: root.transferPlan
            delegate: RowLayout {
                required property var modelData
                required property int index
                visible: modelData.conflict
                Layout.fillWidth: true
                Label { Layout.fillWidth: true; text: modelData.name + "  →  " + root.transferDestination; elide: Text.ElideMiddle }
                ComboBox {
                    model: ["Skip", "Rename", "Replace"]
                    currentIndex: modelData.resolution === "rename" ? 1 : modelData.resolution === "replace" ? 2 : 0
                    onActivated: function(choiceIndex) {
                        var updated = root.transferPlan.slice()
                        var entry = Object.assign({}, updated[index])
                        entry.resolution = ["skip", "rename", "replace"][choiceIndex]
                        updated[index] = entry
                        root.planChanged(updated)
                    }
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: "Replacement is explicit and applies only to destination contents. Shelf references and source files stay independent."
            color: settings.palette["#9697a3"]
            font.pixelSize: 10
            wrapMode: Text.WordWrap
        }
    }
}
