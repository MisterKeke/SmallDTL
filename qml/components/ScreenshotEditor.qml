import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window

Popup {
    id: editor
    objectName: "screenshotEditor"
    property var screenshotManager: screenshots
    property var settingsManager: settings
    parent: Overlay.overlay
    modal: true
    dim: true
    closePolicy: Popup.NoAutoClose
    anchors.centerIn: Overlay.overlay
    width: Math.min(1060, parent ? parent.width - 24 : 1060)
    height: Math.min(780, parent ? parent.height - 24 : 780)
    padding: 14
    Material.theme: Material.Dark
    Material.accent: settings.palette["#e96782"]

    property string sourcePath: ""
    property string sourceScreenshotId: ""
    property var ownerWindow: null
    property url sourceImage: ""
    property int imageWidth: 0
    property int imageHeight: 0
    property string tool: "crop"
    property real zoom: 1.0
    property color strokeColor: "#ff4f68"
    property string annotationText: ""
    property int annotationFontSize: 32
    property var crop: null
    property var draftCrop: null
    property var strokes: []
    property var draftStroke: null
    property point imageDragStart: Qt.point(0, 0)
    property var undoStack: []
    property var redoStack: []
    property bool saving: false
    property bool windowClosePending: false
    property string pendingSavePath: ""
    property string errorText: ""
    readonly property bool hasUnsavedEdits: crop !== null || draftCrop !== null || strokes.length > 0 || draftStroke !== null
    readonly property real fitScale: imageWidth > 0 && imageHeight > 0
                                      ? Math.min(Math.max(1, viewport.width - 36) / imageWidth,
                                                 Math.max(1, viewport.height - 36) / imageHeight)
                                      : 1
    readonly property real displayScale: fitScale * zoom
    readonly property real overlayPixelScale: imageWidth > 0 && imageHeight > 0
                                                ? Math.min(1, 2048 / Math.max(imageWidth, imageHeight)) : 1
    readonly property int overlayWidth: Math.max(1, Math.ceil(imageWidth * overlayPixelScale))
    readonly property int overlayHeight: Math.max(1, Math.ceil(imageHeight * overlayPixelScale))

    background: Rectangle {
        color: settings.palette["#17181d"]
        border.color: settings.palette["#383942"]
        radius: settings.retroArcade ? settings.palette["panelRadius"] : 14
    }

    function openScreenshot(path, imageUrl, screenshotId, width, height) {
        sourcePath = path
        sourceImage = imageUrl
        sourceScreenshotId = screenshotId
        imageWidth = width
        imageHeight = height
        tool = "crop"
        zoom = 1.0
        crop = null
        draftCrop = null
        strokes = []
        draftStroke = null
        undoStack = []
        redoStack = []
        errorText = ""
        saving = false
        pendingSavePath = ""
        annotationText = ""
        inheritTags.checked = true
        open()
    }

    function rememberEdits() {
        var next = undoStack.concat([{ crop: crop, strokes: strokes }])
        if (next.length > 50)
            next = next.slice(next.length - 50)
        undoStack = next
        redoStack = []
    }

    function undo() {
        if (!undoStack.length || saving)
            return
        redoStack = redoStack.concat([{ crop: crop, strokes: strokes }])
        var previous = undoStack[undoStack.length - 1]
        undoStack = undoStack.slice(0, undoStack.length - 1)
        crop = previous.crop
        strokes = previous.strokes
        draftCrop = null
        draftStroke = null
        viewport.requestPaint()
    }

    function redo() {
        if (!redoStack.length || saving)
            return
        undoStack = undoStack.concat([{ crop: crop, strokes: strokes }])
        var next = redoStack[redoStack.length - 1]
        redoStack = redoStack.slice(0, redoStack.length - 1)
        crop = next.crop
        strokes = next.strokes
        draftCrop = null
        draftStroke = null
        viewport.requestPaint()
    }

    function resetEdits() {
        if (!hasUnsavedEdits || saving)
            return
        rememberEdits()
        crop = null
        draftCrop = null
        strokes = []
        draftStroke = null
        zoom = 1.0
        tool = "crop"
        viewport.requestPaint()
    }

    function requestClose() {
        if (saving)
            return
        if (hasUnsavedEdits)
            discardDialog.open()
        else
            close()
    }

    Connections {
        target: editor.ownerWindow
        function onClosing(closeEvent) {
            if (!editor.visible || !editor.hasUnsavedEdits)
                return
            closeEvent.accepted = false
            editor.windowClosePending = true
            if (!discardDialog.visible)
                discardDialog.open()
        }
    }

    function pointInImage(x, y) {
        return viewport.mapToImage(x, y)
    }

    function ratioValue() {
        if (aspectRatio.currentIndex === 1) return 1.0
        if (aspectRatio.currentIndex === 2) return 4.0 / 3.0
        if (aspectRatio.currentIndex === 3) return 16.0 / 9.0
        return 0.0
    }

    function beginAnnotation(point) {
        if (tool === "text") {
            if (!annotationText.trim().length) {
                errorText = "Enter annotation text, then click the image to place it."
                annotationTextField.forceActiveFocus()
                return
            }
            rememberEdits()
            strokes = strokes.concat([{ type: "text", points: [point], color: strokeColor.toString(),
                                       width: strokeWidth.value, text: annotationText, fontSize: annotationFontSize }])
            errorText = ""
        } else {
            draftStroke = { type: tool, points: [point], color: tool === "redact" ? "#000000" : strokeColor.toString(),
                            width: strokeWidth.value }
        }
        viewport.requestPaint()
    }

    function updateAnnotation(point) {
        if (!draftStroke) return
        const points = draftStroke.type === "draw" ? draftStroke.points.concat([point])
                                                    : [draftStroke.points[0], point]
        draftStroke = Object.assign({}, draftStroke, { points: points })
        viewport.requestPaint()
    }

    function finishAnnotation() {
        if (!draftStroke) return
        if (draftStroke.type === "draw" || draftStroke.points.length >= 2) {
            rememberEdits()
            strokes = strokes.concat([draftStroke])
        }
        draftStroke = null
        viewport.requestPaint()
    }

    function requestEditedSave() {
        if (saving)
            return
        errorText = ""
        const path = screenshots.saveEditedScreenshot(sourceScreenshotId, crop || ({}), strokes,
                                                       inheritTags.checked)
        if (!path.length) {
            errorText = screenshots.lastSaveError || "Could not start saving the edited copy."
            return
        }
        pendingSavePath = path
        saving = true
    }

    Shortcut {
        sequence: "Escape"
        context: Qt.WindowShortcut
        enabled: editor.visible
        onActivated: editor.requestClose()
    }
    Shortcut {
        sequence: "Ctrl+Z"
        context: Qt.WindowShortcut
        enabled: editor.visible && editor.undoStack.length > 0
        onActivated: editor.undo()
    }
    Shortcut {
        sequence: "Ctrl+Y"
        context: Qt.WindowShortcut
        enabled: editor.visible && editor.redoStack.length > 0
        onActivated: editor.redo()
    }
    Shortcut {
        sequence: "Ctrl+Shift+Z"
        context: Qt.WindowShortcut
        enabled: editor.visible && editor.redoStack.length > 0
        onActivated: editor.redo()
    }

    Connections {
        target: screenshots
        function onSaveFinished(path, success, message) {
            if (path !== editor.pendingSavePath)
                return
            editor.saving = false
            if (success) {
                editor.crop = null
                editor.strokes = []
                editor.close()
            } else {
                editor.errorText = message
            }
            editor.pendingSavePath = ""
        }
    }

    contentItem: ColumnLayout {
        spacing: 9

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: "Edit screenshot · Save as copy"
                color: settings.palette["#f1eff2"]
                font.pixelSize: 16
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            ToolButton {
                text: "×"
                enabled: !editor.saving
                onClicked: editor.requestClose()
                ToolTip.visible: hovered
                ToolTip.text: "Close editor"
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            ComboBox {
                id: toolPicker
                objectName: "editorToolPicker"
                Layout.preferredWidth: 150
                textRole: "name"
                valueRole: "tool"
                model: [{ name: "Crop", tool: "crop" }, { name: "Freehand", tool: "draw" },
                        { name: "Arrow", tool: "arrow" }, { name: "Rectangle", tool: "rectangle" },
                        { name: "Ellipse", tool: "ellipse" }, { name: "Highlight", tool: "highlight" },
                        { name: "Redact", tool: "redact" }, { name: "Text", tool: "text" }, { name: "Pan", tool: "pan" }]
                currentIndex: model.findIndex(entry => entry.tool === editor.tool)
                onActivated: { editor.draftStroke = null; editor.draftCrop = null; editor.tool = currentValue }
                enabled: !editor.saving
            }
            Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 25; color: settings.palette["#383942"] }
            Label { text: "Ratio"; color: settings.palette["#b0b1bb"]; font.pixelSize: 10 }
            ComboBox {
                id: aspectRatio
                objectName: "editorAspectRatio"
                Layout.preferredWidth: 100
                model: ["Free", "1:1", "4:3", "16:9"]
                currentIndex: 0
            }
            Label { text: "Width"; color: settings.palette["#b0b1bb"]; font.pixelSize: 10 }
            Slider {
                id: strokeWidth
                objectName: "editorStrokeWidth"
                from: 1
                to: 48
                value: 6
                enabled: ["draw", "arrow", "rectangle", "ellipse"].indexOf(editor.tool) >= 0
                Layout.preferredWidth: 105
            }
            Label { text: Math.round(strokeWidth.value) + " px"; color: settings.palette["#b0b1bb"]; font.pixelSize: 10 }
            Row {
                spacing: 4
                Repeater {
                    model: ["#ff4f68", "#ffd166", "#ffffff", "#55d6be", "#4688ff", "#17181d"]
                    delegate: Rectangle {
                        required property string modelData
                        width: 20
                        height: 20
                        radius: 5
                        color: modelData
                        border.width: editor.strokeColor === modelData ? 2 : 1
                        border.color: editor.strokeColor === modelData ? "white" : settings.palette["#555660"]
                        MouseArea { anchors.fill: parent; onClicked: editor.strokeColor = modelData }
                    }
                }
            }
            Item { Layout.fillWidth: true }
            Button { text: "−"; enabled: editor.zoom > 0.25; onClicked: editor.zoom = Math.max(0.25, editor.zoom / 1.25) }
            Label { text: Math.round(editor.zoom * 100) + "%"; color: settings.palette["#b0b1bb"]; font.pixelSize: 10; Layout.minimumWidth: 42; horizontalAlignment: Text.AlignHCenter }
            Button { text: "+"; enabled: editor.zoom < 6; onClicked: editor.zoom = Math.min(6, editor.zoom * 1.25) }
            Button { text: "Fit"; onClicked: { editor.zoom = 1.0; viewport.resetPan() } }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: editor.tool === "text" || editor.tool === "redact" || editor.tool === "highlight"
            Label {
                visible: editor.tool !== "text"
                Layout.fillWidth: true
                wrapMode: Text.WordWrap
                text: editor.tool === "redact" ? "Drag to cover an area with opaque black in the saved copy."
                                               : "Drag a rectangle to highlight an area."
                color: settings.palette["#b0b1bb"]
            }
            TextField {
                id: annotationTextField
                objectName: "editorAnnotationText"
                visible: editor.tool === "text"
                Layout.fillWidth: true
                maximumLength: 1000
                placeholderText: "Enter text, then click the image to place it"
                text: editor.annotationText
                onTextEdited: editor.annotationText = text
                enabled: !editor.saving
            }
            Label { visible: editor.tool === "text"; text: "Text size (image px)"; color: settings.palette["#b0b1bb"] }
            SpinBox {
                objectName: "editorAnnotationFontSize"
                visible: editor.tool === "text"
                from: 8; to: 512; value: editor.annotationFontSize
                onValueModified: editor.annotationFontSize = value
                enabled: !editor.saving
            }
        }

        ScreenshotEditorViewport {
            id: viewport
            Layout.fillWidth: true
            Layout.fillHeight: true
            screenshots: editor.screenshotManager
            settings: editor.settingsManager
            editorVisible: editor.visible
            sourceImage: editor.sourceImage
            imageWidth: editor.imageWidth
            imageHeight: editor.imageHeight
            displayScale: editor.displayScale
            overlayPixelScale: editor.overlayPixelScale
            overlayWidth: editor.overlayWidth
            overlayHeight: editor.overlayHeight
            tool: editor.tool
            saving: editor.saving
            crop: editor.crop
            draftCrop: editor.draftCrop
            strokes: editor.strokes
            draftStroke: editor.draftStroke
            onPointerPressed: function(x, y) {
                editor.imageDragStart = Qt.point(x, y)
                const point = { x: x, y: y }
                if (editor.tool === "crop") editor.draftCrop = { x: x, y: y, width: 0, height: 0 }
                else editor.beginAnnotation(point)
            }
            onPointerMoved: function(x, y) {
                if (editor.tool === "crop")
                    editor.draftCrop = screenshots.editorCropFromDrag(editor.imageDragStart.x, editor.imageDragStart.y, x, y, editor.imageWidth, editor.imageHeight, editor.ratioValue())
                else editor.updateAnnotation({ x: x, y: y })
            }
            onPointerReleased: {
                if (editor.tool === "crop") {
                    if (editor.draftCrop && editor.draftCrop.width >= 1 && editor.draftCrop.height >= 1) {
                        editor.rememberEdits()
                        editor.crop = editor.draftCrop
                    }
                    editor.draftCrop = null
                } else editor.finishAnnotation()
            }
            onPointerCanceled: { editor.draftCrop = null; editor.draftStroke = null; viewport.requestPaint() }
        }

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: editor.errorText.length ? editor.errorText
                                               : editor.imageWidth + " × " + editor.imageHeight + " px  ·  Crop and stroke sizes use image pixels"
                color: editor.errorText.length ? settings.palette["#f08a9b"] : settings.palette["#9697a3"]
                font.pixelSize: 10
                elide: Text.ElideRight
            }
            CheckBox {
                id: inheritTags
                objectName: "editorInheritTags"
                text: "Copy original tags"
                checked: true
                enabled: !editor.saving
            }
            Button { text: "Undo"; enabled: editor.undoStack.length > 0 && !editor.saving; onClicked: editor.undo() }
            Button { text: "Redo"; enabled: editor.redoStack.length > 0 && !editor.saving; onClicked: editor.redo() }
            Button { text: "Reset"; enabled: editor.hasUnsavedEdits && !editor.saving; onClicked: editor.resetEdits() }
            Button {
                objectName: "editorSaveCopy"
                text: editor.saving ? "Saving…" : "Save as copy"
                enabled: !editor.saving && editor.imageWidth > 0 && editor.imageHeight > 0
                highlighted: true
                onClicked: editor.requestEditedSave()
            }
            Button { text: "Cancel"; enabled: !editor.saving; onClicked: editor.requestClose() }
        }
    }

    Dialog {
        id: discardDialog
        objectName: "editorDiscardDialog"
        width: 390
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        title: "Discard edits?"
        modal: true
        standardButtons: Dialog.Yes | Dialog.No
        onAccepted: {
            editor.close()
            if (editor.windowClosePending) {
                editor.windowClosePending = false
                const mainWindow = editor.ownerWindow
                if (mainWindow)
                    mainWindow.close()
            }
        }
        onRejected: editor.windowClosePending = false
        contentItem: Label {
            text: "Discard the crop and drawing changes that have not been saved?"
            wrapMode: Text.WordWrap
            color: settings.palette["#c8c7cf"]
            width: 350
            padding: 12
        }
    }
}
