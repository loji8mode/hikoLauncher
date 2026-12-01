#include "CopyContentDialog.h"
#include "../widgets/IconFactory.h"

#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QVBoxLayout>

namespace hiko {

CopyContentDialog::CopyContentDialog(AppState* state,
                                     const QString& sourceProfileId,
                                     LocalContentType type,
                                     const QStringList& itemRelativePaths,
                                     const QString& sourceWorldFolder,
                                     QWidget* parent)
    : QDialog(parent),
      m_state(state),
      m_sourceProfileId(sourceProfileId),
      m_type(type),
      m_relativePaths(itemRelativePaths),
      m_sourceWorldFolder(sourceWorldFolder) {
    setWindowTitle(QString("Copy %1 to Another %2")
                       .arg(localContentTypeName(type),
                            type == LocalContentType::DataPack ? "World" : "Profile"));
    resize(520, 340);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    auto* intro = new QLabel(
        QString("Copying <b>%1</b> %2 item%3 as independent local copies. Source files will never be modified or linked.")
            .arg(itemRelativePaths.size())
            .arg(localContentTypeName(type))
            .arg(itemRelativePaths.size() == 1 ? "" : "s"),
        this);
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto* card = new QFrame(this);
    card->setObjectName("Card");
    auto* form = new QFormLayout(card);
    form->setSpacing(10);

    m_targetProfileCombo = new QComboBox(card);
    for (const auto& p : m_state->targets()) {
        if (m_type != LocalContentType::DataPack && p.id == m_sourceProfileId) continue;
        m_targetProfileCombo->addItem(
            QIcon(IconFactory::targetIcon(p, 20)),
            QString("%1  (%2 • %3)").arg(p.name, p.mcVersion, loaderName(p.loader)),
            p.id);
    }
    form->addRow("Destination Profile:", m_targetProfileCombo);

    m_targetWorldLbl = new QLabel("Destination World:", card);
    m_targetWorldCombo = new QComboBox(card);
    if (m_type == LocalContentType::DataPack) {
        form->addRow(m_targetWorldLbl, m_targetWorldCombo);
    } else {
        m_targetWorldLbl->hide();
        m_targetWorldCombo->hide();
    }

    root->addWidget(card);

    m_compatSummaryLbl = new QLabel(this);
    m_compatSummaryLbl->setWordWrap(true);
    root->addWidget(m_compatSummaryLbl);

    m_conflictLbl = new QLabel(this);
    m_conflictLbl->setWordWrap(true);
    root->addWidget(m_conflictLbl);

    m_replaceChk = new QCheckBox("Replace existing files with the same name in destination (unchecked = skip conflicts)", this);
    m_replaceChk->setChecked(false);
    root->addWidget(m_replaceChk);

    root->addStretch();

    auto* btns = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    m_copyBtn = new QPushButton("Copy Independently", this);
    m_copyBtn->setObjectName("PrimaryBtn");
    btns->addStretch();
    btns->addWidget(cancelBtn);
    btns->addWidget(m_copyBtn);
    root->addLayout(btns);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_copyBtn, &QPushButton::clicked, this, &CopyContentDialog::executeCopy);
    connect(m_targetProfileCombo, &QComboBox::currentIndexChanged, this, [this]() {
        rebuildTargetWorlds();
        refreshPreview();
    });
    connect(m_targetWorldCombo, &QComboBox::currentIndexChanged, this, &CopyContentDialog::refreshPreview);

    rebuildTargetWorlds();
    refreshPreview();
}

void CopyContentDialog::rebuildTargetWorlds() {
    if (m_type != LocalContentType::DataPack) return;
    m_targetWorldCombo->blockSignals(true);
    m_targetWorldCombo->clear();

    const QString targetPid = m_targetProfileCombo->currentData().toString();
    if (!targetPid.isEmpty()) {
        auto snap = m_state->installedContentService().snapshot(targetPid);
        if (!snap.loaded) {
            snap = m_state->installedContentService().refreshProfileSync(targetPid, false);
        }
        for (const auto& w : snap.worlds) {
            if (targetPid == m_sourceProfileId && w.folderName == m_sourceWorldFolder) continue;
            m_targetWorldCombo->addItem(
                QString("%1  (folder: %2)").arg(w.displayName, w.folderName),
                w.folderName);
        }
    }
    m_targetWorldCombo->blockSignals(false);
}

