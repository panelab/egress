import QtQuick
import QtQuick.Layouts

// Column title that sorts its model; click again to flip the order.
Text {
    id: root
    required property var model
    property string role
    property string label
    property bool alignRight: false

    readonly property bool current: model.sortBy === role
    horizontalAlignment: alignRight ? Text.AlignRight : Text.AlignLeft
    text: current ? label + (model.descending ? "  ↓" : "  ↑") : label
    color: current ? Theme.label : Theme.secondary
    font.pixelSize: Theme.caption
    font.weight: Font.DemiBold
    elide: Text.ElideRight
    Accessible.role: Accessible.ColumnHeader
    Accessible.name: label

    TapHandler {
        onTapped: {
            if (root.current) {
                root.model.descending = !root.model.descending
            } else {
                root.model.descending = root.alignRight // numbers: biggest first
                root.model.sortBy = root.role
            }
        }
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
}
