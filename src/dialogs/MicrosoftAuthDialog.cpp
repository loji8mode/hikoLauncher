#include "MicrosoftAuthDialog.h"
#include "../core/DirectoryOpener.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace hiko {

MicrosoftAuthDialog::MicrosoftAuthDialog(AppState* state,
                                         const QString& reauthAccountId,
                                         QWidget* parent)
    : QDialog(parent), m_state(state), m_reauthAccountId(reauthAccountId) {
    setWindowTitle(reauthAccountId.isEmpty()
                       ? QStringLiteral("Sign in with Microsoft")
                       : QStringLiteral("Reauthenticate Microsoft Account"));
    setModal(true);
    resize(540, 310);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 18);
    root->setSpacing(12);

    m_titleLbl = new QLabel(
        reauthAccountId.isEmpty()
            ? QStringLiteral("Sign in with your Microsoft account to verify Minecraft: Java Edition ownership.")
            : QStringLiteral("Reauthenticate your Microsoft account in your system web browser."),
        this);
    m_titleLbl->setWordWrap(true);
    m_titleLbl->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 13px;"));
    root->addWidget(m_titleLbl);

    auto* securityNote = new QLabel(
        QStringLiteral("hikoLauncher uses official Microsoft OAuth 2.0 + PKCE in your system browser. "
                       "Your Microsoft password is never entered into or seen by hikoLauncher."),
        this);
    securityNote->setObjectName(QStringLiteral("MutedText"));
    securityNote->setWordWrap(true);
    root->addWidget(securityNote);

    m_storageLbl = new QLabel(this);
    m_storageLbl->setWordWrap(true);
    if (m_state) {
        const auto& store = m_state->secretStore();
        m_storageLbl->setText(QStringLiteral("Credential Storage: %1").arg(store.statusDescription()));
        if (!store.isPersistent()) {
            m_storageLbl->setStyleSheet(
                QStringLiteral("QLabel { background: rgba(245, 158, 11, 0.14); border: 1px solid rgba(245, 158, 11, 0.45); "
                               "border-radius: 6px; padding: 6px 10px; font-size: 11px; }"));
        } else {
            m_storageLbl->setStyleSheet(
                QStringLiteral("QLabel { background: rgba(46, 204, 113, 0.12); border: 1px solid rgba(46, 204, 113, 0.35); "
                               "border-radius: 6px; padding: 6px 10px; font-size: 11px; }"));
        }
    }
    root->addWidget(m_storageLbl);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 0);
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(8);
    root->addWidget(m_progress);

    m_statusLbl = new QLabel(QStringLiteral("Preparing secure OAuth 2.0 PKCE sign-in…"), this);
    m_statusLbl->setWordWrap(true);
    root->addWidget(m_statusLbl);

    m_errorLbl = new QLabel(this);
    m_errorLbl->setWordWrap(true);
    m_errorLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_errorLbl->setStyleSheet(
        QStringLiteral("QLabel { background: rgba(231, 76, 60, 0.14); border: 1px solid rgba(231, 76, 60, 0.45); "
                       "border-radius: 6px; padding: 8px 10px; font-size: 11px; }"));
    m_errorLbl->hide();
    root->addWidget(m_errorLbl);

    root->addStretch(1);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(8);
    m_openBrowserBtn = new QPushButton(QStringLiteral("Open Browser Again"), this);
    m_openBrowserBtn->setEnabled(false);
    m_copyLinkBtn = new QPushButton(QStringLiteral("Copy Sign-In Link"), this);
    m_copyLinkBtn->setEnabled(false);
    m_retryBtn = new QPushButton(QStringLiteral("Retry"), this);
    m_retryBtn->setObjectName(QStringLiteral("PrimaryBtn"));
    m_retryBtn->hide();
    m_cancelBtn = new QPushButton(QStringLiteral("Cancel"), this);

    btnRow->addWidget(m_openBrowserBtn);
    btnRow->addWidget(m_copyLinkBtn);
    btnRow->addStretch();
    btnRow->addWidget(m_retryBtn);
    btnRow->addWidget(m_cancelBtn);
    root->addLayout(btnRow);

    connect(m_openBrowserBtn, &QPushButton::clicked, this, [this]() {
        if (m_authorizeUrl.isValid()) {
            DirectoryOpener::openExternalUrl(m_authorizeUrl);
        }
    });
    connect(m_copyLinkBtn, &QPushButton::clicked, this, [this]() {
        if (m_authorizeUrl.isValid() && QApplication::clipboard()) {
            QApplication::clipboard()->setText(m_authorizeUrl.toString(QUrl::FullyEncoded));
            m_statusLbl->setText(QStringLiteral("Sign-in URL copied to clipboard. Paste it into your browser to continue."));
        }
    });
    connect(m_retryBtn, &QPushButton::clicked, this, &MicrosoftAuthDialog::beginSignIn);
    connect(m_cancelBtn, &QPushButton::clicked, this, &MicrosoftAuthDialog::reject);

    if (m_state) {
        auto& auth = m_state->microsoftAuthService();
        connect(&auth, &MicrosoftAuthService::stepChanged, this, &MicrosoftAuthDialog::onStepChanged);
        connect(&auth, &MicrosoftAuthService::browserUrlReady, this, &MicrosoftAuthDialog::onBrowserUrlReady);
        connect(&auth, &MicrosoftAuthService::authenticationFinished, this, &MicrosoftAuthDialog::onAuthenticationFinished);
    }

    QTimer::singleShot(0, this, &MicrosoftAuthDialog::beginSignIn);
}

