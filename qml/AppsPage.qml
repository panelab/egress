import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Egress

// Per-app bandwidth, live and for this session.
ColumnLayout {
    id: root
    spacing: 12
    readonly property var model: Monitor.apps
    readonly property var cols: [84, 84, 96, 88, 180, 96] // down, up, session, conns, top destination, activity
    // Drop the least essential columns first so the app name never gets squeezed out.
    readonly property bool showActivity: width >= 900
    readonly property bool showDest: width >= 700

    PageHeader {
        title: "Apps"
        subtitle: root.model.count ? root.model.count + " using the network" : ""
        TextField {
            Layout.preferredWidth: 220
            placeholderText: "Search apps or destinations"
            onTextChanged: root.model.filterText = text
        }
    }

    Text {
        visible: !Monitor.bandwidthSupported && root.model.count > 0
        Layout.fillWidth: true
        text: "This system doesn't report bytes per connection, so speeds aren't available. Connection counts are still live."
        color: Theme.secondary
        font.pixelSize: Theme.caption
        wrapMode: Text.WordWrap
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
                SortHeader { model: root.model; role: "name"; label: "App"; Layout.fillWidth: true; Layout.preferredWidth: 0; Layout.minimumWidth: 140 }
                SortHeader { model: root.model; role: "rxRate"; label: "Download"; alignRight: true; Layout.preferredWidth: root.cols[0] }
                SortHeader { model: root.model; role: "txRate"; label: "Upload"; alignRight: true; Layout.preferredWidth: root.cols[1] }
                SortHeader { model: root.model; role: "rxTotal"; label: "This session"; alignRight: true; Layout.preferredWidth: root.cols[2] }
                SortHeader { model: root.model; role: "connections"; label: "Connections"; alignRight: true; Layout.preferredWidth: root.cols[3] }
                SortHeader { model: root.model; role: "topDest"; label: "Talks to most"; visible: root.showDest; Layout.preferredWidth: root.cols[4] }
                Text { visible: root.showActivity; text: "Activity"; color: Theme.secondary; font.pixelSize: Theme.caption; font.weight: Font.DemiBold; Layout.preferredWidth: root.cols[5] }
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
                    id: row
                    required property int index
                    required property string name
                    required property real rxRate
                    required property real txRate
                    required property real rxTotal
                    required property real txTotal
                    required property int connections
                    required property string topDest
                    required property var history
                    width: list.width
                    height: 36
                    color: hover.hovered ? Theme.hover : "transparent"
                    HoverHandler { id: hover }

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 14
                        anchors.rightMargin: 14
                        spacing: 12
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 0
                            Layout.minimumWidth: 140
                            spacing: 8
                            Icon { iconName: "app"; color: row.rxRate + row.txRate > 0 ? Theme.green : Theme.tertiary }
                            Text { Layout.fillWidth: true; text: row.name; color: Theme.label; font.pixelSize: Theme.body; elide: Text.ElideRight }
                        }
                        Text {
                            Layout.preferredWidth: root.cols[0]
                            horizontalAlignment: Text.AlignRight
                            text: Monitor.bandwidthSupported ? Theme.rate(row.rxRate) : "—"
                            color: row.rxRate > 0 ? Theme.label : Theme.tertiary
                            font.pixelSize: Theme.body
                            font.features: Theme.tabular
                        }
                        Text {
                            Layout.preferredWidth: root.cols[1]
                            horizontalAlignment: Text.AlignRight
                            text: Monitor.bandwidthSupported ? Theme.rate(row.txRate) : "—"
                            color: row.txRate > 0 ? Theme.label : Theme.tertiary
                            font.pixelSize: Theme.body
                            font.features: Theme.tabular
                        }
                        Text {
                            Layout.preferredWidth: root.cols[2]
                            horizontalAlignment: Text.AlignRight
                            text: Monitor.bandwidthSupported ? Theme.bytes(row.rxTotal + row.txTotal) : "—"
                            color: Theme.secondary
                            font.pixelSize: Theme.body
                            font.features: Theme.tabular
                        }
                        Text {
                            Layout.preferredWidth: root.cols[3]
                            horizontalAlignment: Text.AlignRight
                            text: row.connections
                            color: row.connections > 0 ? Theme.secondary : Theme.tertiary
                            font.pixelSize: Theme.body
                            font.features: Theme.tabular
                        }
                        Text {
                            visible: root.showDest
                            Layout.preferredWidth: root.cols[4]
                            text: row.topDest || "—"
                            color: Theme.secondary
                            font.pixelSize: Theme.body
                            elide: Text.ElideMiddle
                        }
                        Sparkline {
                            visible: root.showActivity
                            Layout.preferredWidth: root.cols[5]
                            Layout.preferredHeight: 18
                            bars: true
                            capacity: 30
                            values: row.history
                            color: Theme.download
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

                Text {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    text: root.model.filterText ? "No apps match “" + root.model.filterText + "”." : "Waiting for traffic…"
                    color: Theme.secondary
                    font.pixelSize: Theme.body
                }
            }
        }
    }
}
