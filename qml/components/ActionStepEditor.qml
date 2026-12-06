import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    property int stepCount: 0
    property string stepLabel: "Action"
    property int profileEpoch: 0
    property int layoutEpoch: 0
    property var updateStep: function(stepId, changes) {}
    property var setStepEnabled: function(stepId, enabled) {}
    property var moveStep: function(stepId, direction) {}
    property var removeStep: function(stepId) {}
    property var choosePath: function(stepType, currentPath) { return "" }
    property var getProfileOptions: function() { return [] }
    property var getLayoutOptions: function() { return [] }

    required property int index
    objectName: "step-" + stepId
    required property string stepId
    required property string stepType
    required property bool stepEnabled
    required property string stepPath
    required property string stepArguments
    required property string stepUrl
    required property string stepQrText
    required property int stepQrPixelsPerModule
    required property int stepQrMarginModules
    required property string stepQrErrorCorrection
    required property string stepTargetProfileId
    required property string stepLayoutId
    required property int stepDelayMs
    Layout.fillWidth: true
    implicitHeight: stepContent.implicitHeight + 20
    radius: settings.retroArcade ? settings.palette["panelRadius"] : 10
    color: settings.palette["#202127"]
    border.color: stepEnabled ? settings.palette["#34353e"] : settings.palette["#282930"]

    ColumnLayout {
        id: stepContent
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 10
        spacing: 7
        RowLayout {
            Layout.fillWidth: true
            Label { text: (index + 1) + ".  " + root.stepLabel; color: settings.palette["#efedf1"]; font.pixelSize: 10; font.weight: Font.DemiBold; Layout.fillWidth: true }
            Switch { objectName: "stepEnabledSwitch"; checked: stepEnabled; onToggled: { root.setStepEnabled(stepId, checked); checked = Qt.binding(function() { return stepEnabled }) } }
            ToolButton { objectName: "moveStepUpButton"; text: "↑"; enabled: index > 0; onClicked: root.moveStep(stepId, -1) }
            ToolButton { objectName: "moveStepDownButton"; text: "↓"; enabled: index < root.stepCount - 1; onClicked: root.moveStep(stepId, 1) }
            ToolButton { objectName: "removeStepButton"; text: "×"; onClicked: root.removeStep(stepId) }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: stepType === "launchApplication" || stepType === "openFolder" || stepType === "openFile" || stepType === "decodeQrImage"
            Label { text: stepType === "launchApplication" ? "Executable" : stepType === "openFolder" ? "Folder" : stepType === "decodeQrImage" ? "Image" : "File"; color: settings.palette["#999aa4"]; font.pixelSize: 9; Layout.preferredWidth: 55 }
            TextField {
                id: pathEditor
                objectName: "stepPathEditor"
                Layout.fillWidth: true
                text: stepPath
                placeholderText: "Enter a full path"
                onEditingFinished: { root.updateStep(stepId, { "path": text }); text = Qt.binding(function() { return stepPath }) }
            }
            Button {
                text: "Browse"
                onClicked: {
                    const selected = root.choosePath(stepType, stepPath)
                    if (selected.length > 0) root.updateStep(stepId, { "path": selected })
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: stepType === "generateQr"
            Label { text: "Text / URL"; color: settings.palette["#999aa4"]; font.pixelSize: 9; Layout.preferredWidth: 55 }
            TextField {
                Layout.fillWidth: true
                text: stepQrText
                objectName: "stepQrTextEditor"
                placeholderText: "Text or URL to encode"
                onEditingFinished: { root.updateStep(stepId, { "qrText": text }); text = Qt.binding(function() { return stepQrText }) }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: stepType === "generateQr"
            Label { text: "QR image"; color: settings.palette["#999aa4"]; font.pixelSize: 9; Layout.preferredWidth: 55 }
            Label { text: "px/module"; color: settings.palette["#999aa4"]; font.pixelSize: 9 }
            SpinBox {
                from: 1; to: 20; value: stepQrPixelsPerModule
                onValueModified: { root.updateStep(stepId, { "qrPixelsPerModule": value }); value = Qt.binding(function() { return stepQrPixelsPerModule }) }
            }
            Label { text: "Margin"; color: settings.palette["#999aa4"]; font.pixelSize: 9 }
            SpinBox {
                from: 0; to: 20; value: stepQrMarginModules
                onValueModified: { root.updateStep(stepId, { "qrMarginModules": value }); value = Qt.binding(function() { return stepQrMarginModules }) }
            }
            ValueComboBox {
                model: [{code: "L", label: "L"}, {code: "M", label: "M"}, {code: "Q", label: "Q"}, {code: "H", label: "H"}]
                textRole: "label"
                valueRole: "code"
                selectedValue: stepQrErrorCorrection
                Layout.preferredWidth: 66
                onActivated: root.updateStep(stepId, { "qrErrorCorrection": currentValue })
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: stepType === "launchApplication"
            Label { text: "Arguments"; color: settings.palette["#999aa4"]; font.pixelSize: 9; Layout.preferredWidth: 55 }
            TextField {
                Layout.fillWidth: true
                text: stepArguments
                objectName: "stepArgumentsEditor"
                placeholderText: "Optional arguments, for example --new-window"
                onEditingFinished: { root.updateStep(stepId, { "arguments": text }); text = Qt.binding(function() { return stepArguments }) }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: stepType === "openUrl"
            Label { text: "URL"; color: settings.palette["#999aa4"]; font.pixelSize: 9; Layout.preferredWidth: 55 }
            TextField {
                Layout.fillWidth: true
                text: stepUrl
                objectName: "stepUrlEditor"
                placeholderText: "https://example.com"
                onEditingFinished: { root.updateStep(stepId, { "url": text }); text = Qt.binding(function() { return stepUrl }) }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: stepType === "applyWindowLayout"
            Label { text: "Saved layout"; color: settings.palette["#999aa4"]; font.pixelSize: 9; Layout.preferredWidth: 65 }
            ValueComboBox {
                Layout.preferredWidth: 300
                model: { root.layoutEpoch; return root.getLayoutOptions() }
                textRole: "name"; valueRole: "id"; selectedValue: stepLayoutId
                onActivated: root.updateStep(stepId, { "layoutId": currentValue })
            }
            Label { text: "Only this explicit step applies the layout."; color: settings.palette["#898a95"]; font.pixelSize: 9 }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: stepType === "switchProfile"
            Label { text: "Profile"; color: settings.palette["#999aa4"]; font.pixelSize: 9; Layout.preferredWidth: 55 }
            ValueComboBox {
                Layout.preferredWidth: 260
                model: { root.profileEpoch; return root.getProfileOptions() }
                textRole: "name"
                valueRole: "id"
                selectedValue: stepTargetProfileId
                onActivated: root.updateStep(stepId, { "targetProfileId": currentValue })
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: stepType === "wait"
            Label { text: "Duration"; color: settings.palette["#999aa4"]; font.pixelSize: 9; Layout.preferredWidth: 55 }
            SpinBox {
                from: 0; to: 600000; stepSize: 250
                value: stepDelayMs
                onValueModified: { root.updateStep(stepId, { "delayMs": value }); value = Qt.binding(function() { return stepDelayMs }) }
            }
            Label { text: "milliseconds"; color: settings.palette["#999aa4"]; font.pixelSize: 9 }
        }
    }

}
