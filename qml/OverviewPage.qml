import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Egress

ScrollView {
    id: root
    contentWidth: availableWidth
    // The scroll bar sits in the page margin instead of over the content.
    readonly property bool scrolls: true
    rightPadding: 16
    clip: true

    // One hop of the path: icon tile + caption + value + detail.
    component Hop: Rectangle {
        id: hop
        property string iconName
        property string caption
        property string value
        property string detail
        property color tint: Theme.secondary
        property bool dim: false
        signal clicked

        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.minimumWidth: 0
        implicitHeight: 64
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.separator
        opacity: dim ? 0.6 : 1

        RowLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10
            Rectangle {
                Layout.preferredWidth: 32
                Layout.preferredHeight: 32
                radius: Theme.innerRadius
                color: Qt.rgba(hop.tint.r, hop.tint.g, hop.tint.b, Theme.dark ? 0.2 : 0.12)
                Icon { anchors.centerIn: parent; iconName: hop.iconName; color: hop.tint }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 1
                Text { text: hop.caption; color: Theme.secondary; font.pixelSize: Theme.caption }
                Text {
                    Layout.fillWidth: true
                    text: hop.value
                    color: Theme.label
                    font.pixelSize: Theme.body
                    font.weight: Font.DemiBold
                    font.features: Theme.tabular
                    elide: Text.ElideRight
                }
                Text {
                    Layout.fillWidth: true
                    text: hop.detail
                    color: Theme.secondary
                    font.pixelSize: Theme.caption
                    font.features: Theme.tabular
                    elide: Text.ElideRight
                }
            }
        }
        TapHandler { onTapped: hop.clicked() }
    }

    component Joint: Rectangle {
        Layout.preferredWidth: 14
        Layout.preferredHeight: 1
        Layout.alignment: Qt.AlignVCenter
        color: Theme.outline
    }

    component Separator: Rectangle {
        Layout.fillWidth: true
        Layout.preferredHeight: 1
        color: Theme.separator
    }

    ColumnLayout {
        width: root.availableWidth
        spacing: 22

        PageHeader {
            title: "Overview"
            subtitle: Monitor.tunnel.active ? "All traffic through " + Monitor.tunnel.label
                                            : (Monitor.link.label ?? "") + (Monitor.tunnel.label !== "None" ? " · split tunnel" : "")
        }

        Banner {
            visible: Monitor.bypassCount > 0
            tint: Theme.red
            iconName: "shield-alert"
            title: (Monitor.bypassCount === 1 ? "1 app is" : Monitor.bypassCount + " apps are") + " going around " + (Monitor.tunnel.label ?? "the VPN")
            detail: "Their traffic leaves directly over " + (Monitor.link.label ?? "your network") + " instead of through the tunnel."
            action: "Review"
            onActionTriggered: Window.window.page = 6
        }

        // ---------------------------------------------------------------- path
        RowLayout {
            Layout.fillWidth: true
            spacing: 0
            Hop {
                iconName: "laptop"
                caption: "This device"
                value: Monitor.hostName
                detail: Monitor.platformName
                tint: Theme.secondary
            }
            Joint {}
            Hop {
                iconName: "wifi"
                caption: "Network"
                value: Monitor.link.label ?? "—"
                detail: Monitor.link.detail ?? ""
                tint: Theme.green
            }
            Joint {}
            Hop {
                iconName: "shield"
                caption: Monitor.tunnel.active ? "Tunnel" : "Overlay"
                value: Monitor.tunnel.label ?? "—"
                detail: Monitor.tunnel.detail ?? ""
                tint: Theme.purple
                dim: (Monitor.tunnel.label ?? "None") === "None"
            }
            Joint {}
            Hop {
                iconName: "globe"
                caption: "Internet exit"
                tint: Theme.download
                value: Monitor.egress.loading ? "Checking…" : (Monitor.egress.ip ?? (Monitor.egress.error ? "Can't reach the internet" : "—"))
                detail: Monitor.egress.error ? "Click to retry"
                      : [Monitor.egress.country, Monitor.egress.colo ? "via " + Monitor.egress.colo : "",
                         Monitor.egress.warp && Monitor.egress.warp !== "off" ? "WARP " + Monitor.egress.warp : ""].filter(s => s).join(" · ")
                onClicked: Monitor.refreshEgress()
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            columns: root.availableWidth > 940 ? 2 : 1
            columnSpacing: 20
            rowSpacing: 22

            // ------------------------------------------------------------ throughput
            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                title: "Throughput"
                detail: "Last 2 minutes"

                RowLayout {
                    spacing: 28
                    Repeater {
                        model: [
                            { label: "Download", value: Monitor.rxRate, tint: Theme.download },
                            { label: "Upload", value: Monitor.txRate, tint: Theme.upload },
                            { label: "Inside tunnels", value: Monitor.tunnelRxRate + Monitor.tunnelTxRate, tint: Theme.secondary }
                        ]
                        delegate: ColumnLayout {
                            required property var modelData
                            spacing: 2
                            RowLayout {
                                spacing: 6
                                StatusDot { tint: modelData.tint }
                                Text { text: modelData.label; color: Theme.secondary; font.pixelSize: Theme.caption }
                            }
                            Text {
                                text: Theme.rateZero(modelData.value)
                                color: Theme.label
                                font.pixelSize: 20
                                font.weight: Font.DemiBold
                                font.features: Theme.tabular
                            }
                        }
                    }
                }
                Sparkline {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 116
                    capacity: 120
                    values: Monitor.rxHistory
                    values2: Monitor.txHistory
                    color: Theme.download
                    color2: Theme.upload
                }
            }

            // ------------------------------------------------------------ top apps
            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.fillHeight: true
                Layout.alignment: Qt.AlignTop
                title: "Top apps"
                detail: Monitor.bandwidthSupported ? "Right now" : "By connections"

                Text {
                    visible: Monitor.topApps.length === 0
                    Layout.fillWidth: true
                    text: "No app is using the network right now."
                    color: Theme.secondary
                    font.pixelSize: Theme.body
                    wrapMode: Text.WordWrap
                }
                Repeater {
                    model: Monitor.topApps.length
                    delegate: ColumnLayout {
                        id: appRow
                        required property int index
                        readonly property var app: Monitor.topApps[index] ?? ({})
                        Layout.fillWidth: true
                        spacing: 6
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Icon { iconName: "app"; color: Theme.secondary }
                            Text {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                text: appRow.app.name ?? ""
                                color: Theme.label
                                font.pixelSize: Theme.body
                                elide: Text.ElideRight
                            }
                            Text {
                                text: Monitor.bandwidthSupported ? Theme.rate(appRow.app.rate) : (appRow.app.conns + " conn.")
                                color: (appRow.app.rate ?? 0) > 0 ? Theme.label : Theme.secondary
                                font.pixelSize: Theme.body
                                font.features: Theme.tabular
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 4
                            radius: 2
                            color: Theme.separator
                            Rectangle {
                                width: parent.width * Math.max(0.02, appRow.app.share ?? 0)
                                height: parent.height
                                radius: 2
                                color: Theme.download
                            }
                        }
                    }
                }
            }

            // ------------------------------------------------------------ providers
            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                title: "VPN and overlays"
                detail: Monitor.providers.count ? Monitor.providers.count + " detected" : ""

                Text {
                    visible: Monitor.providers.count === 0
                    text: "No VPN apps or tunnels found."
                    color: Theme.secondary
                    font.pixelSize: Theme.body
                }
                Repeater {
                    model: Monitor.providers
                    delegate: ColumnLayout {
                        required property int index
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
                        Layout.fillWidth: true
                        spacing: 10
                        Separator { visible: index > 0 }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            Icon { iconName: Theme.providerIcon(icon); color: Theme.label }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 1
                                Text { text: name; color: Theme.label; font.pixelSize: Theme.body; font.weight: Font.DemiBold }
                                RowLayout {
                                    Layout.fillWidth: true
                                    spacing: 5
                                    Flag { iso: flag; size: 12 }
                                    Text {
                                        Layout.fillWidth: true
                                        text: [location, server].filter(s => s.trim().length).join(" · ") || detail
                                        color: Theme.secondary
                                        font.pixelSize: Theme.caption
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                            StatusDot { tint: routing ? Theme.green : connected === 1 || tunnelUp ? Theme.download : Theme.tertiary }
                            Text {
                                text: routing ? "All traffic" : connected === 1 ? "Connected" : tunnelUp ? "Tunnel up" : connected === 0 ? "Disconnected" : "Running"
                                color: Theme.secondary
                                font.pixelSize: Theme.caption
                            }
                        }
                    }
                }
            }

            // ------------------------------------------------------------ DNS
            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                title: "DNS"
                detail: Monitor.dns.length ? Monitor.dns.length + " resolvers" : ""

                Text {
                    visible: Monitor.dns.length === 0
                    text: "The system reports no resolvers."
                    color: Theme.secondary
                    font.pixelSize: Theme.body
                }
                Repeater {
                    model: Monitor.dns
                    delegate: ColumnLayout {
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 8
                        Separator { visible: index > 0 }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 1
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.server
                                    color: Theme.label
                                    font.pixelSize: Theme.body
                                    font.features: Theme.tabular
                                    elide: Text.ElideMiddle
                                }
                                Text {
                                    Layout.fillWidth: true
                                    visible: modelData.scope.length > 0
                                    text: "Only for " + modelData.scope
                                    color: Theme.secondary
                                    font.pixelSize: Theme.caption
                                    elide: Text.ElideRight
                                }
                            }
                            Text { text: modelData.name; color: Theme.secondary; font.pixelSize: Theme.body }
                        }
                    }
                }
            }
        }

        Item { Layout.preferredHeight: 4 }
    }
}
