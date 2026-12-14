import QtQuick
import QtQuick.Controls

// Segmented control (macOS style): a recessed track with the selected segment raised.
// `options`: [{ label, icon? , value }]. Icon-only segments need `label` for accessibility.
Rectangle {
    id: root
    property var options: []
    property var value
    property bool iconOnly: false
    signal activated(var value)

    implicitHeight: 24
    implicitWidth: row.implicitWidth + 4
    radius: 7
    color: Theme.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.06)

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 0
        Repeater {
            model: root.options
            delegate: AbstractButton {
                id: seg
                required property var modelData
                readonly property bool current: root.value === modelData.value
                implicitHeight: 20
                implicitWidth: root.iconOnly ? 30 : Math.max(36, label.implicitWidth + 18)
                hoverEnabled: true
                focusPolicy: Qt.TabFocus
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.label
                Accessible.checked: current
                ToolTip.visible: root.iconOnly && hovered
                ToolTip.delay: 600
                ToolTip.text: modelData.label
                onClicked: root.activated(modelData.value)
                background: Rectangle {
                    radius: 5
                    color: seg.current ? (Theme.dark ? Qt.rgba(1, 1, 1, 0.16) : "white") : (seg.hovered ? Theme.hover : "transparent")
                    border.width: seg.visualFocus ? 2 : (seg.current && !Theme.dark ? 0.5 : 0)
                    border.color: seg.visualFocus ? Theme.accent : Qt.rgba(0, 0, 0, 0.08)
                }
                contentItem: Item {
                    Icon {
                        visible: root.iconOnly
                        anchors.centerIn: parent
                        iconName: seg.modelData.icon ?? ""
                        size: 14
                        color: seg.current ? Theme.label : Theme.secondary
                    }
                    Text {
                        id: label
                        visible: !root.iconOnly
                        anchors.centerIn: parent
                        text: seg.modelData.label
                        color: seg.current ? Theme.label : Theme.secondary
                        font.pixelSize: Theme.caption
                        font.weight: seg.current ? Font.DemiBold : Font.Medium
                    }
                }
            }
        }
    }
}
