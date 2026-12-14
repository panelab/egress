import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Egress

ApplicationWindow {
    id: win
    width: 1240
    height: 800
    minimumWidth: 900
    minimumHeight: 600
    visible: true
    title: unified ? "" : "Egress" // macOS: the sidebar carries the identity, like Music or Notes
    color: Theme.window

    // macOS: unified title bar, content (sidebar) runs under the traffic lights.
    readonly property bool unified: Qt.platform.os === "osx" && Qt.ExpandedClientAreaHint !== undefined
    flags: unified ? (Qt.Window | Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint) : Qt.Window
    topPadding: 0
    leftPadding: 0
    rightPadding: 0
    bottomPadding: 0

    readonly property var pages: [
        { title: "Overview", icon: "overview", section: "Monitor" },
        { title: "Traffic map", icon: "map" },
        { title: "World", icon: "globe" },
        { title: "Apps", icon: "apps" },
        { title: "Connections", icon: "connections" },
        { title: "Interfaces", icon: "interfaces" },
        { title: "VPN & privacy", icon: "privacy", section: "Privacy" },
        { title: "Timeline", icon: "history" },
        { title: "Tailscale", icon: "brand-tailscale", section: "Tailnet" },
        { title: "Machines", icon: "machines" }
    ]
    // `--page N` opens a page directly (screenshots, tests)
    property int page: {
        const a = Qt.application.arguments
        const i = a.indexOf("--page")
        if (a.indexOf("--leak-test") >= 0) return 6
        return i >= 0 && i + 1 < a.length ? Number(a[i + 1]) : 0
    }
    readonly property bool live: visible && visibility !== Window.Minimized

    // Nothing is sampled while hidden; per-flow sampling only on pages that show traffic.
    Binding { target: Monitor; property: "active"; value: win.live }
    Binding { target: Monitor; property: "connectionsEnabled"; value: win.live && (win.page <= 4 || win.page === 6) }

    Repeater {
        model: win.pages.length
        delegate: Item {
            required property int index
            Shortcut {
                sequence: "Ctrl+" + ((index + 1) % 10)
                onActivated: win.page = index
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---------------------------------------------------------------- sidebar
        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 212
            color: Theme.sidebar

            DragArea { anchors.left: parent.left; anchors.right: parent.right; height: 52 }

            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: win.unified ? 52 : 14
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                anchors.bottomMargin: 14
                spacing: 2

                Repeater {
                    model: win.pages.length
                    delegate: ColumnLayout {
                        id: navEntry
                        required property int index
                        readonly property var info: win.pages[index]
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            visible: navEntry.info.section !== undefined
                            Layout.leftMargin: 8
                            Layout.topMargin: navEntry.index > 0 ? 14 : 0
                            Layout.bottomMargin: 2
                            text: navEntry.info.section ?? ""
                            color: Theme.tertiary
                            font.pixelSize: Theme.caption
                            font.weight: Font.DemiBold
                        }
                        NavItem {
                            Layout.fillWidth: true
                            text: navEntry.info.title
                            iconName: navEntry.info.icon
                            selected: win.page === navEntry.index
                            badge: navEntry.index === 6 && Monitor.bypassCount > 0 ? String(Monitor.bypassCount) : ""
                            onClicked: win.page = navEntry.index
                        }
                    }
                }
                Item { Layout.fillHeight: true }
                Segmented {
                    Layout.leftMargin: 8
                    Layout.bottomMargin: 10
                    iconOnly: true
                    value: Monitor.appearance
                    options: [{ label: "Match system appearance", icon: "sun-moon", value: 0 },
                              { label: "Light", icon: "sun", value: 1 },
                              { label: "Dark", icon: "moon", value: 2 }]
                    onActivated: v => Monitor.appearance = v
                }
                RowLayout {
                    Layout.leftMargin: 8
                    spacing: 8
                    Icon { iconName: "laptop"; color: Theme.secondary }
                    ColumnLayout {
                        spacing: 0
                        Text { text: Monitor.hostName; color: Theme.label; font.pixelSize: Theme.caption; font.weight: Font.Medium; elide: Text.ElideRight; Layout.maximumWidth: 160 }
                        Text { text: Monitor.platformName; color: Theme.secondary; font.pixelSize: Theme.caption; elide: Text.ElideRight; Layout.maximumWidth: 160 }
                    }
                }
            }
            Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.separator }
        }

        // ---------------------------------------------------------------- content
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            DragArea { anchors.left: parent.left; anchors.right: parent.right; height: 52 }

            // Only the visible page exists: hidden pages hold no delegates and run no bindings.
            Loader {
                id: pageLoader
                anchors.fill: parent
                anchors.leftMargin: 24
                anchors.rightMargin: item && item.scrolls === true ? 8 : 24
                anchors.bottomMargin: 20
                sourceComponent: [overview, map, world, apps, connections, interfaces, privacy, timeline, tailscale, machines][win.page]
            }
            Component { id: overview; OverviewPage {} }
            Component { id: map; MapPage {} }
            Component { id: world; WorldPage {} }
            Component { id: apps; AppsPage {} }
            Component { id: connections; ConnectionsPage {} }
            Component { id: interfaces; InterfacesPage {} }
            Component { id: privacy; PrivacyPage {} }
            Component { id: timeline; TimelinePage {} }
            Component { id: tailscale; TailscalePage {} }
            Component { id: machines; MachinesPage {} }
        }
    }
}
