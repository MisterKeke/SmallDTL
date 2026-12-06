import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    required property var windowArrangements
    required property var settings
    property int optionsEpoch: 0
    Layout.fillWidth: true; Layout.fillHeight: true; spacing: 6
    RowLayout {
        Layout.fillWidth: true
        Label { text: "Preview · matched, missing, ambiguous"; color: settings.palette["#f1eff2"]; font.pixelSize: 12; font.weight: Font.DemiBold; Layout.fillWidth: true }
        TextField {
            visible: windowArrangements.selectedLayoutId.length > 0
            Layout.preferredWidth: 150; placeholderText: "Rename selected layout"
            text: { optionsEpoch; return windowArrangements.layoutInfo(windowArrangements.selectedLayoutId).name || "" }
            onEditingFinished: windowArrangements.renameLayout(windowArrangements.selectedLayoutId, text)
        }
        Button { text: "Apply layout"; enabled: windowArrangements.selectedLayoutId.length > 0 && windowArrangements.preview.length > 0; onClicked: windowArrangements.applyLayout(windowArrangements.selectedLayoutId) }
    }
    ListView {
        id: previewList
        objectName: "windowArrangementPreview"
        Layout.fillWidth: true; Layout.fillHeight: true; clip: true; spacing: 5
        model: windowArrangements.preview
        delegate: Rectangle {
            width: previewList.width
            objectName: "windowArrangementPreviewDelegate"
            required property int index; required property string executable; required property string titleRule
            required property string monitor; required property string monitorLabel; required property bool monitorMissing; required property string status; required property string resolvedId
            property int slotIndex: index
            required property var candidates
            Layout.fillWidth: true; height: status === "Ambiguous" || status === "Resolved" ? 70 : 53; radius: settings.retroArcade ? settings.palette["panelRadius"] : 7; color: settings.palette["#202127"]
            ColumnLayout {
                anchors.fill: parent; anchors.margins: 7; spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    Label { text: status + " · " + monitorLabel; color: status === "Missing" ? settings.palette["#e7b879"] : status === "Ambiguous" ? settings.palette["#e7b879"] : settings.palette["#74d3aa"]; font.pixelSize: 9; Layout.fillWidth: true; elide: Text.ElideRight }
                    TextField { Layout.preferredWidth: 180; placeholderText: "Optional title contains"; text: titleRule; onEditingFinished: windowArrangements.setTitleRule(windowArrangements.selectedLayoutId, slotIndex, text) }
                }
                RowLayout {
                    visible: status === "Ambiguous" || status === "Resolved"; Layout.fillWidth: true
                    Label { text: "Choose window"; color: settings.palette["#999aa4"]; font.pixelSize: 9 }
                    ComboBox {
                        Layout.fillWidth: true; model: candidates; textRole: "title"; valueRole: "id"
                        displayText: currentIndex >= 0 ? currentText : "Resolve ambiguous match…"
                        currentIndex: status === "Resolved" ? candidates.findIndex(candidate => candidate.id === resolvedId) : -1
                        onActivated: windowArrangements.resolveAmbiguous(slotIndex, currentValue)
                    }
                }
            }
        }
        Label { anchors.centerIn: parent; visible: windowArrangements.preview.length === 0; text: "Preview a saved layout before applying it."; color: settings.palette["#898a95"]; font.pixelSize: 10 }
    }
}
