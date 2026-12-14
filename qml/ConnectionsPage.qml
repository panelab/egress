import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Egress

// Every open socket: app, remote host, country, port, state and the route it takes.
ColumnLayout {
    id: root
    spacing: 12
    readonly property var model: Monitor.connections
    readonly property var cols: [150, 64, 72, 56, 104, 110] // app, proto, country, port, state, route
    readonly property bool showProto: width >= 820
    readonly property bool showState: width >= 720

    PageHeader {
        title: "Connections"
        subtitle: root.model.count + " shown"
        CheckBox {
            text: "Hide listening and loopback"
            checked: root.model.hideLocal
            onToggled: root.model.hideLocal = checked
        }
        TextField {
            Layout.preferredWidth: 220
            placeholderText: "Search app, host, IP or state"
            onTextChanged: filterDelay.restart()
            Timer {
                id: filterDelay
                interval: 150
                onTriggered: root.model.filterText = parent.text
            }
        }
    }

    Text {
        visible: !Monitor.connectionsSupported
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        text: "This system doesn't let apps list connections (Android 10 and later). Interfaces, DNS and VPN details still work."
        color: Theme.orange
        font.pixelSize: Theme.caption
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.separator
        clip: true

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 1
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.preferredHeight: 32
                Layout.leftMargin: 14
                Layout.rightMargin: 14
                spacing: 12
                SortHeader { model: root.model; role: "process"; label: "App"; Layout.preferredWidth: root.cols[0] }
                SortHeader { model: root.model; role: "remote"; label: "Remote"; Layout.fillWidth: true; Layout.preferredWidth: 0; Layout.minimumWidth: 160 }
                SortHeader { model: root.model; role: "country"; label: "Country"; Layout.preferredWidth: root.cols[2] }
                SortHeader { model: root.model; role: "port"; label: "Port"; alignRight: true; Layout.preferredWidth: root.cols[3] }
                SortHeader { model: root.model; role: "proto"; label: "Protocol"; visible: root.showProto; Layout.preferredWidth: root.cols[1] }
                SortHeader { model: root.model; role: "state"; label: "State"; visible: root.showState; Layout.preferredWidth: root.cols[4] }
                SortHeader { model: root.model; role: "via"; label: "Route"; Layout.preferredWidth: root.cols[5] }
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.separator }

            ListView {
                id: list
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                reuseItems: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.model
                ScrollBar.vertical: ScrollBar {}

                delegate: Rectangle {
                    id: r
                    required property string process
                    required property string proto
                    required property string local
                    required property string remote
                    required property var port
                    required property string host
                    required property string state
                    required property string scope
                    required property string via
                    required property string country

                    width: list.width
                    height: 30
                    color: hover.hovered ? Theme.hover : "transparent"
                    HoverHandler { id: hover }
                    ToolTip.visible: hover.hovered && r.host.length > 0
                    ToolTip.delay: 600
                    ToolTip.text: r.host + "\n" + r.remote

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 12
                        Text {
                            Layout.preferredWidth: root.cols[0]
                            text: r.process
                            color: Theme.label
                            font.pixelSize: Theme.body
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 0 // same basis as the header: columns stay aligned
                            Layout.minimumWidth: 160
                            text: r.remote ? (r.host || r.remote) : "Listening on " + r.local
                            color: r.remote ? Theme.label : Theme.secondary
                            font.pixelSize: Theme.body
                            font.features: Theme.tabular
                            elide: Text.ElideMiddle
                        }
                        RowLayout {
                            Layout.fillWidth: false
                            Layout.preferredWidth: root.cols[2]
                            Layout.maximumWidth: root.cols[2]
                            spacing: 6
                            Flag { iso: r.country; size: 14 }
                            Icon {
                                visible: !r.country && (r.scope === "lan" || r.scope === "tailscale")
                                iconName: r.scope === "tailscale" ? "brand-tailscale" : "home"
                                size: 13
                                color: r.scope === "tailscale" ? Theme.purple : Theme.secondary
                            }
                            Text {
                                Layout.fillWidth: true
                                text: r.country || (r.scope === "lan" ? "LAN" : r.scope === "tailscale" ? "Tailnet" : "")
                                color: Theme.secondary
                                font.pixelSize: Theme.body
                                elide: Text.ElideRight
                            }
                        }
                        Text {
                            Layout.preferredWidth: root.cols[3]
                            horizontalAlignment: Text.AlignRight
                            text: r.port
                            color: Theme.secondary
                            font.pixelSize: Theme.body
                            font.features: Theme.tabular
                        }
                        Text {
                            visible: root.showProto
                            Layout.preferredWidth: root.cols[1]
                            text: r.proto
                            color: Theme.secondary
                            font.pixelSize: Theme.body
                        }
                        RowLayout {
                            visible: root.showState
                            Layout.fillWidth: false // nested layouts fill by default; keep the column fixed
                            Layout.preferredWidth: root.cols[4]
                            Layout.maximumWidth: root.cols[4]
                            spacing: 6
                            StatusDot { tint: r.state === "ESTABLISHED" ? Theme.green : r.state === "LISTEN" ? Theme.download : Theme.tertiary; visible: r.state.length > 0 }
                            Text {
                                Layout.fillWidth: true
                                text: r.state.charAt(0) + r.state.slice(1).toLowerCase().replace("_", " ")
                                color: Theme.secondary
                                font.pixelSize: Theme.body
                                elide: Text.ElideRight
                            }
                        }
                        Text {
                            Layout.preferredWidth: root.cols[5]
                            text: r.via
                            color: r.scope === "tailscale" || r.via === "Tailscale" ? Theme.purple : Theme.secondary
                            font.pixelSize: Theme.body
                            elide: Text.ElideRight
                        }
                    }
                    Rectangle {
                        anchors.bottom: parent.bottom
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 14
                        height: 1
                        color: Theme.separator
                    }
                }
            }
        }
    }
}
