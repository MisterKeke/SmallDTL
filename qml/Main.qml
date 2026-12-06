import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Window
import "components"
import "PageDefinitions.js" as PageDefinitions

ApplicationWindow {
    id: window
    width: 1360
    height: 850
    minimumWidth: 1040
    minimumHeight: 680
    visible: false
    title: "SmallDTL"
    property var applicationController: app
    property var settingsManager: settings
    property var clipboardHistoryManager: clipboardHistory
    property var fileShelfManager: fileShelf
    color: appTheme.window
    Material.theme: settings.darkTheme ? Material.Dark : Material.Light
    Material.accent: settings.palette["accent"]
    Material.primary: settings.palette["selection"]
    Material.background: settings.palette["surface"]
    Material.foreground: settings.palette["text"]
    Binding {
        target: window
        property: "font.family"
        value: settings.palette["fontFamily"]
        when: settings.retroArcade
    }
    Overlay.modal: Rectangle {
        color: settings.retroArcade ? "#bd020916" : "#52ffffff"
    }

    QtObject {
        id: themeObject
        readonly property color window: settings.palette["window"]
        readonly property color panel: settings.palette["surface"]
        readonly property color panelRaised: settings.palette["raisedSurface"]
        readonly property color panelHover: settings.palette["hover"]
        readonly property color border: settings.palette["border"]
        readonly property color text: settings.palette["text"]
        readonly property color muted: settings.palette["secondaryText"]
        readonly property color accent: settings.palette["accent"]
        readonly property color accentSoft: settings.palette["accentSoft"]
        readonly property color green: settings.palette["success"]
        readonly property color red: settings.palette["error"]
    }
    property QtObject appTheme: themeObject
    readonly property var currentRoute: PageDefinitions.pageByName(app.currentPage)
    readonly property string currentPageId: currentRoute ? currentRoute.id : ""
    readonly property var stackPage: PageDefinitions.pageById(currentPageId || "window-arrangements")
    readonly property string pageSubtitle: {
        if (currentPageId === "hotkeys")
            return hotkeys.globalScope ? "Shortcuts available across every profile" : "Global shortcuts for the active profile"
        return (currentRoute || PageDefinitions.pageById("dashboard")).subtitle
    }

    onClosing: function(close) {
        if (app.closeToTray && app.trayAvailable) {
            close.accepted = false
            app.hideToTray()
        }
    }
    onVisibleChanged: if (!visible) app.setFileShelfPopupVisible(false)

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Sidebar {
            Layout.fillHeight: true
            Layout.preferredWidth: 242
            selectedPage: app.currentPage
            onPageSelected: function(page) { app.setCurrentPage(page) }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: appTheme.window

            Image {
                source: "assets/retro-header.svg"
                anchors.top: parent.top
                anchors.right: parent.right
                width: 360
                height: 72
                visible: settings.retroArcade
                opacity: 0.72
                smooth: false
                z: 0
            }

            ColumnLayout {
                z: 1
                anchors.fill: parent
                anchors.leftMargin: 34
                anchors.rightMargin: 34
                anchors.topMargin: 26
                anchors.bottomMargin: 26
                spacing: 20

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 16

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        Label {
                            text: app.currentPage
                            color: appTheme.text
                            font.pixelSize: 27
                            font.weight: Font.DemiBold
                        }
                        Label {
                            text: window.pageSubtitle
                            color: appTheme.muted
                            font.pixelSize: 13
                        }
                    }

                    ToolButton {
                        objectName: "commandPaletteButton"
                        text: "⌕"
                        Accessible.name: "Open command palette"
                        ToolTip.visible: hovered
                        ToolTip.text: "Command palette · " + app.formatShortcut(settings.commandPaletteShortcutKey, settings.commandPaletteShortcutModifiers)
                        onClicked: app.toggleCommandPalettePopup()
                        font.pixelSize: 21
                    }

                    Rectangle {
                        Layout.preferredWidth: 245
                        Layout.preferredHeight: 48
                        radius: settings.retroArcade ? settings.palette["panelRadius"] : 12
                        color: appTheme.panel
                        border.color: appTheme.border
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            anchors.rightMargin: 10
                            spacing: 8
                            Rectangle {
                                Layout.preferredWidth: 28
                                Layout.preferredHeight: 28
                                radius: settings.retroArcade ? settings.palette["panelRadius"] : 9
                                color: appTheme.accentSoft
                                Label { anchors.centerIn: parent; text: "P"; color: appTheme.accent; font.bold: true }
                            }
                            ValueComboBox {
                                id: activeProfilePicker
                                objectName: "activeProfilePicker"
                                Layout.fillWidth: true
                                model: profiles
                                textRole: "name"
                                valueRole: "profileId"
                                selectedValue: profiles.activeProfileId
                                onActivated: profiles.setActiveProfile(currentValue)
                                background: Item {}
                                contentItem: Text {
                                    objectName: "activeProfileNameText"
                                    text: activeProfilePicker.displayText
                                    color: appTheme.text
                                    font.pixelSize: 13
                                    font.weight: Font.Medium
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                }
                                indicator: Label { text: "⌄"; color: appTheme.muted; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter }
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 42
                    radius: settings.retroArcade ? settings.palette["panelRadius"] : 10
                    color: app.statusMessage.length > 0 ? (app.statusIsError ? settings.palette["#3b2229"] : settings.palette["#1e332b"]) : "transparent"
                    visible: app.statusMessage.length > 0
                    border.color: app.statusIsError ? settings.palette["#6b3642"] : settings.palette["#315542"]
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 8
                        Label {
                            Layout.fillWidth: true
                            text: app.statusMessage
                            color: app.statusIsError ? appTheme.red : appTheme.green
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }
                        ToolButton {
                            id: dismissStatusButton
                            text: "×"
                            onClicked: app.dismissMessage()
                            contentItem: Text { text: dismissStatusButton.text; color: window.appTheme.muted; font.pixelSize: 19; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                        }
                    }
                }

                StackLayout {
                    objectName: "mainPageStack"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    currentIndex: window.stackPage.stackIndex
                    DashboardPage {}
                    ScreenshotsPage {}
                    ProfilesPage {}
                    HotkeysPage {}
                    ActionsPage {}
                    SettingsPage {}
                    ClipboardHistoryPage {}
                    FileShelfPage {}
                    QrCodePage {}
                    WindowArrangementsPage {}
                }
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: settings.retroArcade
        z: 2147483646
        color: "transparent"
        border.width: settings.palette["frameWidth"]
        border.color: settings.palette["highlightBorder"]
        Rectangle {
            anchors.fill: parent
            anchors.margins: 3
            color: "transparent"
            border.width: 1
            border.color: settings.palette["accent"]
        }
    }

    CustomCursor { parent: Overlay.overlay.parent }

    CommandPalettePopup { }

    DetachedClipboardHistoryWindow {
        id: clipboardHistoryPopup
        app: window.applicationController
        clipboardHistory: window.clipboardHistoryManager
        settings: window.settingsManager
    }

    DetachedFileShelfWindow {
        id: fileShelfPopup
        app: window.applicationController
        fileShelf: window.fileShelfManager
        settings: window.settingsManager
    }

    DetachedFileShelfQuickAddWindow {
        id: fileShelfQuickAddPopup
        app: window.applicationController
        fileShelf: window.fileShelfManager
        settings: window.settingsManager
    }
}
