import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    property string screenshotPath: ""
    property url screenshotImage: ""
    property string screenshotId: ""
    property int pixelWidth: 0
    property int pixelHeight: 0

    signal editRequested(string path, url image, string id, int width, int height)

    modal: true
    title: "Screenshot preview"
    width: 900
    height: 620
    anchors.centerIn: Overlay.overlay
    standardButtons: Dialog.Close
    background: Rectangle {
        color: settings.palette["#17181d"]
        border.color: settings.palette["#383942"]
        radius: settings.retroArcade ? settings.palette["panelRadius"] : 14
    }
    contentItem: ColumnLayout {
        spacing: 8
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Image {
                id: previewImage
                anchors.fill: parent
                source: root.screenshotImage
                sourceSize: Qt.size(1920, 1080)
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                cache: false
                autoTransform: false
            }
            Label {
                anchors.centerIn: parent
                visible: previewImage.status === Image.Error
                text: "Preview unavailable. The image may be missing or exceed the image limit."
                wrapMode: Text.WordWrap
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            Button {
                text: "Edit screenshot"
                enabled: root.screenshotId.length > 0 && previewImage.status === Image.Ready
                onClicked: {
                    root.close()
                    root.editRequested(root.screenshotPath, root.screenshotImage, root.screenshotId,
                                       root.pixelWidth, root.pixelHeight)
                }
            }
        }
    }
}
