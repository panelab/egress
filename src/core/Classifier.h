#pragma once

#include "Types.h"

// Known VPN / overlay providers and how to recognise them.
struct ProviderDef {
    QString id;
    QString name;
    QStringList processes;   // lower-case executable names, matched by prefix
    QStringList ifPrefixes;  // lower-case interface name prefixes
    QStringList hintWords;   // lower-case words in the adapter description (Windows) / hardware port
};

const QList<ProviderDef> &providerDefs();

struct IfaceClass {
    QString kind;      // wifi, ethernet, cellular, vpn, tailscale, loopback, system, other
    QString provider;  // ProviderDef::id when known
};

IfaceClass classifyInterface(const IfaceInfo &f);

// Remote endpoint scope: listen, loopback, tailscale, lan, multicast, internet
QString addressScope(const QString &addr);

// Friendly name for a known public resolver ("Cloudflare", "Tailscale MagicDNS", "Router / LAN", ...)
QString resolverName(const QString &addr);

bool isPhysicalKind(const QString &kind);
bool isTunnelKind(const QString &kind);
