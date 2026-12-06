import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import "../pages"
Window {
    required property var app
    required property var fileShelf
    required property var settings
    id: fileShelfPopup
    objectName: "fileShelfPopup"
    visible: app.fileShelfPopupVisible
    width: 700
    height: 620
    minimumWidth: 540
    minimumHeight: 420
    title: "File Shelf"
    color: settings.palette["window"]
    transientParent: null
    Material.theme: settings.darkTheme ? Material.Dark : Material.Light
    Material.accent: settings.palette["accent"]
    Material.primary: settings.palette["selection"]
    Material.background: settings.palette["surface"]
    Material.foreground: settings.palette["text"]
    Overlay.modal: Rectangle { color: settings.retroArcade ? "#bd020916" : "#52ffffff" }
    flags: Qt.Tool | Qt.WindowStaysOnTopHint
    CustomCursor { parent: Overlay.overlay.parent }
    onVisibleChanged: if (visible) { x = Math.max(0, (Screen.width - width) / 2); y = Math.max(0, (Screen.height - height) / 3); fileShelf.refresh() }
    onClosing: app.setFileShelfPopupVisible(false)

    Shortcut { sequence: "Escape"; context: Qt.WindowShortcut; onActivated: app.setFileShelfPopupVisible(false) }
    RetroFontScope {
        anchors.fill: parent
        FileShelfPage { anchors.fill: parent; anchors.margins: 12; compact: true }
    }
}
