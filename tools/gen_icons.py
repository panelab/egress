#!/usr/bin/env python3
"""Write qml/icons/*.svg from Iconify icon sets (the sets behind https://icones.js.org).

UI glyphs come from Lucide (ISC), provider and OS marks from Simple Icons (CC0).
Download the sets once, then run:

    curl -o lucide.json https://cdn.jsdelivr.net/npm/@iconify-json/lucide/icons.json
    curl -o simple.json https://cdn.jsdelivr.net/npm/@iconify-json/simple-icons/icons.json
    curl -o circle-flags.json https://cdn.jsdelivr.net/npm/@iconify-json/circle-flags/icons.json
    python3 tools/gen_icons.py lucide.json simple.json qml/icons [circle-flags.json qml/flags]

Flags come from circle-flags (MIT): round, full color, one file per ISO 3166 code, "xx" for unknown.

Icons are written black; Icon.qml tints them per state, so one file serves every color.
"""
import json
import os
import sys

# app name -> lucide name
LUCIDE = {
    "overview": "activity", "map": "waypoints", "globe": "globe", "apps": "layout-grid",
    "connections": "arrow-left-right", "interfaces": "network", "app": "app-window", "laptop": "laptop",
    "cloud": "cloud", "refresh": "refresh-cw", "shield": "shield", "wifi": "wifi",
    "shield-alert": "shield-alert", "shield-check": "shield-check", "shield-x": "shield-x",
    "history": "history", "server": "server", "monitor": "monitor", "sun": "sun", "moon": "moon",
    "sun-moon": "sun-moon", "ethernet": "ethernet-port", "lock": "lock", "lock-open": "lock-open",
    "route": "route", "warning": "triangle-alert", "check": "circle-check", "error": "circle-x",
    "pending": "circle-dashed", "loading": "loader-circle", "down": "arrow-down", "up": "arrow-up",
    "phone": "smartphone", "router": "router", "radar": "radar", "clock": "clock", "chevron": "chevron-right",
    "info": "info", "earth": "earth", "home": "house", "building": "building-2", "skipped": "circle-minus",
    "cellular": "radio-tower", "share": "share-2", "play": "play", "dns": "book-open-text", "bypass": "split",
    "globe-lock": "globe-lock", "settings": "settings", "close": "x", "search": "search", "tablet": "tablet",
    "box": "box", "tailnet": "share-2", "relay": "radio", "plug": "plug", "power": "power",
    "machines": "monitor-smartphone", "leak": "droplets", "privacy": "shield-half", "dot": "circle",
}

# app name -> simple-icons name
BRANDS = {
    "tailscale": "tailscale", "wireguard": "wireguard", "warp": "cloudflare", "cloudflare": "cloudflare",
    "mullvad": "mullvad", "proton": "protonvpn", "zerotier": "zerotier", "nordvpn": "nordvpn",
    "cisco": "cisco", "globalprotect": "paloaltonetworks", "forti": "fortinet", "openvpn": "openvpn",
    "expressvpn": "expressvpn", "surfshark": "surfshark", "pia": "privateinternetaccess",
    "macos": "apple", "ios": "apple", "linux": "linux", "android": "android", "windows": "windows",
    "freebsd": "freebsd",
}


def svg(icon, width, height, filled):
    body = icon["body"].replace("currentColor", "#000")
    w = icon.get("width", width)
    h = icon.get("height", height)
    fill = ' fill="#000"' if filled else ""
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}"{fill}>{body}</svg>\n'


def main():
    lucide = json.load(open(sys.argv[1]))
    simple = json.load(open(sys.argv[2]))
    out = sys.argv[3]
    missing = []
    for name, src in LUCIDE.items():
        icon = lucide["icons"].get(src) or lucide["icons"].get(lucide.get("aliases", {}).get(src, {}).get("parent", ""))
        if not icon:
            missing.append("lucide:" + src)
            continue
        open(os.path.join(out, name + ".svg"), "w").write(svg(icon, lucide.get("width", 24), lucide.get("height", 24), False))
    for name, src in BRANDS.items():
        icon = simple["icons"].get(src) or simple["icons"].get(simple.get("aliases", {}).get(src, {}).get("parent", ""))
        if not icon:
            missing.append("simple-icons:" + src)
            continue
        open(os.path.join(out, "brand-" + name + ".svg"), "w").write(svg(icon, simple.get("width", 24), simple.get("height", 24), True))
    if len(sys.argv) > 5:
        flags = json.load(open(sys.argv[4]))
        fw, fh = flags.get("width", 512), flags.get("height", 512)
        os.makedirs(sys.argv[5], exist_ok=True)
        for code, icon in flags["icons"].items():
            if len(code) == 2:
                body = icon["body"]
                open(os.path.join(sys.argv[5], code + ".svg"), "w").write(
                    f'<svg xmlns="http://www.w3.org/2000/svg" width="{fw}" height="{fh}" viewBox="0 0 {fw} {fh}">{body}</svg>\n')
    if missing:
        print("missing:", ", ".join(missing))


if __name__ == "__main__":
    main()
