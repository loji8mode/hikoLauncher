#pragma once

#include "../core/AppState.h"
#include "../core/ServerCompatibilityService.h"
#include "../core/ServerModClassifier.h"
#include "../core/ZeroTierService.h"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>

namespace hiko {

// Shareable Multiplayer Connection Invitation dialog (Milestone 4.2C, §§22-23).
// Never includes ZeroTier tokens, API keys, credentials, local paths, or supervisor paths.
class ServerInvitationDialog : public QDialog {
    Q_OBJECT
public:
    explicit ServerInvitationDialog(AppState* state, const QString& serverId, QWidget* parent = nullptr);

    QString invitationText() const;
    QString connectAddress() const { return m_inv.connectAddress; }

private:
    AppState* m_state = nullptr;
    QString m_serverId;
    MultiplayerInvitationOutput m_inv;
    QPlainTextEdit* m_textEdit = nullptr;
};

// Client-to-Server One-Click Connect dialog reusing ClientServerCompatReport (Milestone 4.2C, §24).
// Validates MC version, loader, missing required client mods, confirms running server & address,
// uses Minecraft 1.20+ Quick Play multiplayer where supported, and never silently mutates client mods.
class ConnectToServerDialog : public QDialog {
    Q_OBJECT
public:
    explicit ConnectToServerDialog(AppState* state, const QString& serverId, QWidget* parent = nullptr);

    bool launched() const { return m_launched; }
    QString selectedProfileId() const;

private:
    void evaluateSelectedProfile();
    static bool supportsQuickPlayMultiplayer(const QString& mcVersion);

    AppState* m_state = nullptr;
    QString m_serverId;
    QString m_connectAddr;
    bool m_launched = false;

    QComboBox* m_profileCombo = nullptr;
    QLabel* m_addrLbl = nullptr;
    QLabel* m_compatSummaryLbl = nullptr;
    QPlainTextEdit* m_detailsEdit = nullptr;
    QPushButton* m_launchBtn = nullptr;
    QPushButton* m_copyFallbackBtn = nullptr;
};

} // namespace hiko
