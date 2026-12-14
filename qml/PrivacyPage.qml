import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Shapes
import Egress

// VPN status, the path traffic takes, apps that go around the tunnel, and the leak test.
ScrollView {
    id: root
    contentWidth: availableWidth
    // The scroll bar sits in the page margin instead of over the content.
    readonly property bool scrolls: true
    rightPadding: 16
    clip: true

    readonly property bool vpn: Monitor.tunnel.active === true
    readonly property string vpnName: Monitor.tunnel.label ?? ""
    readonly property var leak: Monitor.leakTest
    readonly property var dnsStep: (leak.steps.find(s => s.id === "dns")) ?? ({})
    readonly property string resolverText: {
        if (leak.resolvers.length > 0) {
            const orgs = []
            for (const r of leak.resolvers) if (orgs.indexOf(r.org) < 0) orgs.push(r.org)
            return orgs.slice(0, 2).join(", ") + (orgs.length > 2 ? " +" + (orgs.length - 2) : "")
        }
        const names = []
        for (const d of Monitor.dns) if (!d.scope && names.indexOf(d.name) < 0) names.push(d.name)
        return names.length ? names.slice(0, 2).join(", ") : "—"
    }

    // `--leak-test` opens this page and runs the test (scripts, screenshots)
    Component.onCompleted: if (Qt.application.arguments.indexOf("--leak-test") >= 0 && !leak.verdict) leak.run()

    component Separator: Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.separator }

    // One stop on the path diagram.
    component Stop: Rectangle {
        id: stop
        property string iconName
        property string caption
        property string value
        property string detail
        property color tint: Theme.secondary
        property bool dim: false
        property string flagIso
        width: 150
        height: 76
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.separator
        opacity: dim ? 0.55 : 1
        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 10
            spacing: 3
            RowLayout {
                spacing: 6
                Rectangle {
                    Layout.preferredWidth: 20
                    Layout.preferredHeight: 20
                    radius: 5
                    color: Theme.tint(stop.tint, Theme.dark ? 0.2 : 0.12)
                    Icon { anchors.centerIn: parent; iconName: stop.iconName; color: stop.tint; size: 13 }
                }
                Text { text: stop.caption; color: Theme.secondary; font.pixelSize: Theme.caption }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 5
                Flag { iso: stop.flagIso; size: 14 }
                Text { Layout.fillWidth: true; text: stop.value; color: Theme.label; font.pixelSize: Theme.body; font.weight: Font.DemiBold; elide: Text.ElideRight }
            }
            Text { Layout.fillWidth: true; text: stop.detail; color: Theme.secondary; font.pixelSize: Theme.caption; font.features: Theme.tabular; elide: Text.ElideRight; visible: text.length > 0 }
        }
    }

    ColumnLayout {
        width: root.availableWidth
        spacing: 22

        PageHeader {
            title: "VPN & privacy"
            subtitle: root.vpn ? "All traffic through " + root.vpnName : (Monitor.tunnel.label !== "None" ? "Split tunnel · internet goes direct" : "No VPN carries your traffic")
            Button {
                text: root.leak.running ? "Testing…" : "Run leak test"
                enabled: !root.leak.running
                icon.source: "icons/radar.svg"
                icon.width: 14
                icon.height: 14
                onClicked: root.leak.run()
            }
        }

        Banner {
            visible: Monitor.bypassCount > 0
            tint: Theme.red
            iconName: "shield-alert"
            title: Monitor.bypassCount === 1 ? "1 app is going around " + root.vpnName : Monitor.bypassCount + " apps are going around " + root.vpnName
            detail: "They connect directly over your network, so the VPN doesn't protect that traffic. See the list below."
        }

        // ---------------------------------------------------------------- path diagram
        Card {
            Layout.fillWidth: true
            title: "How your traffic leaves this device"
            detail: root.vpn ? "Through the tunnel" : "Direct"

            Item {
                id: diagram
                Layout.fillWidth: true
                Layout.preferredHeight: laneY + 76 + 52 + 40
                readonly property real stopW: Math.min(180, (width - 4 * 16) / 5)
                // Room above the lane only when the bypass arc is drawn.
                readonly property real laneY: Monitor.bypassCount > 0 ? 56 : 4
                function xAt(i) { return i * (width - stopW) / 4 }

                // Lane connectors (straight, cheap rectangles)
                Repeater {
                    model: 4
                    delegate: Rectangle {
                        required property int index
                        readonly property bool skipped: index === 1 && !root.vpn
                        x: diagram.xAt(index) + diagram.stopW
                        y: diagram.laneY + 38 - height / 2
                        width: diagram.xAt(index + 1) - x
                        height: 2
                        radius: 1
                        color: index >= 1 && index <= 2 && root.vpn ? Theme.purple : Theme.green
                        opacity: skipped ? 0.5 : 1
                    }
                }

                // Bypass arc: network straight to the internet, over the tunnel.
                Shape {
                    anchors.fill: parent
                    visible: Monitor.bypassCount > 0
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: Theme.red
                        strokeWidth: 2
                        fillColor: "transparent"
                        strokeStyle: ShapePath.DashLine
                        dashPattern: [4, 3]
                        startX: diagram.xAt(1) + diagram.stopW / 2
                        startY: diagram.laneY
                        PathCubic {
                            x: diagram.xAt(4) + diagram.stopW / 2
                            y: diagram.laneY
                            control1X: diagram.xAt(1) + diagram.stopW / 2
                            control1Y: 6
                            control2X: diagram.xAt(4) + diagram.stopW / 2
                            control2Y: 6
                        }
                    }
                }
                Chip {
                    visible: Monitor.bypassCount > 0
                    x: (diagram.xAt(1) + diagram.xAt(4) + diagram.stopW) / 2 - width / 2
                    y: 14
                    tint: Theme.red
                    text: Monitor.bypassCount + (Monitor.bypassCount === 1 ? " app bypasses" : " apps bypass")
                }

                // DNS lane: lookups leave from the tunnel (or the network) to the resolvers.
                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: Theme.statusColor(root.dnsStep.status === "fail" ? "fail" : root.dnsStep.status === "pass" ? "pass" : "")
                        strokeWidth: 1.5
                        fillColor: "transparent"
                        strokeStyle: ShapePath.DashLine
                        dashPattern: [3, 3]
                        startX: diagram.xAt(root.vpn ? 2 : 1) + diagram.stopW / 2
                        startY: diagram.laneY + 76
                        PathCubic {
                            x: diagram.xAt(3)
                            y: diagram.laneY + 76 + 52
                            control1X: diagram.xAt(root.vpn ? 2 : 1) + diagram.stopW / 2
                            control1Y: diagram.laneY + 76 + 52
                            control2X: diagram.xAt(3) - 30
                            control2Y: diagram.laneY + 76 + 52
                        }
                    }
                }

                Stop {
                    x: diagram.xAt(0); y: diagram.laneY; width: diagram.stopW
                    iconName: Monitor.osKey === "macos" ? "laptop" : "monitor"
                    caption: "This device"
                    value: Monitor.hostName
                    detail: Monitor.platformName
                }
                Stop {
                    x: diagram.xAt(1); y: diagram.laneY; width: diagram.stopW
                    iconName: Monitor.link.kind === "ethernet" ? "ethernet" : Monitor.link.kind === "cellular" ? "cellular" : "wifi"
                    caption: "Network"
                    value: Monitor.link.label ?? "—"
                    detail: Monitor.link.detail ?? ""
                    tint: Theme.green
                }
                Stop {
                    x: diagram.xAt(2); y: diagram.laneY; width: diagram.stopW
                    iconName: root.vpn ? "lock" : "lock-open"
                    caption: "VPN tunnel"
                    value: root.vpn ? root.vpnName : "Not in use"
                    detail: root.vpn ? (Monitor.tunnel.detail ?? "") : "Traffic skips the tunnel"
                    tint: Theme.purple
                    dim: !root.vpn
                }
                Stop {
                    x: diagram.xAt(3); y: diagram.laneY; width: diagram.stopW
                    iconName: "earth"
                    caption: "Exit"
                    value: Monitor.egress.ip ? (Monitor.egress.country ?? "") : "—"
                    flagIso: Monitor.egress.countryCode ?? ""
                    detail: Monitor.egress.ip ?? ""
                    tint: Theme.download
                }
                Stop {
                    x: diagram.xAt(4); y: diagram.laneY; width: diagram.stopW
                    iconName: "globe"
                    caption: "Internet"
                    value: Monitor.topApps.length ? Monitor.topApps.length + (Monitor.topApps.length === 1 ? " app" : " apps") + " online" : "Sites and services"
                    detail: Monitor.countries.length ? Monitor.countries.length + (Monitor.countries.length === 1 ? " country" : " countries") : ""
                }
                Stop {
                    x: diagram.xAt(3); y: diagram.laneY + 76 + 52 - height / 2; width: diagram.stopW
                    iconName: "dns"
                    caption: "DNS lookups"
                    value: root.resolverText
                    detail: root.dnsStep.status === "pass" ? "Through the VPN" : root.dnsStep.status === "fail" ? "Leaking" : (root.leak.verdict.length ? "" : "Run the leak test to check")
                    tint: Theme.statusColor(root.dnsStep.status === "fail" ? "fail" : root.dnsStep.status === "pass" ? "pass" : "info")
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: root.availableWidth > 940 ? 2 : 1
            columnSpacing: 20
            rowSpacing: 22

            // ------------------------------------------------------------ leak test
            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                title: "Leak test"
                detail: root.leak.running ? "Running…" : root.leak.verdict.length ? "Checked at " + Qt.formatTime(root.leak.ranAt, "h:mm") : ""

                RowLayout {
                    Layout.fillWidth: true
                    visible: root.leak.verdict.length > 0
                    spacing: 10
                    Icon {
                        iconName: root.leak.verdict === "pass" ? "shield-check" : root.leak.verdict === "info" ? "shield" : "shield-x"
                        color: Theme.statusColor(root.leak.verdict)
                        size: 22
                    }
                    Text {
                        Layout.fillWidth: true
                        text: root.leak.summary
                        color: Theme.label
                        font.pixelSize: Theme.body
                        font.weight: Font.DemiBold
                        wrapMode: Text.WordWrap
                    }
                }
                Separator { visible: root.leak.verdict.length > 0 }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.leak.steps.length === 0
                    spacing: 10
                    Text {
                        Layout.fillWidth: true
                        text: "Checks your public IPv4 and IPv6 addresses, which resolvers answer your DNS lookups, whether the exit matches your VPN's location, and whether any app goes around the tunnel."
                        color: Theme.secondary
                        font.pixelSize: Theme.body
                        wrapMode: Text.WordWrap
                        lineHeight: 1.15
                    }
                    Text {
                        Layout.fillWidth: true
                        text: "Contacts Cloudflare and Mullvad's public leak-test service when you run it."
                        color: Theme.tertiary
                        font.pixelSize: Theme.caption
                        wrapMode: Text.WordWrap
                    }
                    Button { text: "Run leak test"; highlighted: true; onClicked: root.leak.run() }
                }

                Repeater {
                    model: root.leak.steps
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 10
                        Icon {
                            Layout.alignment: Qt.AlignTop
                            Layout.topMargin: 1
                            iconName: Theme.statusIcon(modelData.status)
                            color: Theme.statusColor(modelData.status)
                            RotationAnimator on rotation {
                                running: modelData.status === "running"
                                from: 0; to: 360; duration: 900; loops: Animation.Infinite
                            }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Text { text: modelData.title; color: Theme.label; font.pixelSize: Theme.body; font.weight: Font.Medium }
                            Text {
                                Layout.fillWidth: true
                                visible: text.length > 0
                                text: modelData.status === "running" ? "Checking…" : modelData.detail
                                color: Theme.secondary
                                font.pixelSize: Theme.caption
                                font.features: Theme.tabular
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }
            }

            // ------------------------------------------------------------ bypass list
            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                title: root.vpn ? "Apps bypassing " + root.vpnName : "Apps bypassing the VPN"
                detail: root.vpn ? (Monitor.bypassCount ? Monitor.bypassCount + " right now" : "Watching") : ""

                RowLayout {
                    visible: Monitor.bypassCount === 0
                    Layout.fillWidth: true
                    spacing: 10
                    Icon { iconName: root.vpn ? "shield-check" : "shield"; color: root.vpn ? Theme.green : Theme.tertiary; size: 18 }
                    Text {
                        Layout.fillWidth: true
                        text: root.vpn ? "Every app goes through " + root.vpnName + "."
                                       : "Turn on a VPN that carries all traffic, and any app that connects around it shows up here."
                        color: Theme.secondary
                        font.pixelSize: Theme.body
                        wrapMode: Text.WordWrap
                    }
                }
                Repeater {
                    model: Monitor.bypass
                    delegate: ColumnLayout {
                        required property int index
                        required property string app
                        required property int conns
                        required property real rate
                        required property string dest
                        required property string via
                        required property real since
                        Layout.fillWidth: true
                        spacing: 10
                        Separator { visible: index > 0 }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Icon { iconName: "bypass"; color: Theme.red }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 1
                                Text { Layout.fillWidth: true; text: app; color: Theme.label; font.pixelSize: Theme.body; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                Text {
                                    Layout.fillWidth: true
                                    text: (conns === 1 ? "1 connection" : conns + " connections") + " to " + dest + " · for " + Theme.duration(since)
                                    color: Theme.secondary
                                    font.pixelSize: Theme.caption
                                    font.features: Theme.tabular
                                    elide: Text.ElideRight
                                }
                            }
                            Chip { text: "Direct · " + via; tint: Theme.red }
                        }
                    }
                }
            }
        }

        // ---------------------------------------------------------------- providers
        Card {
            Layout.fillWidth: true
            title: "VPN and overlay apps"
            detail: Monitor.providers.count ? Monitor.providers.count + " found" : ""

            Text {
                visible: Monitor.providers.count === 0
                Layout.fillWidth: true
                text: "No VPN apps or tunnels found."
                color: Theme.secondary
                font.pixelSize: Theme.body
            }
            GridLayout {
                Layout.fillWidth: true
                visible: Monitor.providers.count > 0
                columns: Math.max(1, Math.floor((root.availableWidth - 28) / 280))
                columnSpacing: 10
                rowSpacing: 10
                Repeater {
                    model: Monitor.providers
                    delegate: Rectangle {
                        id: tile
                        required property string name
                        required property bool running
                        required property bool tunnelUp
                        required property bool routing
                        required property string detail
                        required property int connected
                        required property string server
                        required property string location
                        required property string flag
                        required property string icon
                        readonly property string state: routing ? "All traffic" : connected === 1 ? "Connected" : tunnelUp ? "Tunnel up" : connected === 0 ? "Disconnected" : "Running"
                        readonly property color stateTint: routing ? Theme.green : connected === 1 || tunnelUp ? Theme.download : Theme.secondary
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        implicitHeight: tileBody.implicitHeight + 24
                        radius: Theme.innerRadius + 4
                        color: Theme.dark ? Qt.rgba(1, 1, 1, 0.03) : Qt.rgba(0, 0, 0, 0.02)
                        border.color: Theme.separator
                        ColumnLayout {
                            id: tileBody
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 10
                                Rectangle {
                                    Layout.preferredWidth: 30
                                    Layout.preferredHeight: 30
                                    radius: Theme.innerRadius
                                    color: Theme.tint(Theme.label, 0.06)
                                    Icon { anchors.centerIn: parent; iconName: Theme.providerIcon(tile.icon); color: Theme.label; size: 16 }
                                }
                                Text { Layout.fillWidth: true; text: tile.name; color: Theme.label; font.pixelSize: Theme.body; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                Chip { text: tile.state; tint: tile.stateTint }
                            }
                            GridLayout {
                                Layout.fillWidth: true
                                columns: 2
                                columnSpacing: 10
                                rowSpacing: 3
                                Text { text: "Server"; color: Theme.tertiary; font.pixelSize: Theme.caption; visible: tile.server.length > 0 }
                                Text { Layout.fillWidth: true; text: tile.server; color: Theme.secondary; font.pixelSize: Theme.caption; elide: Text.ElideRight; visible: tile.server.length > 0 }
                                Text { text: "Exit"; color: Theme.tertiary; font.pixelSize: Theme.caption; visible: tile.location.length > 0 }
                                RowLayout {
                                    Layout.fillWidth: true
                                    visible: tile.location.length > 0
                                    spacing: 5
                                    Flag { iso: tile.flag; size: 12 }
                                    Text { Layout.fillWidth: true; text: tile.location; color: Theme.secondary; font.pixelSize: Theme.caption; elide: Text.ElideRight }
                                }
                                Text { text: "State"; color: Theme.tertiary; font.pixelSize: Theme.caption }
                                Text { Layout.fillWidth: true; text: tile.detail; color: Theme.secondary; font.pixelSize: Theme.caption; elide: Text.ElideRight }
                            }
                        }
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                text: "Recognises " + Monitor.supportedProviders.join(", ") + ", and unnamed tunnels."
                color: Theme.tertiary
                font.pixelSize: Theme.caption
                wrapMode: Text.WordWrap
            }
        }

        Item { Layout.preferredHeight: 4 }
    }
}