MicrosoftAuthDialog::~MicrosoftAuthDialog() {
    if (m_state && !m_completed && m_state->microsoftAuthService().isBusy()) {
        m_state->microsoftAuthService().cancelActiveOperation();
    }
}

void MicrosoftAuthDialog::reject() {
    if (m_state && !m_completed && m_state->microsoftAuthService().isBusy()) {
        m_state->microsoftAuthService().cancelActiveOperation();
    }
    QDialog::reject();
}

void MicrosoftAuthDialog::beginSignIn() {
    if (!m_state) return;
    m_completed = false;
    m_errorLbl->hide();
    m_retryBtn->hide();
    m_progress->setRange(0, 0);
    m_progress->show();
    m_openBrowserBtn->setEnabled(false);
    m_copyLinkBtn->setEnabled(false);
    m_cancelBtn->setText(QStringLiteral("Cancel"));

    QString err;
    if (!m_state->microsoftAuthService().startInteractiveLogin(m_reauthAccountId, true, &err)) {
        m_progress->hide();
        m_statusLbl->setText(QStringLiteral("Unable to start Microsoft sign-in."));
        m_errorLbl->setText(err);
        m_errorLbl->show();
        m_retryBtn->show();
        m_cancelBtn->setText(QStringLiteral("Close"));
    }
}

void MicrosoftAuthDialog::onStepChanged(MicrosoftAuthStep, const QString& statusText) {
    m_statusLbl->setText(statusText);
}

void MicrosoftAuthDialog::onBrowserUrlReady(const QUrl& url) {
    m_authorizeUrl = url;
    m_openBrowserBtn->setEnabled(url.isValid());
    m_copyLinkBtn->setEnabled(url.isValid());
}

void MicrosoftAuthDialog::onAuthenticationFinished(const MicrosoftAuthResult& result) {
    m_lastResult = result;
    m_lastResult.wipeSecrets();
    m_progress->hide();
    m_openBrowserBtn->setEnabled(false);
    m_copyLinkBtn->setEnabled(false);

    if (result.ok) {
        m_completed = true;
        m_statusLbl->setText(QStringLiteral("Signed in as %1 (UUID %2).")
                                 .arg(result.username, result.minecraftUuid.left(8)));
        accept();
        return;
    }

    if (result.errorKind == MicrosoftAuthErrorKind::Cancelled) {
        m_statusLbl->setText(QStringLiteral("Sign-in cancelled."));
        m_retryBtn->show();
        m_cancelBtn->setText(QStringLiteral("Close"));
        return;
    }

    m_statusLbl->setText(QStringLiteral("Microsoft authentication did not complete."));
    m_errorLbl->setText(result.errorMessage);
    m_errorLbl->show();
    m_retryBtn->show();
    m_cancelBtn->setText(QStringLiteral("Close"));
}

} // namespace hiko
