#pragma once

#include <QSet>
#include <QString>

namespace hiko {

// Persistent user preferences for system tray & automatic hiding behavior (Milestone 4.0A, §7).
struct TrayPreferences {
    bool enableSystemTray = true;          // Default enabled
    bool hideToTrayOnGameLaunch = true;    // Default enabled
    bool restoreOnGameExit = true;         // Default enabled
    bool minimizeToTray = false;           // Optional, default disabled
    bool closeToTray = false;              // Optional, default disabled
};

enum class WindowHideOrigin {
    Visible = 0,
    HiddenAutoOnGameLaunch,
    HiddenManuallyByUser
};

enum class TrayVisibilityAction {
    NoAction = 0,
    HideToTray,
    MinimizeFallback,
    RestoreWindow,
    RestoreWindowAndShowError
};

enum class CloseWindowDecision {
    CloseImmediately = 0,
    HideToTray,
    PromptUserConfirmation
};

// Pure, deterministic, widget-free state machine governing launcher window visibility,
// automatic game-launch hiding, multi-game tracking, manual user override respect,
// missing-tray fallback safety, and active-operation quit protection (Milestone 4.0A, §§5-8).
class TrayVisibilityPolicy {
public:
    WindowHideOrigin hideOrigin() const { return m_hideOrigin; }
    bool isWindowHidden() const { return m_hideOrigin != WindowHideOrigin::Visible; }
    bool userRestoredDuringGameSession() const { return m_userRestoredDuringGames; }
    int activeGameCount() const { return m_activeGames.size(); }
    const QSet<QString>& activeGames() const { return m_activeGames; }
    QString lastDiagnostic() const { return m_lastDiagnostic; }

    // Called ONLY after the actual Minecraft game process has successfully started
    // (never during downloads, installs, Java setup, or confirmation dialogs).
    TrayVisibilityAction onGameProcessStarted(const QString& sessionId,
                                              const TrayPreferences& prefs,
                                              bool trayAvailable) {
        const QString key = sessionId.isEmpty() ? QStringLiteral("default-game") : sessionId;
        m_activeGames.insert(key);
        m_lastDiagnostic.clear();

        if (!prefs.hideToTrayOnGameLaunch) {
            return TrayVisibilityAction::NoAction;
        }
        // Respect the user's explicit choice if they manually reopened the launcher during this game session.
        if (m_userRestoredDuringGames) {
            return TrayVisibilityAction::NoAction;
        }
        // Do not overwrite manual-hide state or hide repeatedly if already hidden.
        if (m_hideOrigin != WindowHideOrigin::Visible) {
            return TrayVisibilityAction::NoAction;
        }

        if (!prefs.enableSystemTray) {
            // Preserve non-tray behavior when tray integration is explicitly disabled.
            m_lastDiagnostic = QStringLiteral("System tray integration is disabled; keeping launcher visible.");
            return TrayVisibilityAction::NoAction;
        }
        if (!trayAvailable) {
            // Never make the application inaccessible when no desktop system tray is available.
            m_lastDiagnostic = QStringLiteral("No usable desktop system tray detected; minimizing launcher instead of hiding.");
            return TrayVisibilityAction::MinimizeFallback;
        }

        m_hideOrigin = WindowHideOrigin::HiddenAutoOnGameLaunch;
        return TrayVisibilityAction::HideToTray;
    }

    // Called when a game launch fails before or immediately after process startup.
    TrayVisibilityAction onGameLaunchFailed(const QString& sessionId) {
        const QString key = sessionId.isEmpty() ? QStringLiteral("default-game") : sessionId;
        m_activeGames.remove(key);
        if (m_activeGames.isEmpty()) {
            m_userRestoredDuringGames = false;
        }
        if (m_hideOrigin == WindowHideOrigin::HiddenAutoOnGameLaunch) {
            m_hideOrigin = WindowHideOrigin::Visible;
            m_lastDiagnostic = QStringLiteral("Minecraft failed to launch; restoring launcher to display error diagnostics.");
            return TrayVisibilityAction::RestoreWindowAndShowError;
        }
        return TrayVisibilityAction::NoAction;
    }

