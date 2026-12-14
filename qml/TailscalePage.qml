import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Egress

ColumnLayout {
    id: root
    spacing: 12
    readonly property var ts: Monitor.tailscale

    PageHeader {
        title: "Tailscale"
        subtitle: root.ts.running ? (root.ts.tailnet ?? "") : ""
        RowLayout {
            visible: !!root.ts.available
            spacing: 6
            StatusDot { tint: root.ts.running ? Theme.green : Theme.orange }
            Text { text: (root.ts.state ?? "") + (root.ts.version ? " · v" + root.ts.version : ""); color: Theme.secondary; font.pixelSize: Theme.caption }
        }
    }

    Text {
        visible: !root.ts.available
        text: "Tailscale isn't installed. Install it to see your tailnet here."
        color: Theme.secondary
        font.pixelSize: Theme.body
    }

    // Summary as one grouped row of facts
    Rectangle {
        visible: !!root.ts.running
        Layout.fillWidth: true
        implicitHeight: facts.implicitHeight + 28
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.separator
        RowLayout {
            id: facts
            anchors.fill: parent
            anchors.margins: 14
            spacing: 0
            Repeater {
                model: [
                    { label: "This device", value: (root.ts.selfName ?? "") + "  " + (root.ts.selfIp ?? "") },
                    { label: "Exit node", value: root.ts.exitNode || "None, internet goes direct" },
                    { label: "Peers online", value: (root.ts.peersOnline ?? 0) + " of " + (root.ts.peersTotal ?? 0) },
                    { label: "Direct connections", value: String(root.ts.peersDirect ?? 0) },
                    { label: "MagicDNS", value: root.ts.magicDns ? (root.ts.magicDnsSuffix ?? "On") : "Off" }
                ]
                delegate: RowLayout {
                    required property int index
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.minimumWidth: 0
                    spacing: 14
                    Rectangle { visible: index > 0; Layout.preferredWidth: 1; Layout.fillHeight: true; color: Theme.separator }
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 2
                        Text { text: modelData.label; color: Theme.secondary; font.pixelSize: Theme.caption }
                        Text {
                            Layout.fillWidth: true
                            text: modelData.value
                            color: Theme.label
                            font.pixelSize: Theme.body
                            font.weight: Font.DemiBold
                            font.features: Theme.tabular
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        visible: !!root.ts.running
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.separator
        clip: true

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            reuseItems: true
            model: Monitor.peers
            ScrollBar.vertical: ScrollBar {}

            delegate: Rectangle {
                id: p
                required property string name
                required property string os
                required property string ip
                required property bool online
                required property string connection
                required property bool isExitNode
                required property bool exitNodeOption
                required property real rx
                required property real tx

                width: list.width
                height: 48
                color: hover.hovered ? Theme.hover : "transparent"
                HoverHandler { id: hover }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 12
                    Rectangle {
                        Layout.preferredWidth: 30
                        Layout.preferredHeight: 30
                        radius: Theme.innerRadius
                        color: Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.04)
                        Icon { anchors.centerIn: parent; iconName: "laptop"; color: p.online ? Theme.label : Theme.tertiary }
                        StatusDot {
                            anchors.left: parent.left
                            anchors.bottom: parent.bottom
                            anchors.leftMargin: -2
                            anchors.bottomMargin: -2
                            width: 9; height: 9; radius: 4.5
                            tint: p.online ? Theme.green : Theme.tertiary
                            border.width: 1.5
                            border.color: Theme.surface
                        }
                    }
                    ColumnLayout {
                        Layout.preferredWidth: 200
                        spacing: 0
                        Text { text: p.name; color: p.online ? Theme.label : Theme.secondary; font.pixelSize: Theme.body; font.weight: Font.DemiBold; elide: Text.ElideRight; Layout.fillWidth: true }
                        Text { text: p.os + " · " + p.ip; color: Theme.secondary; font.pixelSize: Theme.caption; font.features: Theme.tabular }
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 100
                        text: p.connection.charAt(0).toUpperCase() + p.connection.slice(1)
                        color: p.connection.startsWith("direct") ? Theme.green : p.connection.startsWith("relay") ? Theme.orange : Theme.secondary
                        font.pixelSize: Theme.body
                        font.features: Theme.tabular
                        elide: Text.ElideRight
                    }
                    Chip { visible: p.isExitNode; text: "Exit node"; tint: Theme.green }
                    Chip { visible: p.exitNodeOption && !p.isExitNode; text: "Offers exit"; tint: Theme.secondary }
                    Text {
                        Layout.preferredWidth: 140
                        horizontalAlignment: Text.AlignRight
                        text: p.rx + p.tx > 0 ? Theme.bytes(p.rx) + " in · " + Theme.bytes(p.tx) + " out" : ""
                        color: Theme.secondary
                        font.pixelSize: Theme.caption
                        font.features: Theme.tabular
                    }
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 56
                    height: 1
                    color: Theme.separator
                }
            }
        }
    }

    Item { visible: !root.ts.running; Layout.fillHeight: true }
}
