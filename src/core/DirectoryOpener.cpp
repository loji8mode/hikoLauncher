#include "DirectoryOpener.h"
#include "ProcessSignalGuard.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTextStream>
#include <QUrl>

namespace hiko {

static QString readMimeAppsDefaultForDirectory(const QString& mimeAppsPath) {
    QFile f(mimeAppsPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};

    bool inDefaultSection = false;
    QTextStream in(&f);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        if (line.startsWith('[')) {
            inDefaultSection = (line == "[Default Applications]");
            continue;
        }
        if (!inDefaultSection) continue;
        const int eq = line.indexOf('=');
        if (eq <= 0) continue;
        const QString key = line.left(eq).trimmed();
        if (key == "inode/directory") {
            const QString val = line.mid(eq + 1).trimmed();
            // First desktop entry before any ';'
            const QString first = val.section(';', 0, 0).trimmed();
            if (!first.isEmpty()) return first;
        }
    }
    return {};
}

QString DirectoryOpener::queryDefaultDirectoryDesktopId() {
    // 1. Check XDG mimeapps.list hierarchy directly (fast, non-blocking, respects user choice)
    QStringList mimeFiles;
    const QString xdgConfigHome = qEnvironmentVariable("XDG_CONFIG_HOME");
    const QString configBase = xdgConfigHome.isEmpty() ? (QDir::homePath() + "/.config") : xdgConfigHome;
    const QString currentDesktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower();

    if (!currentDesktop.isEmpty()) {
        const QStringList desktops = currentDesktop.split(':', Qt::SkipEmptyParts);
        for (const QString& de : desktops) {
            mimeFiles << (configBase + "/" + de + "-mimeapps.list");
        }
    }
    mimeFiles << (configBase + "/mimeapps.list");

    const QString xdgDataHome = qEnvironmentVariable("XDG_DATA_HOME");
    const QString dataBase = xdgDataHome.isEmpty() ? (QDir::homePath() + "/.local/share") : xdgDataHome;
    mimeFiles << (dataBase + "/applications/mimeapps.list");
    mimeFiles << "/etc/xdg/mimeapps.list";
    mimeFiles << "/usr/share/applications/mimeapps.list";

    for (const QString& path : mimeFiles) {
        const QString found = readMimeAppsDefaultForDirectory(path);
        if (!found.isEmpty()) return found;
    }

    // 2. Fallback to xdg-mime query default inode/directory (with tight timeout)
    const QString xdgMime = QStandardPaths::findExecutable("xdg-mime");
    if (!xdgMime.isEmpty()) {
        QProcess p;
        p.start(xdgMime, {"query", "default", "inode/directory"});
        if (p.waitForStarted(1000)) {
            if (!p.waitForFinished(1500)) {
                p.kill();
                p.waitForFinished(500);
            } else if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                const QString out = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
                if (!out.isEmpty()) return out;
            }
        }
    }

    return {};
}

QString DirectoryOpener::findDesktopFile(const QString& desktopId) {
    if (desktopId.isEmpty() || desktopId.contains("..")) return {};

    QStringList searchDirs;
    const QString xdgDataHome = qEnvironmentVariable("XDG_DATA_HOME");
    searchDirs << ((xdgDataHome.isEmpty() ? (QDir::homePath() + "/.local/share") : xdgDataHome) + "/applications");

    const QString xdgDataDirs = qEnvironmentVariable("XDG_DATA_DIRS");
    const QStringList sysDirs = xdgDataDirs.isEmpty()
                                    ? QStringList{"/usr/local/share", "/usr/share"}
                                    : xdgDataDirs.split(':', Qt::SkipEmptyParts);
    for (const QString& d : sysDirs) {
        searchDirs << (d + "/applications");
    }

    for (const QString& dir : searchDirs) {
        const QString direct = QDir(dir).filePath(desktopId);
        if (QFileInfo::exists(direct) && QFileInfo(direct).isFile()) return direct;
        // Desktop Entry spec also allows vendor-app.desktop -> vendor/app.desktop
        if (desktopId.contains('-')) {
            QString nested = desktopId;
            nested.replace('-', '/');
            const QString alt = QDir(dir).filePath(nested);
            if (QFileInfo::exists(alt) && QFileInfo(alt).isFile()) return alt;
        }
    }
    return {};
}

