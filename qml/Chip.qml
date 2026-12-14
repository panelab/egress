import QtQuick

// Small status label: tinted text on a faint tint, sentence case.
Rectangle {
    id: root
    property alias text: label.text
    property color tint: Theme.secondary

    implicitWidth: label.implicitWidth + 12
    implicitHeight: 18
    radius: height / 2
    color: Qt.rgba(tint.r, tint.g, tint.b, Theme.dark ? 0.18 : 0.12)
    clip: true

    Text {
        id: label
        anchors.verticalCenter: parent.verticalCenter
        x: 6
        width: Math.min(implicitWidth, root.width - 12)
        elide: Text.ElideRight
        color: root.tint
        font.pixelSize: Theme.caption
        font.weight: Font.Medium
    }
}
