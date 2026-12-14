#pragma once

// Starts the app's updater: Sparkle on macOS (when bundled), nothing elsewhere yet.
#if defined(Q_OS_MACOS) || defined(__APPLE__)
void startUpdater();
#else
inline void startUpdater() {}
#endif
