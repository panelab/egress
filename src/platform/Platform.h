#pragma once

#include "core/Types.h"

#include <QSet>

// Per-OS backends. Every function is called from the sampler thread, never the GUI thread,
// and must degrade to an empty result when the OS does not allow the read.
namespace platform {

// Byte counters for every interface, keyed by interface index (matches QNetworkInterface::index()).
QHash<int, IfaceCounters> interfaceCounters();

// Index of the interface the OS would use to reach a public address (1.1.1.1). -1 if unknown.
int internetRouteIndex();

// Resolvers in effect, including split-DNS scopes.
QList<DnsServer> dnsServers();

// Open sockets with owning process. *supported = false where the OS forbids it (Android 10+).
QList<Connection> connections(bool *supported);

// Lower-case executable names of running processes (provider detection).
QStringList processNames();

// Hardware hints per interface index: "Wi-Fi", "WireGuard Tunnel", "Wintun Userspace Tunnel", ...
QHash<int, QString> interfaceHints();

// Path of the Tailscale CLI, empty if not installed.
QString tailscaleBinary();

// Ask each running VPN client for its own state (connected, server, location). `running` holds
// provider ids whose process is up; clients without a CLI are skipped. Slow: call rarely.
QList<ProviderStatus> providerStatus(const QSet<QString> &running);

// Shared helpers (Platform_common.cpp)
QByteArray run(const QString &program, const QStringList &args, int timeoutMs = 3000);

} // namespace platform
