#pragma once

#include "../core/AppState.h"

#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QUrl>

namespace hiko {

// Interactive system-browser Microsoft OAuth 2.0 + PKCE authentication dialog (§3, §6).
// Never embeds a fake login page and never collects Microsoft passwords.
class MicrosoftAuthDialog : public QDialog {
    Q_OBJECT
public:
    explicit MicrosoftAuthDialog(AppState* state,
                                 const QString& reauthAccountId = QString(),
                                 QWidget* parent = nullptr);
    ~MicrosoftAuthDialog() override;

    const MicrosoftAuthResult& lastResult() const { return m_lastResult; }

protected:
    void reject() override;

private:
    void beginSignIn();
    void onStepChanged(MicrosoftAuthStep step, const QString& statusText);
    void onBrowserUrlReady(const QUrl& url);
    void onAuthenticationFinished(const MicrosoftAuthResult& result);

    AppState* m_state = nullptr;
    QString m_reauthAccountId;
    QUrl m_authorizeUrl;
    MicrosoftAuthResult m_lastResult;
    bool m_completed = false;

    QLabel* m_titleLbl = nullptr;
    QLabel* m_storageLbl = nullptr;
    QLabel* m_statusLbl = nullptr;
    QLabel* m_errorLbl = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_openBrowserBtn = nullptr;
    QPushButton* m_copyLinkBtn = nullptr;
    QPushButton* m_retryBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

} // namespace hiko
