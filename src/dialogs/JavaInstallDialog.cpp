#include "JavaInstallDialog.h"

#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QVBoxLayout>

namespace hiko {

JavaInstallDialog::JavaInstallDialog(AppState* state, int suggestedMajor, QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Install Compatible Java Runtime (Eclipse Adoptium Temurin)");
    setMinimumSize(580, 325);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto* intro = new QLabel(
        QString("Downloads a verified Eclipse Adoptium Temurin JRE archive directly into hikoLauncher's isolated directory:\n%1\n"
                "System Java installations are never modified and sudo is not required.")
            .arg(m_state->dataPaths().sharedJavaDir()),
        this);
    intro->setObjectName("SecondaryText");
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(8);
    topRow->addWidget(new QLabel("Java Version:", this));

    m_majorCombo = new QComboBox(this);
    m_majorCombo->addItem("Java 25 LTS (Minecraft 26.x+)", 25);
    m_majorCombo->addItem("Java 21 LTS (Minecraft 1.20.5 – 1.21.x)", 21);
    m_majorCombo->addItem("Java 17 LTS (Minecraft 1.18 – 1.20.4)", 17);
    m_majorCombo->addItem("Java 8 LTS (Minecraft 1.16.5 & older)", 8);

    const int sugIdx = m_majorCombo->findData(suggestedMajor);
    if (sugIdx >= 0) m_majorCombo->setCurrentIndex(sugIdx);

    m_checkBtn = new QPushButton("Check Official Release", this);
    topRow->addWidget(m_majorCombo, 1);
    topRow->addWidget(m_checkBtn);
    root->addLayout(topRow);

    auto* card = new QFrame(this);
    card->setObjectName("SubPanel");
    auto* cl = new QVBoxLayout(card);
    cl->setContentsMargins(12, 10, 12, 10);
    cl->setSpacing(6);

    m_detailsLbl = new QLabel("Select a Java version and click 'Check Official Release' to inspect download size and SHA-256 checksum.", card);
    m_detailsLbl->setTextFormat(Qt::RichText);
    m_detailsLbl->setWordWrap(true);
    m_detailsLbl->setMinimumHeight(112);
    cl->addWidget(m_detailsLbl);

    m_stageLbl = new QLabel("", card);
    m_stageLbl->setObjectName("MutedText");
    m_stageLbl->setWordWrap(true);
    cl->addWidget(m_stageLbl);

    m_progress = new QProgressBar(card);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_progress->hide();
    cl->addWidget(m_progress);

    root->addWidget(card);

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    m_cancelBtn = new QPushButton("Close", this);
    m_installBtn = new QPushButton("Confirm && Download", this);
    m_installBtn->setObjectName("PrimaryBtn");
    m_installBtn->setEnabled(false);
    btnRow->addWidget(m_cancelBtn);
    btnRow->addWidget(m_installBtn);
    root->addLayout(btnRow);

    auto& inst = m_state->javaInstaller();

    connect(m_checkBtn, &QPushButton::clicked, this, &JavaInstallDialog::querySelectedMajor);
    connect(m_majorCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        m_currentOffer = {};
        m_installBtn->setEnabled(false);
        querySelectedMajor();
    });

    connect(m_installBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentOffer.valid) return;
        setBusyUi(true);
        m_progress->show();
        m_progress->setRange(0, 100);
        m_progress->setValue(0);
        m_state->javaInstaller().startInstall(m_currentOffer);
    });

    connect(m_cancelBtn, &QPushButton::clicked, this, [this]() {
        if (m_state->javaInstaller().isBusy()) {
            m_state->javaInstaller().cancel();
        } else {
            reject();
        }
    });

    connect(&inst, &JavaInstallerService::offerReady, this, [this](const JavaInstallOffer& offer) {
        setBusyUi(false);
        updateOfferUi(offer);
    });
    connect(&inst, &JavaInstallerService::offerFailed, this, [this](const QString& err) {
        setBusyUi(false);
        m_currentOffer = {};
        m_installBtn->setEnabled(false);
        m_detailsLbl->setText("Unable to query official release metadata.");
        m_stageLbl->setText(err);
    });
    connect(&inst, &JavaInstallerService::stageChanged, this, [this](const QString& text) {
        m_stageLbl->setText(text);
    });
    connect(&inst, &JavaInstallerService::downloadProgress, this, [this](qint64 rec, qint64 tot) {
        m_progress->show();
        if (tot > 0) {
            m_progress->setRange(0, 100);
            m_progress->setValue(static_cast<int>((rec * 100) / tot));
            m_stageLbl->setText(QString("Downloading... %1 / %2 MB")
                                    .arg(rec / (1024.0 * 1024.0), 0, 'f', 1)
                                    .arg(tot / (1024.0 * 1024.0), 0, 'f', 1));
        } else {
            m_progress->setRange(0, 0);
        }
    });
    connect(&inst, &JavaInstallerService::installSucceeded, this, [this](const QString& path, const QString& ver) {
        setBusyUi(false);
        m_progress->setValue(100);
        QMessageBox::information(this, "Java Installed",
                                 QString("Successfully installed and verified Eclipse Temurin Java %1.\n\nExecutable:\n%2")
                                     .arg(ver, path));
        accept();
    });
    connect(&inst, &JavaInstallerService::installFailed, this, [this](const QString& err) {
        setBusyUi(false);
        m_progress->hide();
        m_stageLbl->setText("Error: " + err);
        QMessageBox::warning(this, "Java Installation Failed", err);
    });
    connect(&inst, &JavaInstallerService::installCancelled, this, [this]() {
        setBusyUi(false);
        m_progress->hide();
        m_stageLbl->setText("Installation cancelled. Temporary files were cleaned up.");
    });

    querySelectedMajor();
}

void JavaInstallDialog::querySelectedMajor() {
    const int major = m_majorCombo->currentData().toInt();
    m_currentOffer = {};
    m_installBtn->setEnabled(false);
    m_progress->hide();
    setBusyUi(true);
    m_state->javaInstaller().queryAvailableRuntime(major, m_state->isOfflineMode());
}

void JavaInstallDialog::updateOfferUi(const JavaInstallOffer& offer) {
    m_currentOffer = offer;
    const double mb = offer.sizeBytes / (1024.0 * 1024.0);
    m_detailsLbl->setText(
        QString("<b>Vendor:</b> %1<br>"
                "<b>Version:</b> %2 (%3)<br>"
                "<b>Architecture:</b> Linux %4<br>"
                "<b>Archive:</b> %5 (<b>%6 MB</b>)<br>"
                "<b>SHA-256:</b> <code>%7...</code>")
            .arg(offer.vendor, offer.semver, offer.releaseName, offer.architecture,
                 offer.archiveName)
            .arg(mb, 0, 'f', 1)
            .arg(offer.sha256.left(24)));
    m_stageLbl->setText("Ready — click 'Confirm & Download' to install and verify this runtime.");
    m_installBtn->setEnabled(true);
    adjustSize();
}

void JavaInstallDialog::setBusyUi(bool busy) {
    m_majorCombo->setEnabled(!busy);
    m_checkBtn->setEnabled(!busy);
    m_installBtn->setEnabled(!busy && m_currentOffer.valid);
    m_cancelBtn->setText(busy ? "Cancel" : "Close");
}

} // namespace hiko
