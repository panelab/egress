import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Egress

ColumnLayout {
    id: root
    spacing: 12

    PageHeader {
        title: "Interfaces"
        subtitle: Monitor.interfaces.count + " active"
    }

    ListView {
        id: list
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        spacing: 12
        reuseItems: true
        model: Monitor.interfaces
        ScrollBar.vertical: ScrollBar {}

        delegate: Rectangle {
            id: row
            required property string name
            required property string label
            required property string kind
            required property string provider
            required property string addresses
            required property bool isRoute
            required property real rxRate
            required property real txRate
            required property real rxTotal
            required property real txTotal
            required property var rxHistory
            required property var txHistory

            width: list.width
            height: 104
            radius: Theme.radius
            color: Theme.surface
            border.color: Theme.separator

            RowLayout {
                id: cardRow
                anchors.fill: parent
                anchors.margins: 16
                spacing: 20

                Rectangle {
                    Layout.alignment: Qt.AlignTop
                    Layout.preferredWidth: 32
                    Layout.preferredHeight: 32
                    radius: Theme.innerRadius
                    readonly property color tint: Theme.kindColor(row.kind)
                    color: Qt.rgba(tint.r, tint.g, tint.b, Theme.dark ? 0.2 : 0.12)
                    Icon {
                        anchors.centerIn: parent
                        iconName: row.kind === "wifi" ? "wifi" : (row.kind === "vpn" || row.kind === "tailscale") ? "shield" : "interfaces"
                        color: parent.tint
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.preferredWidth: 0
                    Layout.minimumWidth: 140
                    Layout.alignment: Qt.AlignTop
                    spacing: 4
                    RowLayout {
                        spacing: 8
                        Text { text: row.label; color: Theme.label; font.pixelSize: 15; font.weight: Font.DemiBold }
                        Text { text: row.name; color: Theme.secondary; font.pixelSize: Theme.body; visible: row.name !== row.label }
                    }
                    RowLayout {
                        spacing: 6
                        Chip { text: row.provider || Theme.kindLabel(row.kind); tint: Theme.kindColor(row.kind) }
                        Chip { visible: row.isRoute; text: "Internet traffic"; tint: Theme.green }
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: row.addresses || "No address"
                        color: Theme.secondary
                        font.pixelSize: Theme.caption
                        font.features: Theme.tabular
                        elide: Text.ElideRight
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: false
                    Layout.alignment: Qt.AlignTop
                    spacing: 3
                    RowLayout {
                        spacing: 6
                        StatusDot { tint: Theme.download }
                        Text { text: Theme.rateZero(row.rxRate); color: Theme.label; font.pixelSize: Theme.body; font.features: Theme.tabular }
                    }
                    RowLayout {
                        spacing: 6
                        StatusDot { tint: Theme.upload }
                        Text { text: Theme.rateZero(row.txRate); color: Theme.label; font.pixelSize: Theme.body; font.features: Theme.tabular }
                    }
                    Text {
                        text: Theme.bytes(row.rxTotal) + " in · " + Theme.bytes(row.txTotal) + " out"
                        color: Theme.secondary
                        font.pixelSize: Theme.caption
                        font.features: Theme.tabular
                    }
                }
                Sparkline {
                    Layout.fillHeight: true
                    Layout.minimumWidth: 80
                    Layout.preferredWidth: Math.round(Math.max(120, Math.min(360, cardRow.width * 0.28)))
                    values: row.rxHistory
                    values2: row.txHistory
                    color: Theme.download
                    color2: Theme.upload
                }
            }
        }
    }
}
