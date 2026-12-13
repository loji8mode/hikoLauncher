// Headless persistent local dedicated server supervisor for hikoLauncher (Milestone 4.2B, §§10-15).
// Strictly widget-free (ZERO Qt6::Widgets, ZERO Qt6::Gui, ZERO X11 display required).
#include "../core/ProcessSignalGuard.h"
#include "ServerSupervisorDaemon.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QSocketNotifier>
#include <csignal>
#include <iostream>
#include <sys/socket.h>
#include <unistd.h>

namespace {
int g_sigFd[2] = {-1, -1};

void posixTermHandler(int) {
    if (g_sigFd[0] >= 0) {
        const char b = 1;
        const ssize_t ignored = ::write(g_sigFd[0], &b, 1);
        (void)ignored;
    }
}
} // namespace

int main(int argc, char* argv[]) {
    // Normalize inherited SIGCHLD BEFORE QCoreApplication init so QProcess reaping works cleanly!
    hiko::ProcessSignalGuard::normalizeSigchldForChildProcesses();

    QCoreApplication app(argc, argv);
    app.setApplicationName("hikoServerSupervisor");
    app.setApplicationVersion("0.6.0");
    app.setOrganizationName("hikoLauncher");

    QCommandLineParser parser;
    parser.setApplicationDescription("hikoLauncher headless dedicated Minecraft server supervisor");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption dataDirOpt("data-dir", "Isolated hikoLauncher data root directory.", "dir");
    QCommandLineOption noIdleExitOpt("no-idle-exit", "Keep supervisor alive even when no servers or GUI clients are active.");
    QCommandLineOption idleSecOpt("idle-exit-seconds", "Seconds before exiting when idle (0 servers and 0 GUI clients).", "sec", "20");
    parser.addOption(dataDirOpt);
    parser.addOption(noIdleExitOpt);
    parser.addOption(idleSecOpt);
    parser.process(app);

    const QString dataDir = parser.isSet(dataDirOpt) ? parser.value(dataDirOpt) : QString();
    const bool autoExitIdle = !parser.isSet(noIdleExitOpt);
    const int idleSec = parser.value(idleSecOpt).toInt();

    hiko::ServerSupervisorDaemon daemon(dataDir, autoExitIdle, idleSec);
    QString startErr;
    if (!daemon.start(&startErr)) {
        std::cerr << "[hikoServerSupervisor] Startup failed: " << startErr.toStdString() << "\n";
        return 1;
    }

    QObject::connect(&daemon, &hiko::ServerSupervisorDaemon::shutdownCompleted, &app, &QCoreApplication::quit);

    // Safe POSIX SIGTERM/SIGINT handling via Unix socketpair -> QSocketNotifier on the Qt event loop
    QSocketNotifier* sigNotifier = nullptr;
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, g_sigFd) == 0) {
        struct sigaction sa{};
        sa.sa_handler = posixTermHandler;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESTART;
        ::sigaction(SIGTERM, &sa, nullptr);
        ::sigaction(SIGINT, &sa, nullptr);

        sigNotifier = new QSocketNotifier(g_sigFd[1], QSocketNotifier::Read, &app);
        QObject::connect(sigNotifier, &QSocketNotifier::activated, &app, [&]() {
            sigNotifier->setEnabled(false);
            char tmp = 0;
            const ssize_t ignored = ::read(g_sigFd[1], &tmp, 1);
            (void)ignored;
            daemon.shutdownGracefully(true);
        });
    }

    const int rc = app.exec();
    if (g_sigFd[0] >= 0) ::close(g_sigFd[0]);
    if (g_sigFd[1] >= 0) ::close(g_sigFd[1]);
    return rc;
}
