#include "ProcessSignalGuard.h"

#include <QFileInfo>

#if defined(__unix__) || defined(__linux__)
#include <cerrno>
#include <csignal>
#include <cstring>
#endif

namespace hiko {

bool ProcessSignalGuard::isSigchldIgnoredOrNoWait(bool* isIgnoredOut, bool* hasNoCldWaitOut) {
    bool ignored = false;
    bool noWait = false;
#if defined(__unix__) || defined(__linux__)
    struct sigaction cur {};
    if (::sigaction(SIGCHLD, nullptr, &cur) == 0) {
        if ((cur.sa_flags & SA_SIGINFO) == 0 && cur.sa_handler == SIG_IGN) {
            ignored = true;
        }
#ifdef SA_NOCLDWAIT
        if ((cur.sa_flags & SA_NOCLDWAIT) != 0) {
            noWait = true;
        }
#endif
    }
#endif
    if (isIgnoredOut) *isIgnoredOut = ignored;
    if (hasNoCldWaitOut) *hasNoCldWaitOut = noWait;
    return ignored || noWait;
}

bool ProcessSignalGuard::isSigchldBlocked() {
#if defined(__unix__) || defined(__linux__)
    sigset_t mask;
    sigemptyset(&mask);
    if (::pthread_sigmask(SIG_SETMASK, nullptr, &mask) == 0) {
        return sigismember(&mask, SIGCHLD) == 1;
    }
#endif
    return false;
}

SigchldInitReport ProcessSignalGuard::normalizeSigchldForChildProcesses() {
    SigchldInitReport rep;

#if defined(__unix__) || defined(__linux__)
    // 1. Inspect and normalize SIGCHLD disposition (restore SIG_DFL with sa_flags = 0).
    struct sigaction oldAct {};
    if (::sigaction(SIGCHLD, nullptr, &oldAct) != 0) {
        rep.ok = false;
        rep.errorMessage = QString("sigaction(SIGCHLD) query failed: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        rep.summary = rep.errorMessage;
        return rep;
    }

    const bool hasSigInfo = (oldAct.sa_flags & SA_SIGINFO) != 0;
    rep.wasIgnored = (!hasSigInfo && oldAct.sa_handler == SIG_IGN);
#ifdef SA_NOCLDWAIT
    rep.hadNoCldWait = (oldAct.sa_flags & SA_NOCLDWAIT) != 0;
#endif
    rep.hadCustomHandler = hasSigInfo || (oldAct.sa_handler != SIG_DFL && oldAct.sa_handler != SIG_IGN);

    if (rep.wasIgnored || rep.hadNoCldWait || rep.hadCustomHandler) {
        struct sigaction newAct {};
        sigemptyset(&newAct.sa_mask);
        newAct.sa_handler = SIG_DFL;
        newAct.sa_flags = 0; // Explicitly clears SA_NOCLDWAIT and SA_SIGINFO
        if (::sigaction(SIGCHLD, &newAct, nullptr) != 0) {
            rep.ok = false;
            rep.errorMessage = QString("Failed to reset SIGCHLD disposition to SIG_DFL: %1")
                                   .arg(QString::fromLocal8Bit(std::strerror(errno)));
            rep.summary = rep.errorMessage;
            return rep;
        }
        rep.normalized = true;
    }

    // 2. Ensure SIGCHLD is not blocked in the process/main-thread signal mask.
    //    Do NOT alter any other signal in the mask.
    sigset_t oldMask;
    sigemptyset(&oldMask);
    if (::pthread_sigmask(SIG_SETMASK, nullptr, &oldMask) != 0) {
        rep.ok = false;
        rep.errorMessage = QString("pthread_sigmask query failed: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        rep.summary = rep.errorMessage;
        return rep;
    }

    if (sigismember(&oldMask, SIGCHLD) == 1) {
        rep.wasBlocked = true;
        sigset_t unblockSet;
        sigemptyset(&unblockSet);
        sigaddset(&unblockSet, SIGCHLD);
        const int rc = ::pthread_sigmask(SIG_UNBLOCK, &unblockSet, nullptr);
        if (rc != 0) {
            rep.ok = false;
            rep.errorMessage = QString("Failed to unblock SIGCHLD: %1").arg(QString::fromLocal8Bit(std::strerror(rc)));
            rep.summary = rep.errorMessage;
            return rep;
        }
        rep.normalized = true;
    }

    if (rep.normalized) {
        QStringList reasons;
        if (rep.wasIgnored) reasons << "inherited SIG_IGN";
        if (rep.hadNoCldWait) reasons << "inherited SA_NOCLDWAIT";
        if (rep.hadCustomHandler) reasons << "inherited non-default handler";
        if (rep.wasBlocked) reasons << "blocked in signal mask";
        rep.summary = QString("Normalized inherited SIGCHLD (%1) to SIG_DFL (unblocked) before Qt initialization.")
                          .arg(reasons.join(", "));
    } else {
        rep.summary = "SIGCHLD already normal (SIG_DFL, unblocked).";
    }
#else
    rep.summary = "SIGCHLD normalization not required on this platform.";
#endif

    return rep;
}

QString ProcessSignalGuard::describeProcessFailure(const QString& programLabel,
                                                   const QProcess& proc,
                                                   bool started,
                                                   bool finishedInTime,
                                                   int timeoutMs,
                                                   const QString& stderrText) {
    const QString label = programLabel.trimmed().isEmpty() ? QStringLiteral("Child process") : programLabel.trimmed();
    const QString cleanStderr = stderrText.trimmed();

    if (!started || proc.error() == QProcess::FailedToStart) {
        return QString("%1 failed to start: %2").arg(label, proc.errorString());
    }
    if (!finishedInTime || proc.error() == QProcess::Timedout) {
        return QString("%1 timed out after %2 ms.").arg(label).arg(timeoutMs);
    }
    if (proc.exitStatus() == QProcess::CrashExit) {
        QString msg = QString("%1 terminated abnormally (CrashExit, code %2, Qt error: %3).")
                          .arg(label)
                          .arg(proc.exitCode())
                          .arg(proc.errorString());
        if (!cleanStderr.isEmpty()) msg += " Details: " + cleanStderr;
        return msg;
    }
    QString msg = QString("%1 exited with code %2.").arg(label).arg(proc.exitCode());
    if (!cleanStderr.isEmpty()) {
        msg += " " + cleanStderr;
    }
    return msg;
}

QProcessEnvironment ProcessSignalGuard::cleanChildEnvironment(const QProcessEnvironment& base) {
    QProcessEnvironment env = base;
    if (env.contains("HIKO_ORIG_LD_LIBRARY_PATH_SET") || env.contains("HIKO_ORIG_LD_LIBRARY_PATH")) {
        const QString origLd = env.value("HIKO_ORIG_LD_LIBRARY_PATH");
        const bool wasSet = (env.value("HIKO_ORIG_LD_LIBRARY_PATH_SET") == "1") && !origLd.isEmpty();
        if (wasSet) {
            env.insert("LD_LIBRARY_PATH", origLd);
        } else {
            env.remove("LD_LIBRARY_PATH");
        }
        env.remove("HIKO_ORIG_LD_LIBRARY_PATH");
        env.remove("HIKO_ORIG_LD_LIBRARY_PATH_SET");
    }
    if (env.contains("HIKO_ORIG_QT_PLUGIN_PATH_SET") || env.contains("HIKO_ORIG_QT_PLUGIN_PATH")) {
        const QString origQt = env.value("HIKO_ORIG_QT_PLUGIN_PATH");
        const bool wasSet = (env.value("HIKO_ORIG_QT_PLUGIN_PATH_SET") == "1") && !origQt.isEmpty();
        if (wasSet) {
            env.insert("QT_PLUGIN_PATH", origQt);
        } else {
            env.remove("QT_PLUGIN_PATH");
        }
        env.remove("HIKO_ORIG_QT_PLUGIN_PATH");
        env.remove("HIKO_ORIG_QT_PLUGIN_PATH_SET");
    }
    return env;
}

} // namespace hiko