QStringList DirectoryOpener::splitDesktopExecTokens(const QString& execLine) {
    QStringList tokens;
    QString current;
    bool inDoubleQuote = false;
    bool inSingleQuote = false;
    bool escaped = false;

    for (int i = 0; i < execLine.size(); ++i) {
        const QChar c = execLine[i];
        if (escaped) {
            current.append(c);
            escaped = false;
            continue;
        }
        if (c == '\\' && !inSingleQuote) {
            escaped = true;
            continue;
        }
        if (c == '"' && !inSingleQuote) {
            inDoubleQuote = !inDoubleQuote;
            continue;
        }
        if (c == '\'' && !inDoubleQuote) {
            inSingleQuote = !inSingleQuote;
            continue;
        }
        if (c.isSpace() && !inDoubleQuote && !inSingleQuote) {
            if (!current.isEmpty()) {
                tokens.push_back(current);
                current.clear();
            }
            continue;
        }
        current.append(c);
    }
    if (!current.isEmpty()) tokens.push_back(current);
    return tokens;
}

bool DirectoryOpener::parseDesktopExecForDirectory(const QString& desktopFilePath,
                                                   const QString& directoryPath,
                                                   QString* programOut,
                                                   QStringList* argsOut) {
    QFile f(desktopFilePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;

    bool inDesktopEntry = false;
    QString execLine;
    QString tryExec;
    bool isTerminal = false;

    QTextStream in(&f);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        if (line.startsWith('[')) {
            inDesktopEntry = (line == "[Desktop Entry]");
            continue;
        }
        if (!inDesktopEntry) continue;
        if (line.startsWith("Exec=") && execLine.isEmpty()) {
            execLine = line.mid(5).trimmed();
        } else if (line.startsWith("TryExec=") && tryExec.isEmpty()) {
            tryExec = line.mid(8).trimmed();
        } else if (line.startsWith("Terminal=")) {
            isTerminal = (line.mid(9).trimmed().compare("true", Qt::CaseInsensitive) == 0);
        }
    }

    if (execLine.isEmpty() || isTerminal) return false;
    if (!tryExec.isEmpty()) {
        const QString resolvedTry = QFileInfo(tryExec).isAbsolute() ? tryExec : QStandardPaths::findExecutable(tryExec);
        if (resolvedTry.isEmpty() || !QFileInfo(resolvedTry).isExecutable()) return false;
    }

    const QStringList rawTokens = splitDesktopExecTokens(execLine);
    if (rawTokens.isEmpty()) return false;

    const QString rawProgram = rawTokens.first();
    const QString resolvedProgram = QFileInfo(rawProgram).isAbsolute()
                                        ? rawProgram
                                        : QStandardPaths::findExecutable(rawProgram);
    if (resolvedProgram.isEmpty() || !QFileInfo(resolvedProgram).isExecutable()) return false;

    const QString fileNameLower = QFileInfo(resolvedProgram).fileName().toLower();
    // Local file path handles Unicode/spaces cleanly for native Linux file managers like pcmanfm/thunar/dolphin.
    const bool preferLocalPathForUri = (fileNameLower == "pcmanfm" || fileNameLower == "pcmanfm-qt" ||
                                        fileNameLower == "thunar" || fileNameLower == "spacefm" ||
                                        fileNameLower == "dolphin" || fileNameLower == "nautilus" ||
                                        fileNameLower == "nemo" || fileNameLower == "caja");
    const QString encodedUri = QUrl::fromLocalFile(directoryPath).toString(QUrl::FullyEncoded);

    QStringList finalArgs;
    bool insertedPath = false;
    for (int i = 1; i < rawTokens.size(); ++i) {
        const QString& tok = rawTokens[i];
        if (tok == "%f" || tok == "%F") {
            finalArgs.push_back(directoryPath);
            insertedPath = true;
        } else if (tok == "%u" || tok == "%U") {
            finalArgs.push_back(preferLocalPathForUri ? directoryPath : encodedUri);
            insertedPath = true;
        } else if (tok == "%i" || tok == "%c" || tok == "%k" || tok == "%d" || tok == "%D" ||
                   tok == "%n" || tok == "%N" || tok == "%v" || tok == "%m") {
            // Optional Desktop Entry metadata tokens — omit safely
            continue;
        } else if (tok.contains("%f") || tok.contains("%F")) {
            QString replaced = tok;
            replaced.replace("%f", directoryPath);
            replaced.replace("%F", directoryPath);
            finalArgs.push_back(replaced);
            insertedPath = true;
        } else if (tok.contains("%u") || tok.contains("%U")) {
            QString replaced = tok;
            const QString val = preferLocalPathForUri ? directoryPath : encodedUri;
            replaced.replace("%u", val);
            replaced.replace("%U", val);
            finalArgs.push_back(replaced);
            insertedPath = true;
        } else {
            finalArgs.push_back(tok);
        }
    }
    if (!insertedPath) {
        finalArgs.push_back(directoryPath);
    }

    if (programOut) *programOut = resolvedProgram;
    if (argsOut) *argsOut = finalArgs;
    return true;
}

