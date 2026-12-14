#include "Monitor.h"
#include "platform/Updater.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSettings>
#include <QStandardPaths>

#include <cstring>
#include <memory>

static void setIdentity()
{
    QCoreApplication::setApplicationName(QStringLiteral("Egress"));
    QCoreApplication::setOrganizationName(QStringLiteral("Egress"));
}

// One-time move from the app's old name ("Networks"): history database, geo databases and
// settings. Runs before anything opens them; does nothing once the new folder exists.
static void migrateFromOldName()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString old = QDir::cleanPath(dir + QStringLiteral("/../../Networks/Networks"));
    if (!QFileInfo::exists(dir) && QFileInfo(old).isDir()) {
        QDir().mkpath(QFileInfo(dir).absolutePath());
        if (QDir().rename(old, dir))
            QDir().rmdir(QFileInfo(old).absolutePath()); // only if now empty
    }

    QSettings now;
    now.setFallbacksEnabled(false); // macOS otherwise lists the global domain's keys too
    if (now.allKeys().isEmpty()) {
        QSettings before(QStringLiteral("Networks"), QStringLiteral("Networks"));
        before.setFallbacksEnabled(false);
        const QStringList keys = before.allKeys();
        for (const QString &k : keys)
            now.setValue(k, before.value(k));
        if (!keys.isEmpty())
            before.clear();
    }
}

// `--headless`: no window. Records history and shares stats with the tailnet (for servers and
// machines without a display), so the Machines page elsewhere can show this one.
static int headless(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    setIdentity();
    migrateFromOldName();
    Monitor monitor;
    monitor.fleet()->shareForThisSession();
    qInfo("Egress headless: recording history and sharing stats on the tailnet (port %d)", int(Fleet::kPort));
    return app.exec();
}

int main(int argc, char *argv[])
{
#if defined(Q_OS_MACOS)
    // Tailscale.app's binary answers as the CLI only with this set (see platform::tailscaleBinary).
    qputenv("TAILSCALE_BE_CLI", "1");
#endif
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], "--headless") == 0)
            return headless(argc, argv);

    QGuiApplication app(argc, argv);
    setIdentity();
    QGuiApplication::setApplicationVersion(QStringLiteral(EGRESS_VERSION));
    migrateFromOldName();
    startUpdater();

    // Platform text rasterizer: same glyphs, hinting and weight as native apps (Qt's default
    // distance-field text looks softer and lighter at UI sizes).
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Egress", "Main");
    return app.exec();
}
