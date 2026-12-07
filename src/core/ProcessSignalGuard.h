#pragma once

#include <QProcess>
#include <QProcessEnvironment>
#include <QString>

namespace hiko {

struct SigchldInitReport {
    bool ok = true;
    bool normalized = false;
    bool wasIgnored = false;
    bool hadNoCldWait = false;
    bool hadCustomHandler = false;
    bool wasBlocked = false;
    QString errorMessage;
    QString summary;
};

// Normalizes inherited POSIX SIGCHLD signal disposition & thread signal mask
// before Qt / QProcess / worker threads initialize.
//
// Background: Some Linux desktop launchers (including KohikoDE's app launcher)
// spawn child processes with SIGCHLD=SIG_IGN (or SA_NOCLDWAIT / blocked SIGCHLD).
// On Linux, SIGCHLD=SIG_IGN causes the kernel to auto-reap children so waitpid()
// returns ECHILD, making Qt QProcess report CrashExit even when a child exited 0.
//
// This guard restores SIG_DFL (flags=0) and unblocks SIGCHLD without touching
// unrelated signals and without installing any custom handler that competes with Qt.
class ProcessSignalGuard {
public:
    static SigchldInitReport normalizeSigchldForChildProcesses();

    // Query current SIGCHLD state (useful for diagnostics & automated tests).
    static bool isSigchldIgnoredOrNoWait(bool* isIgnoredOut = nullptr, bool* hasNoCldWaitOut = nullptr);
    static bool isSigchldBlocked();

    // Build accurate human-readable failure diagnostics for a finished/failed QProcess.
    static QString describeProcessFailure(const QString& programLabel,
                                          const QProcess& proc,
                                          bool started,
                                          bool finishedInTime,
                                          int timeoutMs,
                                          const QString& stderrText = QString());

    // Restores pre-AppImage LD_LIBRARY_PATH and QT_PLUGIN_PATH from HIKO_ORIG_* variables
    // so AppImage-bundled libraries never leak into spawned Java/Minecraft/file-manager processes (HIKO-SEC-016).
    static QProcessEnvironment cleanChildEnvironment(
        const QProcessEnvironment& base = QProcessEnvironment::systemEnvironment());
};

} // namespace hiko
