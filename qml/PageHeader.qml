import QtQuick
import QtQuick.Layouts

// Title row that sits in the (transparent) title bar area; extra controls go on the right.
RowLayout {
    property string title
    property string subtitle
    default property alias trailing: tail.data

    Layout.fillWidth: true
    Layout.preferredHeight: 52
    spacing: 10

    Text {
        text: parent.title
        color: Theme.label
        font.pixelSize: Theme.title
        font.weight: Font.Bold
    }
    Text {
        Layout.alignment: Qt.AlignBaseline
        text: parent.subtitle
        color: Theme.secondary
        font.pixelSize: Theme.body
        font.features: Theme.tabular
        visible: text.length > 0
    }
    Item { Layout.fillWidth: true }
    RowLayout { id: tail; spacing: 10 }
}
