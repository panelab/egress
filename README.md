<img src="assets/icon-512.png" width="96" height="96" alt="Egress icon">

# Egress

A cross-platform network visualizer (Qt Quick + C++20). See where your traffic goes:
which interface, which VPN or overlay (Tailscale, WireGuard, Mullvad, NordVPN, Proton, WARP,
ZeroTier, …), which DNS resolvers, which public IP and country you exit from, and which apps
talk to which hosts. It reads statistics only; it never captures packet contents.

## Install

macOS 14.4 or later on Apple silicon:

```sh
brew tap panelab/tap
brew trust --cask panelab/tap/egress
brew install --cask panelab/tap/egress
```

Or download the DMG from [Releases](https://github.com/panelab/egress/releases/latest) and drag Egress
to Applications. The app isn't notarized yet. The Homebrew cask clears the quarantine flag for you. For
the DMG, right-click Egress and choose Open the first time.

Egress updates itself through [Sparkle](https://sparkle-project.org): it checks once a day and asks
before installing. You can also choose **Egress > Check for Updates…**.

## Pages

| Page | What it shows |
|---|---|
| Overview | Live rates, internet route, VPN providers with server and exit country, top apps |
| Traffic map | Node graph: apps → interfaces → tunnels → destination networks |
| World | Destinations by country and network (ASN) |
| Apps / Connections | Per-app bandwidth; every socket with remote host, country, port and state |
| Interfaces | Each interface with addresses, rates and history |
| VPN & privacy | Path diagram, VPN bypass alerts, leak test, provider status |
| Timeline | Up to 7 days of traffic, apps, destinations and events |
| Tailscale / Machines | Tailnet peers, direct vs DERP-relayed topology, stats shared by other machines |

## Build

Requires Qt 6.6+ (Quick, QuickControls2, Network, Sql with the sqlite driver), zlib and CMake 3.21+.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
./build/Egress.app/Contents/MacOS/Egress   # macOS
./build/Egress                                  # Linux / Windows
```

Command-line options:

| Option | Effect |
|---|---|
| `--page N` | Open page N: 0 Overview … 9 Machines (same order as Ctrl+1 … Ctrl+0) |
| `--light`, `--dark` | Force the appearance for this run (the sidebar switch persists a choice) |
| `--leak-test` | Open VPN & privacy and run the leak test |
| `--headless` | No window: record history and share stats with your tailnet |

## Privacy features

**VPN bypass alert.** While a full-tunnel VPN is on, any app whose flows leave through the
physical interface (and is not the VPN client itself) is listed and badged in the sidebar.
macOS reads the per-flow interface; Linux and Windows infer it from the local address.

**Leak test.** It runs five checks:

1. Public IPv4, from `https://1.1.1.1/cdn-cgi/trace`.
2. Public IPv6, from `https://[2606:4700:4700::1111]/cdn-cgi/trace`.
3. DNS resolvers. It looks up a random `*.dnsleak.am.i.mullvad.net` name, then reads which resolvers asked, from `am.i.mullvad.net/dnsleak/<id>`.
4. Whether the exit country matches the VPN's.
5. Bypassing apps.

Requests go only to Cloudflare and Mullvad, and only when you press the button.

**Providers.** For each provider the app reports whether it is connected, the server and the exit
country. It gets these from the provider's CLI, called only while its process runs.

| Provider | CLI used |
|---|---|
| Tailscale | `tailscale` |
| Mullvad | `mullvad status -v` |
| Cloudflare WARP | `warp-cli status` |
| NordVPN and Meshnet | `nordvpn status` / `settings` |
| ExpressVPN | `expressvpnctl` |
| PIA | `piactl` |
| Proton | `protonvpn-cli` (Linux) |
| NetBird | `netbird status --json` |
| ZeroTier | `zerotier-cli` |
| WireGuard | `wg show` |
| Cisco Secure Client | `vpn state` |
| GlobalProtect | `globalprotect show --status` |

Zscaler and the others are detected from their processes and interfaces.

Limits:

- WireGuard endpoints and ZeroTier network details need root.
- Proton and GlobalProtect on macOS have no CLI, so only on/off is shown.

## History

Traffic is stored in `history.sqlite` in the app-data folder, which is `~/Library/Application Support/Egress/Egress` on macOS. The database runs in WAL mode on its own thread.

- Traffic totals: 10-second buckets.
- Per-app destinations: one row per minute, keeping each app's top 8.
- Events: VPN on/off, network or IP change, new app, bypass, leak result.

The window's sampler records while open. With recording on, a 5-second background tick keeps going after you leave the page. Data older than 7 days is purged. **Erase history…** deletes it all.

## Machines (tailnet sharing)

With **Share this machine's stats** on (or `--headless`), the app serves `GET /v1/status` on the
Tailscale IP, port 47760. The response is a JSON snapshot: rates, link, tunnel, exit country, top apps and bypassing apps.

- It binds only to the tailnet address and answers only tailnet peers.
- Other copies on your tailnet poll it every 5 s, only while the Machines page is open.
- A headless instance uses about 0.2 % CPU and 10 MB.

## Releasing (macOS)

1. Bump `project(Egress VERSION …)` in `CMakeLists.txt` and commit.
2. Run `tools/release.sh [notes.md]`. It:
   - builds and bundles Qt and Sparkle (`tools/package-macos.sh`);
   - makes `dist/Egress-<version>-arm64.dmg`, then signs it with the Sparkle key for keychain account `egress` and writes `dist/appcast.xml`;
   - publishes the GitHub release;
   - updates `Casks/egress.rb` in [panelab/homebrew-tap](https://github.com/panelab/homebrew-tap).

The app reads the appcast from `releases/latest/download/appcast.xml`. Back up the signing key, because
without it no installed copy will accept an update:
`generate_keys --account egress -x egress-sparkle.key` (from the Sparkle distribution). The public half is
`assets/sparkle-public-key.txt`. To redraw the icon, edit `assets/icon.svg` and run `tools/make-icns`.

## Layout

```
src/platform/   one backend per OS, all called from the sampler thread
  Platform_mac.cpp     sysctl NET_RT_IFLIST2, route get, scutil --dns, nettop, lsof, libproc
  Platform_linux.cpp   /proc/net/{dev,tcp,udp}, ip route get, resolv.conf + resolvectl (also Android)
  Platform_win.cpp     GetIfTable2, GetBestInterface, GetAdaptersAddresses, GetExtendedTcp/UdpTable
  Platform_common.cpp  provider CLIs (cached tool lookup, vfork launches)
src/core/
  Sampler       worker thread: 1 s ticks in the foreground, 5 s in the background
  Classifier    interface kind + VPN provider detection, address scope, known resolvers
  Monitor       QML singleton: snapshots → models, bypass detection, public IP, events
  LeakTest      IPv4 / IPv6 / DNS / country / bypass checks
  History       SQLite store on its own thread, batched writes, range queries
  Fleet         tailnet status endpoint + peer polling, topology graph
  FlowGraph, WorldMap, Topology, TimeChart, Sparkline   scene-graph renderers
  RowModel      keyed-diff list model (dataChanged with exact roles, no resets)
src/geo/        DB-IP lite country + ASN databases, downloaded once
qml/            pages and components
qml/icons       Lucide (ISC) UI icons, Simple Icons (CC0) brand marks
qml/flags       circle-flags (MIT) country flags
tools/gen_icons.py   regenerates qml/icons and qml/flags from Iconify JSON packages
```

To regenerate the icons, download `@iconify-json/lucide`, `@iconify-json/simple-icons` and
`@iconify-json/circle-flags` (`icons.json` from each package on jsDelivr), then run:

```sh
python3 tools/gen_icons.py lucide.json simple-icons.json qml/icons circle-flags.json qml/flags
```

## Platform support

| | macOS | Linux | Windows | Android |
|---|---|---|---|---|
| Interfaces, rates, VPN/Tailscale detection | yes | yes | yes (untested) | yes |
| Internet route, DNS | yes | yes | yes (untested) | partial |
| Connections per app | own user (all with sudo) | own user (all as root) | yes (untested) | blocked by OS since Android 10 |
| Per-app bandwidth | yes (nettop) | TCP only (`ss` TCP_INFO) | untested | no |
| Bypass detection | per-flow interface | local address | local address (untested) | no |
| Tailscale peers, Machines | yes | yes | yes (untested) | no CLI |

Country and network data: [DB-IP](https://db-ip.com) Lite, CC BY 4.0.

## Roadmap

- DNS query log via libpcap on port 53 (needs BPF permission / Npcap)
- Android: VpnService-based local capture
- Windows: ETW per-app bytes
