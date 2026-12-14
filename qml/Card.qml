import QtQuick
import QtQuick.Layouts

// Grouped surface with an optional heading above it (platform settings style).
ColumnLayout {
    id: root
    property string title
    property string detail
    property int padding: 14
    default property alias content: body.data

    spacing: 8

    RowLayout {
        visible: root.title.length > 0
        Layout.fillWidth: true
        Layout.leftMargin: 2
        Layout.rightMargin: 2
        Text { text: root.title; color: Theme.label; font.pixelSize: Theme.body; font.weight: Font.DemiBold }
        Item { Layout.fillWidth: true }
        Text { text: root.detail; color: Theme.secondary; font.pixelSize: Theme.caption; font.features: Theme.tabular }
    }
    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        implicitHeight: body.implicitHeight + root.padding * 2
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.separator
        ColumnLayout {
            id: body
            anchors.fill: parent
            anchors.margins: root.padding
            spacing: 10
        }
    }
}
