import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Egress

// Every machine on the tailnet: how this device reaches it (direct or through a DERP relay) and,
// where Egress shares stats, what it is doing right now.
ScrollView {
    id: root
    contentWidth: availableWidth
    // The scroll bar sits in the page margin instead of over the content.
    readonly property bool scrolls: true
    rightPadding: 16
    clip: true

    readonly property var fleet: Monitor.fleet
    readonly property bool tailscale: Monitor.tailscale.running === true
    property string hoveredKey

    Component.onCompleted: fleet.watching = true
    Component.onDestruction: fleet.watching = false

    function linkText(link, relay) {
        switch (link) {
        case "self": return "This device"
        case "direct": return "Direct"
        case "relay": return relay ? "Relay · " + relay : "Relayed"
        case "idle": return "Idle"
        default: return "Offline"
        }
    }
    function linkTint(link) {
        switch (link) {
        case "self": return Theme.accent
        case "direct": return Theme.green
        case "relay": return Theme.orange
        default: return Theme.secondary
        }
    }

    ColumnLayout {
        width: root.availableWidth
        spacing: 22

        PageHeader {
            title: "Machines"
            subtitle: root.tailscale ? (Monitor.tailscale.peersTotal + 1) + " on " + (Monitor.tailscale.tailnet || "your tailnet")
                                       + (root.fleet.sharingCount ? " · " + root.fleet.sharingCount + " sharing stats" : "")
                                     : "Needs Tailscale"
        }

        Banner {
            visible: !root.tailscale
            tint: Theme.download
            iconName: "brand-tailscale"
            title: Monitor.tailscale.available ? "Tailscale isn't running" : "Tailscale isn't installed"
            detail: "Machines are found through your tailnet. Start Tailscale on this device to see the others."
        }

        // ---------------------------------------------------------------- topology
        Card {
            visible: root.tailscale
            Layout.fillWidth: true
            title: "Tailnet"
            detail: Monitor.tailscale.peersDirect + " direct · " + Monitor.tailscale.peersOnline + " online"

            RowLayout {
                Layout.fillWidth: true
                spacing: 16
                RowLayout { spacing: 6; Rectangle { width: 14; height: 2; color: Theme.green } Text { text: "Direct"; color: Theme.secondary; font.pixelSize: Theme.caption } }
                RowLayout { spacing: 6; Rectangle { width: 14; height: 2; color: Theme.orange } Text { text: "Through a DERP relay"; color: Theme.secondary; font.pixelSize: Theme.caption } }
                RowLayout { spacing: 6; Rectangle { width: 14; height: 1; color: Theme.outline } Text { text: "Idle or offline"; color: Theme.secondary; font.pixelSize: Theme.caption } }
            }

            Topology {
                id: topo
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(300, Math.min(520, 140 + root.fleet.graph.length * 30))
                nodes: root.fleet.graph
                hovered: root.hoveredKey
                peerSize: Qt.size(156, 44)
                directColor: Theme.green
                relayColor: Theme.orange
                idleColor: Theme.outline

                Repeater {
                    model: root.fleet.graph
                    delegate: Rectangle {
                        id: nodeCard
                        required property var modelData
                        readonly property rect r: topo.layout[modelData.key] ?? Qt.rect(0, 0, 0, 0)
                        readonly property bool derp: modelData.kind === "derp"
                        readonly property bool self: modelData.kind === "self"
                        readonly property bool off: modelData.link === "offline"
                        x: r.x; y: r.y; width: r.width; height: r.height
                        radius: derp ? height / 2 : Theme.radius
                        color: derp ? Qt.tint(Theme.surface, Theme.tint(Theme.orange, Theme.dark ? 0.2 : 0.14)) : Theme.surface
                        border.color: self ? Theme.accent : derp ? Theme.tint(Theme.orange, 0.5) : Theme.separator
                        border.width: self ? 1.5 : 1
                        opacity: off ? 0.55 : 1
                        HoverHandler { onHoveredChanged: root.hoveredKey = hovered ? nodeCard.modelData.key : (root.hoveredKey === nodeCard.modelData.key ? "" : root.hoveredKey) }

                        Text {
                            visible: nodeCard.derp
                            anchors.centerIn: parent
                            text: nodeCard.modelData.label ?? ""
                            color: Theme.orange
                            font.pixelSize: Theme.caption
                            font.weight: Font.DemiBold
                        }
                        RowLayout {
                            visible: !nodeCard.derp
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8
                            Icon { iconName: Theme.osIcon(nodeCard.modelData.os); color: Theme.label; size: 16 }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 0
                                Text { Layout.fillWidth: true; text: nodeCard.modelData.label ?? ""; color: Theme.label; font.pixelSize: Theme.body; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                RowLayout {
                                    spacing: 5
                                    StatusDot { tint: root.linkTint(nodeCard.self ? "self" : nodeCard.modelData.link); width: 6; height: 6; radius: 3 }
                                    Text {
                                        text: nodeCard.self ? "This device" : root.linkText(nodeCard.modelData.link, "") + (nodeCard.modelData.sharing ? " · sharing" : "")
                                        color: Theme.secondary
                                        font.pixelSize: Theme.caption
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // ---------------------------------------------------------------- sharing
        Card {
            Layout.fillWidth: true
            title: "Share this device"
            detail: root.fleet.shareState
            RowLayout {
                Layout.fillWidth: true
                spacing: 12
                Switch {
                    checked: root.fleet.sharing
                    onToggled: root.fleet.sharing = checked
                    Accessible.name: "Share this device's stats with my tailnet"
                }
                Text {
                    Layout.fillWidth: true
                    text: "Lets your other machines show this one's traffic, VPN and top apps here. Read-only, served only on the Tailscale address. On servers, run  egress --headless."
                    color: Theme.secondary
                    font.pixelSize: Theme.caption
                    wrapMode: Text.WordWrap
                }
            }
        }

        // ---------------------------------------------------------------- machine cards
        GridLayout {
            Layout.fillWidth: true
            columns: Math.max(1, Math.floor((root.availableWidth + 16) / 340))
            columnSpacing: 16
            rowSpacing: 16
            Repeater {
                model: root.fleet.machines
                delegate: Rectangle {
                    id: card
                    required property string name
                    required property string os
                    required property string ip
                    required property bool self
                    required property bool online
                    required property bool sharing
                    required property string link
                    required property string relay
                    required property real rxRate
                    required property real txRate
                    required property var rxHistory
                    required property var txHistory
                    required property string network
                    required property string tunnel
                    required property bool tunnelActive
                    required property string exit
                    required property string exitIso
                    required property string apps
                    required property int bypass
                    required property int conns
                    Layout.fillWidth: true
                    Layout.preferredWidth: 1
                    Layout.alignment: Qt.AlignTop
                    implicitHeight: body.implicitHeight + 28
                    radius: Theme.radius
                    color: Theme.surface
                    border.color: Theme.separator
                    opacity: online ? 1 : 0.6

                    ColumnLayout {
                        id: body
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 10
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Rectangle {
                                Layout.preferredWidth: 32
                                Layout.preferredHeight: 32
                                radius: Theme.innerRadius
                                color: Theme.tint(Theme.label, 0.06)
                                Icon { anchors.centerIn: parent; iconName: Theme.osIcon(card.os); color: Theme.label; size: 18 }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 0
                                Text { Layout.fillWidth: true; text: card.name; color: Theme.label; font.pixelSize: Theme.body; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                Text { Layout.fillWidth: true; text: card.ip; color: Theme.secondary; font.pixelSize: Theme.caption; font.features: Theme.tabular; elide: Text.ElideRight }
                            }
                            Chip { text: root.linkText(card.link, card.relay); tint: root.linkTint(card.link) }
                        }

                        // Live numbers (shared by Egress on that machine)
                        ColumnLayout {
                            visible: card.sharing
                            Layout.fillWidth: true
                            spacing: 8
                            RowLayout {
                                spacing: 18
                                ColumnLayout {
                                    spacing: 0
                                    Text { text: "Download"; color: Theme.secondary; font.pixelSize: Theme.caption }
                                    Text { text: Theme.rateZero(card.rxRate); color: Theme.label; font.pixelSize: 15; font.weight: Font.DemiBold; font.features: Theme.tabular }
                                }
                                ColumnLayout {
                                    spacing: 0
                                    Text { text: "Upload"; color: Theme.secondary; font.pixelSize: Theme.caption }
                                    Text { text: Theme.rateZero(card.txRate); color: Theme.label; font.pixelSize: 15; font.weight: Font.DemiBold; font.features: Theme.tabular }
                                }
                                ColumnLayout {
                                    spacing: 0
                                    Text { text: "Connections"; color: Theme.secondary; font.pixelSize: Theme.caption }
                                    Text { text: card.conns; color: Theme.label; font.pixelSize: 15; font.weight: Font.DemiBold; font.features: Theme.tabular }
                                }
                            }
                            Sparkline {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 44
                                capacity: 60
                                values: card.rxHistory
                                values2: card.txHistory
                                color: Theme.download
                                color2: Theme.upload
                            }
                            GridLayout {
                                Layout.fillWidth: true
                                columns: 2
                                columnSpacing: 10
                                rowSpacing: 3
                                Text { text: "Network"; color: Theme.tertiary; font.pixelSize: Theme.caption }
                                Text { Layout.fillWidth: true; text: card.network || "—"; color: Theme.secondary; font.pixelSize: Theme.caption; elide: Text.ElideRight }
                                Text { text: "VPN"; color: Theme.tertiary; font.pixelSize: Theme.caption }
                                Text { Layout.fillWidth: true; text: card.tunnelActive ? card.tunnel : "None"; color: card.tunnelActive ? Theme.purple : Theme.secondary; font.pixelSize: Theme.caption; elide: Text.ElideRight }
                                Text { text: "Exit"; color: Theme.tertiary; font.pixelSize: Theme.caption }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 5
                                    Flag { iso: card.exitIso; size: 12 }
                                    Text { Layout.fillWidth: true; text: card.exit || "—"; color: Theme.secondary; font.pixelSize: Theme.caption; elide: Text.ElideRight }
                                }
                                Text { text: "Top apps"; color: Theme.tertiary; font.pixelSize: Theme.caption }
                                Text { Layout.fillWidth: true; text: card.apps || "—"; color: Theme.secondary; font.pixelSize: Theme.caption; elide: Text.ElideRight }
                            }
                            RowLayout {
                                visible: card.bypass > 0
                                spacing: 6
                                Icon { iconName: "shield-alert"; color: Theme.red; size: 14 }
                                Text { text: card.bypass + (card.bypass === 1 ? " app bypasses the VPN" : " apps bypass the VPN"); color: Theme.red; font.pixelSize: Theme.caption; font.weight: Font.Medium }
                            }
                        }
                        Text {
                            visible: !card.sharing
                            Layout.fillWidth: true
                            text: card.online ? "Not sharing stats. Open Egress there and turn on sharing, or run it with --headless."
                                              : "Offline"
                            color: Theme.secondary
                            font.pixelSize: Theme.caption
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }
        }
        Item { Layout.preferredHeight: 4 }
    }
}