void CopyContentDialog::refreshPreview() {
    const QString targetPid = m_targetProfileCombo->currentData().toString();
    const QString targetWorld = (m_type == LocalContentType::DataPack)
        ? m_targetWorldCombo->currentData().toString()
        : QString();

    if (targetPid.isEmpty() || (m_type == LocalContentType::DataPack && targetWorld.isEmpty())) {
        m_compatSummaryLbl->setText(m_type == LocalContentType::DataPack
            ? "No other destination world available in the selected profile."
            : "Create another profile first to copy content between profiles.");
        m_conflictLbl->clear();
        m_replaceChk->setVisible(false);
        m_copyBtn->setEnabled(false);
        return;
    }

    const auto prev = m_state->installedContentService().previewCopyToProfile(
        m_sourceProfileId, targetPid, m_type, m_relativePaths, m_sourceWorldFolder, targetWorld);

    if (prev.targetProfileRunning) {
        m_compatSummaryLbl->setText("<b>Blocked:</b> The destination profile is currently running Minecraft. Close it before copying content into it.");
        m_compatSummaryLbl->setStyleSheet("color: #E57373;");
        m_conflictLbl->clear();
        m_replaceChk->setVisible(false);
        m_copyBtn->setEnabled(false);
        return;
    }

    if (!prev.compatibilityWarnings.isEmpty()) {
        m_compatSummaryLbl->setText("<b>Compatibility Notice:</b><br>• " + prev.compatibilityWarnings.join("<br>• "));
        m_compatSummaryLbl->setStyleSheet("color: #E6B86A;");
    } else {
        m_compatSummaryLbl->setText("Destination profile matches source Minecraft version and loader.");
        m_compatSummaryLbl->setStyleSheet("");
    }

    if (!prev.conflictingFileNames.isEmpty()) {
        m_conflictLbl->setText(QString("<b>Filename Conflicts (%1):</b> %2")
                                   .arg(prev.conflictingFileNames.size())
                                   .arg(prev.conflictingFileNames.join(", ")));
        m_conflictLbl->setStyleSheet("color: #E6B86A;");
        m_replaceChk->setVisible(true);
    } else {
        m_conflictLbl->setText("No filename conflicts in destination.");
        m_conflictLbl->setStyleSheet("");
        m_replaceChk->setVisible(false);
    }

    m_copyBtn->setEnabled(true);
}

void CopyContentDialog::executeCopy() {
    const QString targetPid = m_targetProfileCombo->currentData().toString();
    const QString targetWorld = (m_type == LocalContentType::DataPack)
        ? m_targetWorldCombo->currentData().toString()
        : QString();

    if (m_type == LocalContentType::World && m_relativePaths.size() == 1) {
        const QString folder = m_relativePaths.first().section('/', -1);
        QString warn, err;
        const bool ok = m_state->installedContentService().copyWorldToProfile(
            m_sourceProfileId, targetPid, folder, m_replaceChk->isChecked(), &warn, &err);
        m_result.ok = ok;
        m_result.copiedCount = ok ? 1 : 0;
        m_result.errorMessage = err;
        if (!ok) {
            QMessageBox::warning(this, "Copy World Failed", err);
            return;
        }
        if (!warn.isEmpty()) {
            QMessageBox::information(this, "World Copied with Version Notice", warn);
        }
        accept();
        return;
    }

    if (m_type == LocalContentType::DataPack) {
        m_result = m_state->installedContentService().copyDataPacksToWorld(
            m_sourceProfileId, m_sourceWorldFolder, targetPid, targetWorld,
            m_relativePaths, m_replaceChk->isChecked());
    } else {
        m_result = m_state->installedContentService().copyItemsToProfile(
            m_sourceProfileId, targetPid, m_type, m_relativePaths, m_replaceChk->isChecked());
    }

    if (!m_result.ok && m_result.copiedCount == 0) {
        QMessageBox::warning(this, "Copy Failed", m_result.errorMessage.isEmpty() ? "Unable to copy selected items." : m_result.errorMessage);
        return;
    }

    accept();
}

} // namespace hiko
