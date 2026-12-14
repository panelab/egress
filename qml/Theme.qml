pragma Singleton
import QtQuick

// Follows the OS light/dark setting and accent color. Semantic colors match the platform's
// system palette (green = active, orange = relayed / warning, red = error).
QtObject {
    id: theme

    readonly property bool dark: Qt.styleHints.colorScheme === Qt.ColorScheme.Dark
    readonly property SystemPalette system: SystemPalette { colorGroup: SystemPalette.Active }

    // Surfaces
    readonly property color window: dark ? "#1e1e20" : "#f6f6f8"
    readonly property color sidebar: dark ? "#252527" : "#ebebee"
    readonly property color surface: dark ? "#2a2a2d" : "#ffffff"
    readonly property color hover: dark ? Qt.rgba(1, 1, 1, 0.05) : Qt.rgba(0, 0, 0, 0.035)
    readonly property color selection: dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.07)
    readonly property color separator: dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0, 0, 0, 0.08)
    readonly property color outline: dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(0, 0, 0, 0.1)

    // Text
    readonly property color label: dark ? Qt.rgba(1, 1, 1, 0.88) : Qt.rgba(0, 0, 0, 0.86)
    readonly property color secondary: dark ? Qt.rgba(1, 1, 1, 0.55) : Qt.rgba(0, 0, 0, 0.52)
    readonly property color tertiary: dark ? Qt.rgba(1, 1, 1, 0.32) : Qt.rgba(0, 0, 0, 0.3)

    // Semantic
    readonly property color accent: system.accent
    readonly property color green: dark ? "#30d158" : "#28a745"
    readonly property color orange: dark ? "#ff9f0a" : "#e08600"
    readonly property color red: dark ? "#ff453a" : "#e0352b"
    readonly property color purple: dark ? "#bf5af2" : "#9f44d3"
    readonly property color download: dark ? "#0a84ff" : "#007aff"
    readonly property color upload: purple

    // Metrics
    readonly property int radius: 10      // cards
    readonly property int innerRadius: 6  // rows and controls inside a card (10 - 4 inset)
    readonly property int body: 13
    readonly property int caption: 11
    readonly property int title: 20
    readonly property var tabular: ({ "tnum": 1 })

    function kindLabel(kind) {
        switch (kind) {
        case "tailscale": return "Tailscale"
        case "vpn": return "VPN"
        case "wifi": return "Wi‑Fi"
        case "ethernet": return "Ethernet"
        case "cellular": return "Cellular"
        default: return "Network"
        }
    }

    function kindColor(kind) {
        switch (kind) {
        case "tailscale":
        case "vpn": return purple
        case "wifi":
        case "ethernet":
        case "cellular": return green
        default: return secondary
        }
    }

    function bytes(n) {
        if (n === undefined || n === null || n < 0) return "—"
        const u = ["B", "KB", "MB", "GB", "TB"]
        let i = 0
        while (n >= 1000 && i < u.length - 1) { n /= 1000; ++i }
        return (i === 0 ? n.toFixed(0) : n.toFixed(n >= 100 ? 0 : 1)) + " " + u[i]
    }

    // Provider and OS marks (Simple Icons); generic glyph when a brand has no mark.
    readonly property var brands: ["tailscale", "wireguard", "warp", "mullvad", "proton", "zerotier", "nordvpn", "cisco",
                                   "globalprotect", "forti", "openvpn", "expressvpn", "surfshark", "pia"]
    function providerIcon(id) { return brands.indexOf(id) >= 0 ? "brand-" + id : "shield" }
    function osIcon(os) {
        switch ((os || "").toLowerCase()) {
        case "macos": case "darwin": return "brand-macos"
        case "ios": return "brand-ios"
        case "linux": return "brand-linux"
        case "windows": return "brand-windows"
        case "android": return "brand-android"
        case "freebsd": return "brand-freebsd"
        default: return "monitor"
        }
    }

    // Check results: pass / warn / fail / info / skip / running
    function statusColor(s) {
        switch (s) {
        case "pass": return green
        case "warn": return orange
        case "fail": return red
        case "info": return download
        default: return tertiary
        }
    }
    function statusIcon(s) {
        switch (s) {
        case "pass": return "check"
        case "warn": return "warning"
        case "fail": return "error"
        case "info": return "info"
        case "running": return "loading"
        default: return "skipped"
        }
    }
    function tint(c, a) { return Qt.rgba(c.r, c.g, c.b, a) }

    function ago(secs) {
        if (secs < 0) return ""
        if (secs < 60) return "just now"
        if (secs < 3600) return Math.floor(secs / 60) + " min ago"
        if (secs < 86400) return Math.floor(secs / 3600) + " h ago"
        return Math.floor(secs / 86400) + " d ago"
    }
    function duration(secs) {
        if (secs < 60) return Math.max(1, Math.round(secs)) + " s"
        if (secs < 3600) return Math.round(secs / 60) + " min"
        return (secs / 3600).toFixed(secs < 36000 ? 1 : 0) + " h"
    }

    function rate(n) { return n > 0 ? bytes(n) + "/s" : "Idle" }
    function rateZero(n) { return bytes(n) + "/s" }
}
