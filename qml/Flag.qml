import QtQuick

// Round country flag (circle-flags, SVG). `iso` is an ISO 3166 alpha-2 code; unknown codes get a
// neutral disc. A hairline ring keeps white flags visible on light surfaces.
Item {
    id: root
    property string iso
    property int size: 16
    readonly property string code: iso.length === 2 ? iso.toLowerCase() : "xx"

    implicitWidth: size
    implicitHeight: size
    visible: iso.length > 0

    Image {
        anchors.fill: parent
        source: "flags/" + root.code + ".svg"
        sourceSize: Qt.size(root.size, root.size)
        smooth: true
        onStatusChanged: if (status === Image.Error) source = "flags/xx.svg"
    }
    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: "transparent"
        border.width: 0.5
        border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.12)
    }
}
