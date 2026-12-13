#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>

namespace hiko {

struct OpenDirectoryResult {
    bool ok = false;
    QString methodUsed;
    QString errorMessage;
};

// Centralized, distribution-independent directory & browser opener for Linux X11, Wayland & Flatpak desktops.
// Uses xdg-open/portals inside Flatpak sandboxes and resolves the user's configured default desktop handler
// on native Linux while preserving DISPLAY/WAYLAND_DISPLAY and stripping AppImage LD_LIBRARY_PATH overrides.
class DirectoryOpener {
public:
    static OpenDirectoryResult openDirectory(const QString& path, bool createIfMissing = false);
    static bool openExternalUrl(const QUrl& url, QString* errorOut = nullptr);

    // Pure helpers exposed for deterministic unit testing
    static QString queryDefaultDirectoryDesktopId();
    static QString findDesktopFile(const QString& desktopId);
    static bool parseDesktopExecForDirectory(const QString& desktopFilePath,
                                             const QString& directoryPath,
                                             QString* programOut,
                                             QStringList* argsOut);
    static QStringList splitDesktopExecTokens(const QString& execLine);
};

} // namespace hiko
