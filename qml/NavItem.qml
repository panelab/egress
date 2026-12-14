import QtQuick
import QtQuick.Controls

// Source-list row: icon + label, rounded selection inset from the sidebar edge.
AbstractButton {
    id: root
    property string iconName
    property bool selected: false
    property string badge

    implicitHeight: 28
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    Accessible.role: Accessible.PageTab
    Accessible.name: badge.length ? text + ", " + badge : text

    background: Rectangle {
        radius: Theme.innerRadius
        color: root.selected ? Theme.selection : root.hovered ? Theme.hover : "transparent"
        border.width: root.visualFocus ? 2 : 0
        border.color: Theme.accent
    }
    contentItem: Row {
        leftPadding: 8
        spacing: 8
        Icon {
            anchors.verticalCenter: parent.verticalCenter
            iconName: root.iconName
            color: root.selected ? Theme.accent : Theme.secondary
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.text
            color: Theme.label
            font.pixelSize: Theme.body
            font.weight: root.selected ? Font.DemiBold : Font.Normal
        }
    }
    // Count badge (e.g. apps bypassing the VPN), right-aligned like Mail's unread count.
    Rectangle {
        visible: root.badge.length > 0
        anchors.right: parent.right
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        implicitWidth: Math.max(18, badgeText.implicitWidth + 10)
        implicitHeight: 16
        radius: 8
        color: Theme.red
        Text {
            id: badgeText
            anchors.centerIn: parent
            text: root.badge
            color: "white"
            font.pixelSize: 10
            font.weight: Font.Bold
            font.features: Theme.tabular
        }
    }
}
