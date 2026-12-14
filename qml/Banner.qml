import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Inline alert: tinted surface, icon, title + detail, optional action. Color is never the only
// cue: the icon and title carry the state too.
Rectangle {
    id: root
    property color tint: Theme.red
    property string iconName: "shield-alert"
    property string title
    property string detail
    property string action
    signal actionTriggered

    Layout.fillWidth: true
    implicitHeight: content.implicitHeight + 24
    radius: Theme.radius
    color: Theme.tint(tint, Theme.dark ? 0.14 : 0.08)
    border.color: Theme.tint(tint, Theme.dark ? 0.35 : 0.25)

    RowLayout {
        id: content
        anchors.fill: parent
        anchors.margins: 12
        anchors.leftMargin: 14
        spacing: 12
        Icon { iconName: root.iconName; color: root.tint; size: 18; Layout.alignment: Qt.AlignTop }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text { Layout.fillWidth: true; text: root.title; color: Theme.label; font.pixelSize: Theme.body; font.weight: Font.DemiBold; wrapMode: Text.WordWrap }
            Text { Layout.fillWidth: true; visible: text.length > 0; text: root.detail; color: Theme.secondary; font.pixelSize: Theme.caption; wrapMode: Text.WordWrap }
        }
        Button {
            visible: root.action.length > 0
            text: root.action
            onClicked: root.actionTriggered()
        }
    }
}
