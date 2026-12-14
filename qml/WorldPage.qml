import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Egress

// Where traffic physically goes: arcs from the exit country to every destination country.
ColumnLayout {
    id: root
    spacing: 12
    readonly property var origin: Monitor.origin
    // Greedy label placement: busiest countries first, right of the pin, else left, else no label.
    readonly property var placements: { map.mapRect; return placeLabels(Monitor.countries, root.origin) }

    function placeLabels(countries, origin) {
        const rect = map.mapRect
        const placed = []
        const out = {}
        const fits = r => r.x >= 0 && r.x + r.w <= map.width && r.y >= 0 && r.y + r.h <= map.height
        const free = r => placed.every(p => r.x + r.w < p.x || p.x + p.w < r.x || r.y + r.h < p.y || p.y + p.h < r.y)
        if (origin.iso) {
            const o = map.project(origin.lat, origin.lon)
            const w = ("You · " + origin.name).length * 7 + 8
            const left = o.x + 14 + w > map.width
            out.__origin = { left: left }
            placed.push({ x: left ? o.x - 14 - w : o.x - 10, y: o.y - 11, w: w + 24, h: 22 })
        }
        let shown = 0
        for (const c of countries) {
            if (shown >= 6 || c.iso === origin.iso)
                continue
            const p = map.project(c.lat, c.lon)
            const text = c.name + (c.rate > 0 ? " · " + Theme.rate(c.rate) : "")
            const w = text.length * 6.6 + 34, h = 22
            const candidates = [[{ x: p.x + 8, y: p.y - h / 2, w: w, h: h }, false], [{ x: p.x - 8 - w, y: p.y - h / 2, w: w, h: h }, true]]
            for (const [r, isLeft] of candidates) {
                if (fits(r) && free(r)) {
                    placed.push(r)
                    out[c.iso] = { left: isLeft }
                    ++shown
                    break
                }
            }
        }
        return out
    }

    PageHeader {
        title: "World"
        subtitle: Monitor.countryModel.count ? Monitor.countryModel.count + (Monitor.countryModel.count === 1 ? " country" : " countries") : ""
        Text {
            visible: Monitor.geoState !== "ready"
            text: Monitor.geoState === "downloading" ? "Downloading the country database…"
                : Monitor.geoState === "failed" ? "Couldn't download the country database. Countries will appear once it's available."
                : ""
            color: Monitor.geoState === "failed" ? Theme.red : Theme.secondary
            font.pixelSize: Theme.caption
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.fillHeight: true
        spacing: 16

        Rectangle {
            id: mapCard
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(width / 2.25, root.height * 0.68)
            radius: Theme.radius
            color: Theme.surface
            border.color: Theme.separator
            clip: true

            WorldMap {
                id: map
                anchors.fill: parent
                anchors.margins: 20
                countries: Monitor.countries
                origin: root.origin
                dotColor: Theme.dark ? Qt.rgba(1, 1, 1, 0.2) : Qt.rgba(0, 0, 0, 0.17)
                arcColor: Theme.accent
                idleColor: Theme.dark ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(0, 0, 0, 0.22)

                // Destination markers; the busiest few carry a label.
                Repeater {
                    model: Monitor.countryModel
                    delegate: Item {
                        id: pin
                        required property int index
                        required property string key
                        required property string name
                        required property string flag
                        required property real lat
                        required property real lon
                        required property real rate
                        required property int conns
                        readonly property point p: { map.mapRect; return map.project(lat, lon) }
                        readonly property var place: root.placements[key]
                        readonly property bool labelled: !!place
                        x: p.x
                        y: p.y
                        z: labelled ? 2 : 1

                        Rectangle {
                            x: -width / 2
                            y: -height / 2
                            width: 8
                            height: 8
                            radius: 4
                            color: pin.rate > 0 ? Theme.accent : Theme.tertiary
                            border.width: 1.5
                            border.color: Theme.surface
                        }
                        Rectangle {
                            visible: pin.labelled
                            x: pin.labelled && pin.place.left ? -8 - width : 8
                            y: -height / 2
                            width: tag.implicitWidth + 12
                            height: 22
                            radius: 11
                            color: Theme.surface
                            border.color: map.hovered === pin.key ? Theme.accent : Theme.outline
                            Row {
                                id: tag
                                anchors.centerIn: parent
                                spacing: 5
                                Flag { iso: pin.flag; size: 14; anchors.verticalCenter: parent.verticalCenter }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: pin.name + (pin.rate > 0 ? " · " + Theme.rate(pin.rate) : "")
                                    color: Theme.label
                                    font.pixelSize: Theme.caption
                                    font.features: Theme.tabular
                                }
                            }
                        }
                    }
                }

                // You (exit country)
                Item {
                    visible: !!root.origin.iso
                    readonly property point p: { map.mapRect; return root.origin.iso ? map.project(root.origin.lat, root.origin.lon) : Qt.point(0, 0) }
                    x: p.x
                    y: p.y
                    z: 3
                    Rectangle {
                        x: -9; y: -9; width: 18; height: 18; radius: 9
                        color: Qt.rgba(Theme.green.r, Theme.green.g, Theme.green.b, 0.22)
                    }
                    Rectangle {
                        x: -5; y: -5; width: 10; height: 10; radius: 5
                        color: Theme.green
                        border.width: 2
                        border.color: Theme.surface
                    }
                    Text {
                        x: (root.placements.__origin ?? {}).left ? -12 - width : 12
                        y: -height / 2
                        text: "You · " + (root.origin.name ?? "")
                        color: Theme.label
                        font.pixelSize: Theme.caption
                        font.weight: Font.DemiBold
                    }
                }
            }

            Text {
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.margins: 12
                text: "IP geolocation by <a href=\"https://db-ip.com\">DB-IP</a>"
                textFormat: Text.StyledText
                linkColor: Theme.secondary
                color: Theme.tertiary
                font.pixelSize: Theme.caption
                onLinkActivated: link => Qt.openUrlExternally(link)
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
        }

        // ---- country list
        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 120
            radius: Theme.radius
            color: Theme.surface
            border.color: Theme.separator
            clip: true

            GridView {
                id: list
                anchors.fill: parent
                anchors.margins: 6
                clip: true
                reuseItems: true
                model: Monitor.countryModel
                cellWidth: width / Math.max(1, Math.floor(width / 250))
                cellHeight: 40
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: ScrollBar {}
                header: Text {
                    width: list.width
                    leftPadding: 10
                    topPadding: 8
                    bottomPadding: 6
                    text: "Countries"
                    color: Theme.secondary
                    font.pixelSize: Theme.caption
                    font.weight: Font.DemiBold
                }
                delegate: Rectangle {
                    id: row
                    required property string key
                    required property string name
                    required property string flag
                    required property real rate
                    required property int conns
                    width: list.cellWidth - 4
                    height: list.cellHeight - 4
                    radius: Theme.innerRadius
                    color: hover.hovered ? Theme.hover : "transparent"
                    HoverHandler {
                        id: hover
                        onHoveredChanged: map.hovered = hovered ? row.key : ""
                    }
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 10
                        anchors.rightMargin: 10
                        spacing: 8
                        Flag { iso: row.flag; size: 20 }
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 0
                            Text { Layout.fillWidth: true; text: row.name; color: Theme.label; font.pixelSize: Theme.body; elide: Text.ElideRight }
                            Text { text: row.conns + (row.conns === 1 ? " connection" : " connections"); color: Theme.secondary; font.pixelSize: Theme.caption; font.features: Theme.tabular }
                        }
                        Text {
                            text: Theme.rate(row.rate)
                            color: row.rate > 0 ? Theme.label : Theme.tertiary
                            font.pixelSize: Theme.caption
                            font.features: Theme.tabular
                        }
                    }
                }
                Text {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    width: parent.width - 32
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    text: Monitor.geoState === "ready" ? "No internet connections yet." : "Countries appear after the database loads."
                    color: Theme.secondary
                    font.pixelSize: Theme.body
                }
            }
        }
    }
}
