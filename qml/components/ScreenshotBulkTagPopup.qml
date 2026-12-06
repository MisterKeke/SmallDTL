import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Popup {
    id: root
    property var tags: []
    property var anchorItem
    property int assignmentRevision: 0
    property var assignmentState: function(tagId) { return 0 }
    property var setTagForSelection: function(tagId, assigned) {}

    objectName: "bulkTagPopup"
    parent: Overlay.overlay
    Material.theme: settings.darkTheme ? Material.Dark : Material.Light
    Material.accent: settings.palette["accent"]
    Material.foreground: settings.palette["#f2f1f4"]
    onAboutToShow: {
        if (!parent || !anchorItem) return
        const anchor = anchorItem.mapToItem(parent, 0, anchorItem.height)
        x = Math.max(0, Math.min(parent.width - width, anchor.x))
        y = Math.max(0, Math.min(parent.height - height, anchor.y))
    }
    width: 260
    height: Math.min(340, tagOptions.implicitHeight + 20)
    padding: 10
    background: Rectangle {
        color: settings.palette["#191a20"]
        border.color: settings.palette["#383942"]
        radius: settings.retroArcade ? settings.palette["panelRadius"] : 10
    }
    contentItem: Flickable {
        contentWidth: width
        contentHeight: tagOptions.implicitHeight
        clip: true
        Column {
            id: tagOptions
            width: parent.width
            Repeater {
                model: root.tags
                delegate: RowLayout {
                    required property var modelData
                    readonly property string tagId: modelData.tagId
                    readonly property string name: modelData.name
                    width: tagOptions.width
                    CheckBox {
                        objectName: "bulkTagCheckBox_" + tagId
                        Layout.fillWidth: true
                        text: name
                        checkState: {
                            root.assignmentRevision
                            const state = root.assignmentState(tagId)
                            return state === 2 ? Qt.PartiallyChecked : state === 1 ? Qt.Checked : Qt.Unchecked
                        }
                        tristate: true
                        nextCheckState: function() { return checkState }
                        onClicked: {
                            const previousState = root.assignmentState(tagId)
                            root.setTagForSelection(tagId, previousState !== 1)
                        }
                    }
                    ToolButton {
                        text: "Remove"
                        enabled: root.assignmentState(tagId) > 0
                        onClicked: root.setTagForSelection(tagId, false)
                    }
                }
            }
            Label {
                visible: root.tags.length === 0
                text: "Create a tag first"
                color: settings.palette["#9b9ca7"]
                padding: 8
            }
        }
    }
}