    // Called when a tracked Minecraft process exits (normally or with a crash).
    TrayVisibilityAction onGameExited(const QString& sessionId,
                                      bool crashed,
                                      const TrayPreferences& prefs) {
        const QString key = sessionId.isEmpty() ? QStringLiteral("default-game") : sessionId;
        m_activeGames.remove(key);

        // If other Minecraft processes are still running, do not auto-restore yet (§5).
        if (!m_activeGames.isEmpty()) {
            return TrayVisibilityAction::NoAction;
        }

        m_userRestoredDuringGames = false;

        if (m_hideOrigin == WindowHideOrigin::HiddenAutoOnGameLaunch) {
            if (crashed) {
                m_hideOrigin = WindowHideOrigin::Visible;
                m_lastDiagnostic = QStringLiteral("Minecraft crashed; restoring launcher to expose crash diagnostics.");
                return TrayVisibilityAction::RestoreWindowAndShowError;
            }
            if (prefs.restoreOnGameExit) {
                m_hideOrigin = WindowHideOrigin::Visible;
                return TrayVisibilityAction::RestoreWindow;
            }
        }
        return TrayVisibilityAction::NoAction;
    }

    // Called when the user explicitly restores/opens the launcher from the tray icon or menu.
    void onUserRestoredWindow() {
        m_hideOrigin = WindowHideOrigin::Visible;
        if (!m_activeGames.isEmpty()) {
            m_userRestoredDuringGames = true;
        }
    }

    // Called when the user explicitly hides the launcher to tray (close-to-tray, minimize-to-tray, or menu).
    bool onUserRequestedHideToTray(const TrayPreferences& prefs, bool trayAvailable) {
        if (!prefs.enableSystemTray || !trayAvailable) {
            m_lastDiagnostic = trayAvailable
                ? QStringLiteral("System tray integration is disabled; cannot hide to tray.")
                : QStringLiteral("No usable desktop system tray detected; keeping launcher accessible.");
            return false;
        }
        m_hideOrigin = WindowHideOrigin::HiddenManuallyByUser;
        return true;
    }

    // Called when the window is minimized by the user.
    TrayVisibilityAction onWindowMinimized(const TrayPreferences& prefs, bool trayAvailable) {
        if (m_hideOrigin != WindowHideOrigin::Visible) {
            return TrayVisibilityAction::NoAction;
        }
        if (prefs.enableSystemTray && prefs.minimizeToTray && trayAvailable) {
            m_hideOrigin = WindowHideOrigin::HiddenManuallyByUser;
            return TrayVisibilityAction::HideToTray;
        }
        return TrayVisibilityAction::NoAction;
    }

    // Called when tray availability changes or the user disables tray integration while hidden.
    TrayVisibilityAction onTrayStateChanged(bool trayEnabled, bool trayAvailable) {
        if ((!trayEnabled || !trayAvailable) && m_hideOrigin != WindowHideOrigin::Visible) {
            m_hideOrigin = WindowHideOrigin::Visible;
            m_lastDiagnostic = !trayEnabled
                ? QStringLiteral("System tray integration disabled while hidden; restoring launcher window.")
                : QStringLiteral("System tray became unavailable while hidden; restoring launcher window to prevent inaccessibility.");
            return TrayVisibilityAction::RestoreWindow;
        }
        return TrayVisibilityAction::NoAction;
    }

    // Pure decision for main-window close button (X).
    static CloseWindowDecision evaluateCloseRequest(const TrayPreferences& prefs,
                                                    bool trayAvailable,
                                                    int runningGames,
                                                    int runningServers,
                                                    int activeTransactions) {
        if (prefs.enableSystemTray && prefs.closeToTray && trayAvailable) {
            return CloseWindowDecision::HideToTray;
        }
        if (runningGames > 0 || runningServers > 0 || activeTransactions > 0) {
            return CloseWindowDecision::PromptUserConfirmation;
        }
        return CloseWindowDecision::CloseImmediately;
    }

    // Pure decision for explicit "Quit hikoLauncher" from tray menu or shortcut.
    static bool requiresQuitConfirmation(int runningGames,
                                         int runningServers,
                                         int activeTransactions) {
        return runningGames > 0 || runningServers > 0 || activeTransactions > 0;
    }

private:
    QSet<QString> m_activeGames;
    WindowHideOrigin m_hideOrigin = WindowHideOrigin::Visible;
    bool m_userRestoredDuringGames = false;
    QString m_lastDiagnostic;
};

} // namespace hiko
