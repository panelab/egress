import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Egress

// Rewind: traffic, events and who was talking, for any span in the last 7 days.
ScrollView {
    id: root
    contentWidth: availableWidth
    // The scroll bar sits in the page margin instead of over the content.
    readonly property bool scrolls: true
    rightPadding: 16
    clip: true

    readonly property var h: Monitor.history
    readonly property int bars: h.rx.length
    readonly property bool selecting: h.selFrom >= 0
    property int hover: -1

    // The page drives the queries: nothing is read from disk while it is closed.
    Component.onCompleted: h.watching = true
    Component.onDestruction: h.watching = false

    function timeAt(i) { return new Date((h.start + i * h.step) * 1000) }
    function fmt(d) {
        return h.range > 86400 ? Qt.formatDateTime(d, "ddd h:mm") : Qt.formatTime(d, "h:mm")
    }
    function spanText(from, to) {
        return fmt(timeAt(from)) + " – " + fmt(timeAt(to + 1))
    }
    function eventIcon(kind) {
        switch (kind) {
        case "vpn-on": return "lock"
        case "vpn-off": return "lock-open"
        case "network": return "wifi"
        case "ip": return "earth"
        case "bypass": return "shield-alert"
        case "leak-pass": return "shield-check"
        case "leak-fail": case "leak-warn": return "shield-x"
        case "leak-info": return "shield"
        case "new-app": return "app"
        case "exit-node": return "brand-tailscale"
        default: return "dot"
        }
    }
    function eventColor(kind) {
        switch (kind) {
        case "vpn-on": case "exit-node": return Theme.purple
        case "vpn-off": case "leak-warn": return Theme.orange
        case "network": case "leak-pass": return Theme.green
        case "bypass": case "leak-fail": return Theme.red
        case "ip": case "new-app": return Theme.download
        default: return Theme.secondary
        }
    }
    readonly property var visibleEvents: {
        if (!selecting) return h.events
        return h.events.filter(e => e.index >= h.selFrom && e.index <= h.selTo)
    }

    component Separator: Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.separator }

    ColumnLayout {
        width: root.availableWidth
        spacing: 22

        PageHeader {
            title: "Timeline"
            subtitle: !root.h.recording ? "Recording is off"
                    : "Recording · " + Theme.bytes(root.h.diskBytes) + (root.h.since > 0 ? " since " + Qt.formatDate(new Date(root.h.since * 1000), "MMM d") : "")
            Segmented {
                value: root.h.range
                options: [{ label: "1 hour", value: 3600 }, { label: "6 hours", value: 21600 },
                          { label: "24 hours", value: 86400 }, { label: "7 days", value: 604800 }]
                onActivated: v => root.h.range = v
            }
        }

        // ---------------------------------------------------------------- chart
        Card {
            Layout.fillWidth: true
            title: root.hover >= 0 ? root.fmt(root.timeAt(root.hover)) : root.selecting ? root.spanText(root.h.selFrom, root.h.selTo) : "Traffic"
            detail: root.hover >= 0
                    ? "↓ " + Theme.rateZero(root.h.rx[root.hover] ?? 0) + "   ↑ " + Theme.rateZero(root.h.tx[root.hover] ?? 0)
                    : "↓ " + Theme.bytes(root.h.totals.rx ?? 0) + "   ↑ " + Theme.bytes(root.h.totals.tx ?? 0)

            RowLayout {
                Layout.fillWidth: true
                spacing: 16
                RowLayout { spacing: 6; StatusDot { tint: Theme.download } Text { text: "Download"; color: Theme.secondary; font.pixelSize: Theme.caption } }
                RowLayout { spacing: 6; StatusDot { tint: Theme.upload } Text { text: "Upload"; color: Theme.secondary; font.pixelSize: Theme.caption } }
                Item { Layout.fillWidth: true }
                Text {
                    text: chart.peak > 0 ? "Peak " + Theme.rateZero(chart.peak) : ""
                    color: Theme.tertiary
                    font.pixelSize: Theme.caption
                    font.features: Theme.tabular
                }
                Button {
                    visible: root.selecting
                    text: "Show all"
                    flat: true
                    onClicked: root.h.clearSelection()
                }
            }

            TimeChart {
                id: chart
                Layout.fillWidth: true
                Layout.preferredHeight: 180
                rx: root.h.rx
                tx: root.h.tx
                selFrom: root.h.selFrom
                selTo: root.h.selTo
                hoverIndex: root.hover
                rxColor: Theme.download
                txColor: Theme.upload
                trackColor: Theme.separator

                // Hover scrubs; click selects a bar; drag selects a span.
                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    property int anchorIndex: -1
                    cursorShape: Qt.CrossCursor
                    onPositionChanged: mouse => {
                        root.hover = chart.indexAt(mouse.x)
                        if (pressed && anchorIndex >= 0) root.h.select(anchorIndex, chart.indexAt(mouse.x))
                    }
                    onExited: root.hover = -1
                    onPressed: mouse => { anchorIndex = chart.indexAt(mouse.x); root.h.select(anchorIndex, anchorIndex) }
                    onReleased: anchorIndex = -1
                }
            }

            // Event markers on the same time axis
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 18
                Repeater {
                    model: root.h.events
                    delegate: Icon {
                        required property var modelData
                        x: root.bars > 0 ? (modelData.index + 0.5) * parent.width / root.bars - size / 2 : 0
                        y: 2
                        size: 14
                        iconName: root.eventIcon(modelData.kind)
                        color: root.eventColor(modelData.kind)
                        HoverHandler { id: evHover }
                        ToolTip.visible: evHover.hovered
                        ToolTip.text: Qt.formatTime(new Date(modelData.t * 1000), "h:mm") + " · " + modelData.title
                    }
                }
            }
            // Time axis
            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 14
                Repeater {
                    model: 5
                    delegate: Text {
                        required property int index
                        readonly property int bar: Math.round(index * root.bars / 4)
                        x: Math.min(parent.width - implicitWidth, Math.max(0, index * parent.width / 4 - (index === 0 ? 0 : index === 4 ? implicitWidth : implicitWidth / 2)))
                        text: root.bars ? (index === 4 ? "Now" : root.fmt(root.timeAt(bar))) : ""
                        color: Theme.tertiary
                        font.pixelSize: Theme.caption
                        font.features: Theme.tabular
                    }
                }
            }
        }

        // ---------------------------------------------------------------- who was talking
        GridLayout {
            Layout.fillWidth: true
            columns: root.availableWidth > 940 ? 2 : 1
            columnSpacing: 20
            rowSpacing: 22

            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                title: "Apps"
                detail: root.selecting ? root.spanText(root.h.selFrom, root.h.selTo) : (root.h.apps.count ? root.h.apps.count + " active" : "")

                Text {
                    visible: root.h.apps.count === 0
                    Layout.fillWidth: true
                    text: root.h.recording ? "Nothing recorded in this span yet. Traffic is saved every minute." : "Turn recording on to rewind what apps did."
                    color: Theme.secondary
                    font.pixelSize: Theme.body
                    wrapMode: Text.WordWrap
                }
                Repeater {
                    model: root.h.apps
                    delegate: ColumnLayout {
                        required property int index
                        required property string name
                        required property real total
                        required property int conns
                        required property string topDest
                        required property real share
                        visible: index < 12
                        Layout.fillWidth: true
                        spacing: 5
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Icon { iconName: "app"; color: Theme.secondary }
                            Text { Layout.fillWidth: true; Layout.minimumWidth: 0; text: name; color: Theme.label; font.pixelSize: Theme.body; elide: Text.ElideRight }
                            Text { text: total > 0 ? Theme.bytes(total) : conns + (conns === 1 ? " conn." : " conns."); color: Theme.secondary; font.pixelSize: Theme.body; font.features: Theme.tabular }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            Layout.leftMargin: 24
                            spacing: 8
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.preferredHeight: 4
                                radius: 2
                                color: Theme.separator
                                Rectangle { width: parent.width * Math.max(0.02, share); height: parent.height; radius: 2; color: Theme.download }
                            }
                            Text { Layout.preferredWidth: 150; text: topDest; color: Theme.tertiary; font.pixelSize: Theme.caption; elide: Text.ElideMiddle; horizontalAlignment: Text.AlignRight }
                        }
                    }
                }
            }

            Card {
                Layout.fillWidth: true
                Layout.preferredWidth: 1
                Layout.alignment: Qt.AlignTop
                title: "Destinations"
                detail: root.h.destinations.count ? root.h.destinations.count + " reached" : ""

                Text {
                    visible: root.h.destinations.count === 0
                    text: "No destinations recorded in this span."
                    color: Theme.secondary
                    font.pixelSize: Theme.body
                }
                Repeater {
                    model: root.h.destinations
                    delegate: RowLayout {
                        required property int index
                        required property string name
                        required property string country
                        required property real total
                        required property int apps
                        visible: index < 12
                        Layout.fillWidth: true
                        spacing: 8
                        Item {
                            Layout.preferredWidth: 16
                            Layout.preferredHeight: 16
                            Flag { anchors.fill: parent; iso: country; visible: country.length > 0 }
                            Icon { anchors.centerIn: parent; visible: country.length === 0; iconName: "globe"; size: 14; color: Theme.tertiary }
                        }
                        Text { Layout.fillWidth: true; Layout.minimumWidth: 0; text: name; color: Theme.label; font.pixelSize: Theme.body; elide: Text.ElideMiddle }
                        Text { text: apps === 1 ? "1 app" : apps + " apps"; color: Theme.tertiary; font.pixelSize: Theme.caption }
                        Text { Layout.preferredWidth: 64; horizontalAlignment: Text.AlignRight; text: total > 0 ? Theme.bytes(total) : "—"; color: Theme.secondary; font.pixelSize: Theme.body; font.features: Theme.tabular }
                    }
                }
            }
        }

        Card {
            Layout.fillWidth: true
            title: "Events"
            detail: root.visibleEvents.length ? root.visibleEvents.length + (root.visibleEvents.length === 1 ? " event" : " events") : ""

            Text {
                visible: root.visibleEvents.length === 0
                Layout.fillWidth: true
                text: "VPN changes, network switches, new apps, bypasses and leak tests show up here."
                color: Theme.secondary
                font.pixelSize: Theme.body
                wrapMode: Text.WordWrap
            }
            Repeater {
                model: root.visibleEvents.slice(0, 40)
                delegate: RowLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 10
                    Text {
                        Layout.preferredWidth: 64
                        text: root.h.range > 86400 ? Qt.formatDateTime(new Date(modelData.t * 1000), "ddd h:mm") : Qt.formatTime(new Date(modelData.t * 1000), "h:mm:ss")
                        color: Theme.tertiary
                        font.pixelSize: Theme.caption
                        font.features: Theme.tabular
                    }
                    Icon { iconName: root.eventIcon(modelData.kind); color: root.eventColor(modelData.kind) }
                    Text { text: modelData.title; color: Theme.label; font.pixelSize: Theme.body }
                    Text { Layout.fillWidth: true; text: modelData.detail; color: Theme.secondary; font.pixelSize: Theme.caption; elide: Text.ElideRight }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Switch {
                checked: root.h.recording
                onToggled: root.h.recording = checked
            }
            Text {
                Layout.fillWidth: true
                text: "Keep a 7-day history on this device. Recording continues at a slower pace while the window is closed."
                color: Theme.secondary
                font.pixelSize: Theme.caption
                wrapMode: Text.WordWrap
            }
            Button { text: "Erase history…"; onClicked: eraseDialog.open() }
        }
        Item { Layout.preferredHeight: 4 }
    }

    Dialog {
        id: eraseDialog
        anchors.centerIn: Overlay.overlay
        modal: true
        title: "Erase all history?"
        standardButtons: Dialog.Cancel | Dialog.Discard
        Label { text: "Traffic, destinations and events from the last 7 days will be deleted from this device." }
        onDiscarded: { root.h.erase(); close() }
    }
}
