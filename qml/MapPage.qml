import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Egress

// Apps -> route -> destinations, with edges weighted by live bandwidth.
ColumnLayout {
    id: root
    spacing: 12

    PageHeader {
        title: "Traffic map"
        subtitle: Monitor.graphModel.count ? "Apps, the route they take and where they go" : ""
        RowLayout {
            spacing: 6
            Rectangle { width: 16; height: 2; radius: 1; color: Theme.green }
            Text { text: "Sending or receiving"; color: Theme.secondary; font.pixelSize: Theme.caption }
            Item { width: 8 }
            Rectangle { width: 16; height: 2; radius: 1; color: Theme.tertiary }
            Text { text: "Open, idle"; color: Theme.secondary; font.pixelSize: Theme.caption }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        Layout.fillHeight: true
        radius: Theme.radius
        color: Theme.surface
        border.color: Theme.separator
        clip: true

        Image {
            anchors.fill: parent
            anchors.margins: 1
            fillMode: Image.Tile
            source: Theme.dark ? "icons/dot-dark.svg" : "icons/dot-light.svg"
            opacity: Theme.dark ? 0.14 : 0.2
        }

        FlowGraph {
            id: graph
            anchors.fill: parent
            anchors.margins: 24
            topInset: 36
            nodes: Monitor.graphNodes
            edges: Monitor.graphEdges
            lineColor: Theme.dark ? Qt.rgba(1, 1, 1, 0.22) : Qt.rgba(0, 0, 0, 0.2)
            activeColor: Theme.green
            appSize: Qt.size(Math.min(220, width * 0.27), 50)
            routeSize: Qt.size(140, 28)
            destSize: Qt.size(Math.min(250, width * 0.3), 50)

            Repeater {
                model: ["Apps", "Route", "Destinations"]
                delegate: Text {
                    required property int index
                    required property string modelData
                    readonly property rect r: graph.layout["#" + index] ?? Qt.rect(0, 0, 0, 0)
                    x: index === 1 ? r.x + (r.width - width) / 2 : r.x + 2
                    y: 0
                    text: modelData
                    color: Theme.secondary
                    font.pixelSize: Theme.body
                }
            }

            Repeater {
                model: Monitor.graphModel
                delegate: Item {
                    id: node
                    required property string key
                    required property int col
                    required property string label
                    required property string sub
                    required property real rate
                    required property int conns
                    required property string flag
                    readonly property rect r: graph.layout[key] ?? Qt.rect(0, 0, 0, 0)
                    readonly property bool active: rate > 0
                    readonly property bool hot: graph.hovered === key

                    x: r.x
                    y: r.y
                    width: r.width
                    height: r.height
                    Behavior on y { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }

                    HoverHandler {
                        onHoveredChanged: graph.hovered = hovered ? node.key : (graph.hovered === node.key ? "" : graph.hovered)
                    }

                    // ---- route pill
                    Rectangle {
                        visible: node.col === 1
                        anchors.fill: parent
                        radius: height / 2
                        color: Theme.surface
                        border.width: node.active ? 1.5 : 1
                        border.color: node.active ? Theme.green : Theme.outline
                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 20
                            horizontalAlignment: Text.AlignHCenter
                            text: node.label
                            color: node.active ? Theme.label : Theme.secondary
                            font.pixelSize: Theme.body
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                        }
                    }

                    // ---- app / destination card
                    Rectangle {
                        visible: node.col !== 1
                        anchors.fill: parent
                        radius: 16 // 6 (tile) + 10 (inset)
                        color: Theme.surface
                        border.width: node.hot ? 1.5 : 1
                        border.color: node.hot ? Theme.accent : Theme.outline

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 12
                            spacing: 10
                            Rectangle {
                                Layout.preferredWidth: 30
                                Layout.preferredHeight: 30
                                radius: Theme.innerRadius
                                color: Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.04)
                                Icon {
                                    anchors.centerIn: parent
                                    visible: node.flag.length === 0
                                    iconName: node.col === 0 ? "app" : "cloud"
                                    color: Theme.secondary
                                }
                                Flag {
                                    anchors.centerIn: parent
                                    iso: node.flag
                                    size: 20
                                }
                                StatusDot {
                                    anchors.left: parent.left
                                    anchors.bottom: parent.bottom
                                    anchors.leftMargin: -2
                                    anchors.bottomMargin: -2
                                    tint: node.active ? Theme.green : Theme.tertiary
                                    border.width: 1.5
                                    border.color: Theme.surface
                                    width: 9
                                    height: 9
                                    radius: 4.5
                                }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 1
                                Text {
                                    Layout.fillWidth: true
                                    text: node.label
                                    color: Theme.label
                                    font.pixelSize: Theme.body
                                    font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: [node.sub, node.active ? Theme.rate(node.rate) : ""].filter(s => s).join(" · ")
                                    color: Theme.secondary
                                    font.pixelSize: Theme.caption
                                    font.features: Theme.tabular
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }
            }
        }

        Text {
            anchors.centerIn: parent
            visible: Monitor.graphModel.count === 0
            text: Monitor.connectionsSupported ? "Waiting for traffic…" : "This system doesn't let apps see connections."
            color: Theme.secondary
            font.pixelSize: Theme.body
        }
    }
}
