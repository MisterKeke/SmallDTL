import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Rectangle {
    id: root
    required property var screenshots
    required property var settings
    property bool editorVisible: false
    property url sourceImage: ""
    property int imageWidth: 0
    property int imageHeight: 0
    property real displayScale: 1
    property real overlayPixelScale: 1
    property int overlayWidth: 1
    property int overlayHeight: 1
    property string tool: "crop"
    property bool saving: false
    property var crop: null
    property var draftCrop: null
    property var strokes: []
    property var draftStroke: null
    signal pointerPressed(real x, real y)
    signal pointerMoved(real x, real y)
    signal pointerReleased()
    signal pointerCanceled()
    function mapToImage(x, y) {
        const point = screenshots.editorPointToImage(x, y, editorCanvas.width, editorCanvas.height, imageWidth, imageHeight)
        return { x: point.x, y: point.y }
    }
    function requestPaint() { inkCanvas.requestPaint() }
    function resetPan() { imageFlickable.contentX = 0; imageFlickable.contentY = 0 }

    Layout.fillWidth: true
    Layout.fillHeight: true
    color: settings.palette["#191a20"]
    radius: settings.retroArcade ? settings.palette["panelRadius"] : 9
    clip: true

    Flickable {
        id: imageFlickable
        anchors.fill: parent
        clip: true
        interactive: root.tool === "pan"
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: Math.max(width, editorCanvas.width)
        contentHeight: Math.max(height, editorCanvas.height)

        Item {
            id: editorCanvas
            objectName: "editorCanvas"
            width: Math.max(1, root.imageWidth * root.displayScale)
            height: Math.max(1, root.imageHeight * root.displayScale)
            x: Math.max(0, (imageFlickable.width - width) / 2)
            y: Math.max(0, (imageFlickable.height - height) / 2)

            Image {
                id: editorImage
                anchors.fill: parent
                source: root.sourceImage
                sourceSize: Qt.size(2048, 2048)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
                autoTransform: false
            }
            Canvas {
                id: inkCanvas
                objectName: "editorInkCanvas"
                anchors.fill: parent
                canvasSize: Qt.size(root.overlayWidth, root.overlayHeight)
                renderStrategy: Canvas.Threaded
                onPaint: {
                    const context = getContext("2d")
                    context.clearRect(0, 0, root.overlayWidth, root.overlayHeight)
                    const allStrokes = root.draftStroke ? root.strokes.concat([root.draftStroke]) : root.strokes
                    for (let i = 0; i < allStrokes.length; ++i) {
                        const stroke = allStrokes[i]
                        if (!stroke.points || stroke.points.length === 0) continue
                        const type = stroke.type || "draw"
                        const scale = root.overlayPixelScale
                        const start = stroke.points[0]
                        const end = stroke.points[stroke.points.length - 1]
                        const x = Math.min(start.x, end.x) * scale
                        const y = Math.min(start.y, end.y) * scale
                        const width = Math.abs(end.x - start.x) * scale
                        const height = Math.abs(end.y - start.y) * scale
                        context.save()
                        context.beginPath()
                        context.strokeStyle = stroke.color
                        context.fillStyle = stroke.color
                        context.lineWidth = Math.max(0.4, stroke.width * root.overlayPixelScale)
                        context.lineCap = "round"
                        context.lineJoin = "round"
                        if (type === "text") {
                            context.font = Math.round(stroke.fontSize * scale) + "px 'Segoe UI'"
                            context.textBaseline = "alphabetic"
                            context.fillText(stroke.text, start.x * scale, (start.y + stroke.fontSize) * scale)
                        } else if (type === "highlight" || type === "redact") {
                            context.globalAlpha = type === "highlight" ? 0.30 : 1
                            context.fillStyle = type === "redact" ? "#000000" : stroke.color
                            context.fillRect(x, y, width, height)
                        } else if (type === "rectangle") {
                            context.strokeRect(x, y, width, height)
                        } else if (type === "ellipse") {
                            context.ellipse(x, y, width, height)
                            context.stroke()
                        } else if (type === "arrow") {
                            const dx = end.x - start.x, dy = end.y - start.y
                            const length = Math.sqrt(dx * dx + dy * dy)
                            if (length > 0) {
                                const head = Math.min(length / 2, Math.max(12, stroke.width * 3))
                                const ux = dx / length, uy = dy / length
                                context.moveTo(start.x * scale, start.y * scale)
                                context.lineTo(end.x * scale, end.y * scale)
                                context.stroke()
                                context.beginPath()
                                context.moveTo(end.x * scale, end.y * scale)
                                context.lineTo((end.x - ux * head - uy * head * 0.5) * scale,
                                               (end.y - uy * head + ux * head * 0.5) * scale)
                                context.lineTo((end.x - ux * head + uy * head * 0.5) * scale,
                                               (end.y - uy * head - ux * head * 0.5) * scale)
                                context.closePath()
                                context.fill()
                            }
                        } else if (stroke.points.length === 1) {
                            const point = stroke.points[0]
                            context.arc(point.x * root.overlayPixelScale, point.y * root.overlayPixelScale,
                                        Math.max(0.4, context.lineWidth / 2), 0, Math.PI * 2)
                            context.fill()
                        } else {
                            context.moveTo(stroke.points[0].x * root.overlayPixelScale,
                                           stroke.points[0].y * root.overlayPixelScale)
                            for (let j = 1; j < stroke.points.length; ++j)
                                context.lineTo(stroke.points[j].x * root.overlayPixelScale,
                                               stroke.points[j].y * root.overlayPixelScale)
                            context.stroke()
                        }
                        context.restore()
                    }
                }
            }
            Rectangle {
                visible: root.crop !== null || root.draftCrop !== null
                x: ((root.draftCrop || root.crop || ({ x: 0, y: 0, width: 0, height: 0 })).x / Math.max(1, root.imageWidth)) * editorCanvas.width
                y: ((root.draftCrop || root.crop || ({ x: 0, y: 0, width: 0, height: 0 })).y / Math.max(1, root.imageHeight)) * editorCanvas.height
                width: ((root.draftCrop || root.crop || ({ x: 0, y: 0, width: 0, height: 0 })).width / Math.max(1, root.imageWidth)) * editorCanvas.width
                height: ((root.draftCrop || root.crop || ({ x: 0, y: 0, width: 0, height: 0 })).height / Math.max(1, root.imageHeight)) * editorCanvas.height
                color: "#182cf2ff"
                border.color: "#fff2f4"
                border.width: 2
            }
            Label {
                anchors.centerIn: parent
                visible: root.sourceImage.toString().length === 0 || editorImage.status === Image.Error
                text: editorImage.status === Image.Error ? "Preview could not be loaded." : "Loading screenshot preview…"
                color: "#e5e4e8"
            }
            MouseArea {
                id: editMouse
                objectName: "editorMouseArea"
                anchors.fill: parent
                enabled: root.editorVisible && root.tool !== "pan" && !root.saving
                acceptedButtons: Qt.LeftButton
                hoverEnabled: true
                cursorShape: root.tool === "draw" ? Qt.CrossCursor : Qt.CrossCursor
                onPressed: function(mouse) {
                    const first = root.mapToImage(mouse.x, mouse.y)
                    root.pointerPressed(first.x, first.y)
                }
                onPositionChanged: function(mouse) {
                    if (!(mouse.buttons & Qt.LeftButton)) return
                    const current = root.mapToImage(mouse.x, mouse.y)
                    root.pointerMoved(current.x, current.y)
                }
                onReleased: root.pointerReleased()
                onCanceled: { root.pointerCanceled() }
            }
        }
    }

    Label {
        anchors.centerIn: parent
        visible: root.sourceImage.toString().length > 0 && root.imageWidth <= 0
        text: "Image dimensions are unavailable."
        color: settings.palette["#c8c7cf"]
    }
}
