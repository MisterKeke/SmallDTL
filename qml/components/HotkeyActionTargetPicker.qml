import QtQuick

Item {
    id: root
    property var options: []
    property var selectedValue: ""
    property alias count: picker.count
    signal activated(var value)

    implicitWidth: picker.implicitWidth
    implicitHeight: picker.implicitHeight

    ValueComboBox {
        id: picker
        anchors.fill: parent
        model: root.options
        textRole: "name"
        valueRole: "id"
        selectedValue: root.selectedValue
        onActivated: root.activated(currentValue)
    }
}
