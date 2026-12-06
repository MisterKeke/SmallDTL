import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../PageDefinitions.js" as PageDefinitions

Rectangle {
    id: root
    color: settings.palette["sidebar"]
    border.color: settings.palette["sidebarBorder"]
    border.width: 1
    property string selectedPage: "Dashboard"
    signal pageSelected(string page)
    readonly property string selectedPageId: {
        const page = PageDefinitions.pageByName(selectedPage)
        return page ? page.id : ""
    }
    readonly property var settingsPage: PageDefinitions.pageById("settings")

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 25
        anchors.bottomMargin: 18
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        spacing: 0

        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 4
            Layout.bottomMargin: 34
            spacing: 11
            Rectangle {
                width: 38; height: 38; radius: settings.retroArcade ? settings.palette["panelRadius"] : 12
                color: settings.palette["accent"]
                Label { anchors.centerIn: parent; text: "S"; color: "white"; font.pixelSize: 21; font.weight: Font.Bold; visible: !settings.retroArcade }
                Image { anchors.fill: parent; anchors.margins: 1; source: "../assets/retro-crt.svg"; visible: settings.retroArcade; smooth: false }
            }
            ColumnLayout {
                spacing: 0
                Label { text: "SmallDTL"; color: settings.palette["text"]; font.pixelSize: 13; font.weight: Font.Bold; font.letterSpacing: 1.3 }
                Label { text: "SCREENSHOT MANAGER"; color: settings.palette["#777984"]; font.pixelSize: 8; font.letterSpacing: 0.8 }
            }
        }

        Label {
            text: "WORKSPACE"
            color: settings.palette["#71727d"]
            font.pixelSize: 10
            font.weight: Font.DemiBold
            font.letterSpacing: 1.4
            Layout.leftMargin: 12
            Layout.bottomMargin: 10
        }

        Repeater {
            model: PageDefinitions.pages.filter(function(page) { return page.navigationSection === "workspace" })
            delegate: Rectangle {
                id: navItem
                required property var modelData
                objectName: "sidebarItem:" + modelData.name
                activeFocusOnTab: true
                border.color: activeFocus ? settings.palette["focus"] : "transparent"
                Keys.onReturnPressed: root.pageSelected(modelData.name)
                Keys.onSpacePressed: root.pageSelected(modelData.name)
                Accessible.role: Accessible.Button
                Accessible.name: modelData.name
                Layout.fillWidth: true
                Layout.preferredHeight: 43
                Layout.bottomMargin: 4
                radius: settings.retroArcade ? settings.palette["panelRadius"] : 10
                readonly property bool selected: root.selectedPageId === modelData.id
                color: selected ? settings.palette["selection"] : navHover.hovered ? settings.palette["#22232a"] : "transparent"
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 12
                    Label {
                        text: modelData.glyph
                        color: navItem.selected ? settings.palette["accent"] : settings.palette["secondaryText"]
                        font.pixelSize: 17
                        Layout.preferredWidth: 20
                        horizontalAlignment: Text.AlignHCenter
                    }
                    Label {
                        text: modelData.name
                        color: navItem.selected ? settings.palette["#fff3f6"] : settings.palette["#b5b6c0"]
                        font.pixelSize: 13
                        font.weight: navItem.selected ? Font.Medium : Font.Normal
                        Layout.fillWidth: true
                    }
                    Rectangle {
                        visible: navItem.selected
                        width: 5; height: 5; radius: 3; color: settings.palette["accent"]
                    }
                }
                HoverHandler {
                    id: navHover
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    cursorShape: Qt.PointingHandCursor
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: root.pageSelected(modelData.name)
                }
            }
        }

        Item {
            Layout.fillHeight: true
            Layout.fillWidth: true
            clip: true
            Image {
                anchors.bottom: parent.bottom
                anchors.horizontalCenter: parent.horizontalCenter
                width: parent.width
                height: Math.min(132, parent.height)
                source: "../assets/retro-sidebar.svg"
                visible: settings.retroArcade
                opacity: 0.72
                smooth: false
            }
        }

        Rectangle { Layout.fillWidth: true; height: 1; color: settings.palette["separator"]; Layout.bottomMargin: 15 }

        Rectangle {
            objectName: "sidebarItem:" + root.settingsPage.name
            Layout.fillWidth: true
            Layout.preferredHeight: 43
            activeFocusOnTab: true
            border.color: activeFocus ? settings.palette["focus"] : "transparent"
            Keys.onReturnPressed: root.pageSelected(root.settingsPage.name)
            Keys.onSpacePressed: root.pageSelected(root.settingsPage.name)
            Accessible.role: Accessible.Button
            Accessible.name: root.settingsPage.name
            radius: settings.retroArcade ? settings.palette["panelRadius"] : 10
            color: root.selectedPageId === root.settingsPage.id ? settings.palette["selection"] : settingsHover.hovered ? settings.palette["#22232a"] : "transparent"
            RowLayout {
                anchors.fill: parent; anchors.leftMargin: 12; spacing: 12
                Label { text: root.settingsPage.glyph; color: settings.palette["#90919c"]; font.pixelSize: 16; Layout.preferredWidth: 20; horizontalAlignment: Text.AlignHCenter }
                Label { text: root.settingsPage.name; color: settings.palette["#b5b6c0"]; font.pixelSize: 13 }
            }
            HoverHandler {
                id: settingsHover
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                cursorShape: Qt.PointingHandCursor
            }
            MouseArea { anchors.fill: parent; onClicked: root.pageSelected(root.settingsPage.name) }
        }
        Label {
            text: "LOCAL • OFFLINE"
            color: settings.palette["#60616c"]
            font.pixelSize: 9
            font.letterSpacing: 0.8
            Layout.leftMargin: 12
            Layout.topMargin: 14
        }
    }
}
