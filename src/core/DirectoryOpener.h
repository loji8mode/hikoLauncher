#pragma once

#include <QString>
#include <QStringList>

namespace hiko {

struct OpenDirectoryResult {
    bool ok = false;
    QString methodUsed;
    QString errorMessage;
};

// Centralized, KohikoDE-safe directory opener for Linux X11/Wayland desktops.
// Avoids broken xdg-desktop-portal sessions where systemd --user lacks DISPLAY
// by resolving the user's configured default inode/directory handler and launching
// it directly with structured QProcess arguments inheriting hikoLauncher's display env.
class DirectoryOpener {
public:
    static OpenDirectoryResult openDirectory(const QString& path, bool createIfMissing = false);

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