static bool launchDetachedWithDisplayEnv(const QString& program, const QStringList& args, qint64* pidOut = nullptr) {
    QProcess proc;
    proc.setProgram(program);
    proc.setArguments(args);
    // Explicitly inherit hikoLauncher's DISPLAY/XAUTHORITY while stripping AppImage LD_LIBRARY_PATH overrides
    proc.setProcessEnvironment(ProcessSignalGuard::cleanChildEnvironment());
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.setStandardOutputFile(QProcess::nullDevice());
    proc.setStandardErrorFile(QProcess::nullDevice());
    return proc.startDetached(pidOut);
}

OpenDirectoryResult DirectoryOpener::openDirectory(const QString& path, bool createIfMissing) {
    if (path.trimmed().isEmpty()) {
        return {false, {}, "Directory path is empty."};
    }

    QFileInfo fi(path);
    if (!fi.exists()) {
        if (createIfMissing) {
            if (!QDir().mkpath(path)) {
                return {false, {}, QString("Directory does not exist and could not be created: %1").arg(path)};
            }
            fi.refresh();
        } else {
            return {false, {}, QString("Directory does not exist: %1").arg(path)};
        }
    }
    if (!fi.isDir()) {
        return {false, {}, QString("Path is not a directory: %1").arg(path)};
    }

    const QString absPath = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
    QStringList attemptedErrors;

    // Tier 0 (Flatpak sandbox): xdg-open delegates cleanly to org.freedesktop.portal.OpenURI
    if (QFileInfo::exists(QStringLiteral("/.flatpak-info")) || !qEnvironmentVariable("FLATPAK_ID").isEmpty()) {
        const QString xdgOpen = QStandardPaths::findExecutable("xdg-open");
        if (!xdgOpen.isEmpty()) {
            qint64 pid = 0;
            if (launchDetachedWithDisplayEnv(xdgOpen, {absPath}, &pid)) {
                return {true, QStringLiteral("Flatpak portal (xdg-open)"), {}};
            }
            attemptedErrors << QStringLiteral("Flatpak xdg-open failed");
        }
    }

    // Tier 1: Respect user's configured default inode/directory handler (.desktop), launched directly
    // with hikoLauncher's DISPLAY/WAYLAND_DISPLAY environment (works on KDE/GNOME/XFCE/KohikoDE).
    const QString desktopId = queryDefaultDirectoryDesktopId();
    if (!desktopId.isEmpty()) {
        const QString desktopFile = findDesktopFile(desktopId);
        if (!desktopFile.isEmpty()) {
            QString prog;
            QStringList args;
            if (parseDesktopExecForDirectory(desktopFile, absPath, &prog, &args)) {
                qint64 pid = 0;
                if (launchDetachedWithDisplayEnv(prog, args, &pid)) {
                    return {true, QString("Default file manager (%1 via %2)").arg(QFileInfo(prog).fileName(), desktopId), {}};
                }
                attemptedErrors << QString("Failed to start default file manager '%1' (%2)").arg(prog, desktopId);
            } else {
                attemptedErrors << QString("Default desktop entry '%1' did not provide a usable executable").arg(desktopId);
            }
        } else {
            attemptedErrors << QString("Configured default desktop file '%1' not found").arg(desktopId);
        }
    }

    // Tier 2: Standard Linux xdg-open before direct file-manager probing on GNOME/KDE/XFCE
    const QString xdgOpenPrimary = QStandardPaths::findExecutable("xdg-open");
    if (!xdgOpenPrimary.isEmpty() && !qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains("kohiko", Qt::CaseInsensitive)) {
        qint64 pid = 0;
        if (launchDetachedWithDisplayEnv(xdgOpenPrimary, {absPath}, &pid)) {
            return {true, QStringLiteral("xdg-open"), {}};
        }
        attemptedErrors << QStringLiteral("Failed to start xdg-open");
    }

    // Tier 3: Reliable direct Linux file manager fallback across KDE/GNOME/XFCE/Cinnamon/MATE/LXQt/KohikoDE
    const QStringList fallbackFms = {
        "dolphin", "nautilus", "thunar", "nemo", "pcmanfm-qt", "pcmanfm", "caja", "spacefm", "krusader"
    };
    for (const QString& fm : fallbackFms) {
        const QString exe = QStandardPaths::findExecutable(fm);
        if (!exe.isEmpty() && QFileInfo(exe).isExecutable()) {
            qint64 pid = 0;
            if (launchDetachedWithDisplayEnv(exe, {absPath}, &pid)) {
                return {true, QString("Direct file manager fallback (%1)").arg(fm), {}};
            }
            attemptedErrors << QString("Failed to start fallback file manager '%1'").arg(fm);
        }
    }

    // Tier 4: Final xdg-open fallback
    if (!xdgOpenPrimary.isEmpty()) {
        qint64 pid = 0;
        if (launchDetachedWithDisplayEnv(xdgOpenPrimary, {absPath}, &pid)) {
            return {true, "xdg-open", {}};
        }
        attemptedErrors << "Failed to start xdg-open";
    }

    return {false, {},
            QString("Unable to open directory '%1'. No supported file manager could be launched.\nDetails: %2")
                .arg(absPath, attemptedErrors.isEmpty() ? "No file manager executable found in PATH." : attemptedErrors.join("; "))};
}

bool DirectoryOpener::openExternalUrl(const QUrl& url, QString* errorOut) {
    if (!url.isValid() || (url.scheme() != QStringLiteral("https") && url.scheme() != QStringLiteral("http"))) {
        if (errorOut) *errorOut = QStringLiteral("Refusing to open non-HTTP(S) external URL.");
        return false;
    }
    const QString urlStr = url.toString(QUrl::FullyEncoded);
    const QStringList openers = {QStringLiteral("xdg-open"), QStringLiteral("gio"), QStringLiteral("kde-open")};
    for (const QString& opener : openers) {
        const QString exe = QStandardPaths::findExecutable(opener);
        if (exe.isEmpty()) continue;
        const QStringList args = (opener == QStringLiteral("gio"))
                                     ? QStringList{QStringLiteral("open"), urlStr}
                                     : QStringList{urlStr};
        qint64 pid = 0;
        if (launchDetachedWithDisplayEnv(exe, args, &pid)) {
            return true;
        }
    }
    if (errorOut) *errorOut = QStringLiteral("No Linux URL opener (xdg-open/gio/kde-open) was found in PATH.");
    return false;
}

} // namespace hiko
