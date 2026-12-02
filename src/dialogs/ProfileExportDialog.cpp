#include "ProfileExportDialog.h"

#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QVBoxLayout>

namespace hiko {

ProfileExportDialog::ProfileExportDialog(AppState* state, const QString& profileId, QWidget* parent)
    : QDialog(parent), m_state(state), m_profileId(profileId) {
    const auto* prof = m_state ? m_state->findTarget(profileId) : nullptr;
    const QString profName = prof ? prof->name : QString("Profile");

    setWindowTitle(QString("Export Profile — %1").arg(profName));
    resize(580, 490);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    auto* hdr = new QLabel(
        QString("<b>Export '%1'</b> (%2 · %3)")
            .arg(profName.toHtmlEscaped(),
                 prof ? prof->mcVersion : "?",
                 prof ? loaderName(prof->loader) : "?"),
        this);
    hdr->setStyleSheet("font-size: 14px;");
    root->addWidget(hdr);

    auto* formCard = new QFrame(this);
    formCard->setObjectName("Card");
    auto* fl = new QFormLayout(formCard);
    fl->setContentsMargins(12, 10, 12, 10);
    fl->setSpacing(8);

    m_formatCombo = new QComboBox(formCard);
    m_formatCombo->addItem("hikoLauncher Native Profile (.hikoprofile.zip) — Full Portable Transfer",
                           static_cast<int>(ProfileExportFormat::HikoProfileNative));
    m_formatCombo->addItem("Modrinth Modpack (.mrpack) — Manifest References + Config Overrides",
                           static_cast<int>(ProfileExportFormat::ModrinthMrpack));
    fl->addRow("Export Format:", m_formatCombo);

    m_nameEdit = new QLineEdit(profName, formCard);
    m_versionEdit = new QLineEdit("1.0.0", formCard);
    m_summaryEdit = new QLineEdit(prof ? prof->description : QString(), formCard);
    m_summaryEdit->setPlaceholderText("Optional description...");

    auto* destRow = new QHBoxLayout();
    m_destEdit = new QLineEdit(QDir::homePath() + "/" + profName.simplified().replace(' ', '_') + ".hikoprofile.zip", formCard);
    auto* browseBtn = new QPushButton("Browse...", formCard);
    destRow->addWidget(m_destEdit, 1);
    destRow->addWidget(browseBtn);

    fl->addRow("Name:", m_nameEdit);
    fl->addRow("Version:", m_versionEdit);
    fl->addRow("Summary:", m_summaryEdit);
    fl->addRow("Save To:", destRow);
    root->addWidget(formCard);

    auto* incCard = new QFrame(this);
    incCard->setObjectName("Card");
    auto* il = new QVBoxLayout(incCard);
    il->setContentsMargins(12, 10, 12, 10);
    il->setSpacing(5);
    auto* incTitle = new QLabel("<b>Included Content</b>", incCard);
    il->addWidget(incTitle);

    m_modsChk = new QCheckBox("Mods", incCard); m_modsChk->setChecked(true);
    m_rpChk = new QCheckBox("Resource Packs", incCard); m_rpChk->setChecked(true);
    m_spChk = new QCheckBox("Shader Packs", incCard); m_spChk->setChecked(true);
    m_dpChk = new QCheckBox("Data Packs", incCard); m_dpChk->setChecked(true);
    m_cfgChk = new QCheckBox("Configuration Files (config/, options.txt)", incCard); m_cfgChk->setChecked(true);
    m_mediaChk = new QCheckBox("Profile Icon && Cover Artwork", incCard); m_mediaChk->setChecked(true);
    m_worldsChk = new QCheckBox("Include Worlds (saves/) — Optional & excluded by default", incCard);
    m_worldsChk->setChecked(false);
    m_unattrOverridesChk = new QCheckBox("Include non-Modrinth/local files inside .mrpack overrides/ (confirm redistribution rights)", incCard);
    m_unattrOverridesChk->setChecked(false);
    m_unattrOverridesChk->setVisible(false);

    il->addWidget(m_modsChk);
    il->addWidget(m_rpChk);
    il->addWidget(m_spChk);
    il->addWidget(m_dpChk);
    il->addWidget(m_cfgChk);
    il->addWidget(m_mediaChk);
    il->addWidget(m_worldsChk);
    il->addWidget(m_unattrOverridesChk);
    root->addWidget(incCard);

    m_formatHintLbl = new QLabel(this);
    m_formatHintLbl->setObjectName("MutedText");
    m_formatHintLbl->setWordWrap(true);
    root->addWidget(m_formatHintLbl);

    auto* safetyNote = new QLabel(
        "Safety Guarantee: Credentials, access tokens, CurseForge API keys, account databases, logs, absolute host paths, "
        "and shared Minecraft/Java runtimes are NEVER exported.",
        this);
    safetyNote->setObjectName("MutedText");
    safetyNote->setWordWrap(true);
    root->addWidget(safetyNote);

    auto* btns = new QHBoxLayout();
    btns->addStretch();
    auto* exportBtn = new QPushButton("Export Profile", this);
    exportBtn->setObjectName("PrimaryBtn");
    auto* cancelBtn = new QPushButton("Cancel", this);
    btns->addWidget(exportBtn);
    btns->addWidget(cancelBtn);
    root->addLayout(btns);

    connect(m_formatCombo, &QComboBox::currentIndexChanged, this, &ProfileExportDialog::onFormatChanged);
    connect(browseBtn, &QPushButton::clicked, this, &ProfileExportDialog::onBrowseDestClicked);
    connect(exportBtn, &QPushButton::clicked, this, &ProfileExportDialog::onExportClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    onFormatChanged(0);
}

void ProfileExportDialog::onFormatChanged(int idx) {
    const auto fmt = static_cast<ProfileExportFormat>(m_formatCombo->itemData(idx).toInt());
    const bool isMrpack = (fmt == ProfileExportFormat::ModrinthMrpack);
    m_unattrOverridesChk->setVisible(isMrpack);
    m_worldsChk->setEnabled(!isMrpack);
    if (isMrpack) m_worldsChk->setChecked(false);
    m_mediaChk->setEnabled(!isMrpack);

    QString p = m_destEdit->text().trimmed();
    if (isMrpack && p.endsWith(".hikoprofile.zip", Qt::CaseInsensitive)) {
        p.chop(QStringLiteral(".hikoprofile.zip").size());
        m_destEdit->setText(p + ".mrpack");
    } else if (!isMrpack && p.endsWith(".mrpack", Qt::CaseInsensitive)) {
        p.chop(QStringLiteral(".mrpack").size());
        m_destEdit->setText(p + ".hikoprofile.zip");
    }

    m_formatHintLbl->setText(
        isMrpack
            ? "Modrinth .mrpack references Modrinth-attributed files by official CDN URL + SHA-512/SHA-1. "
              "Non-Modrinth files are skipped and clearly reported unless you opt into overrides/."
            : "hikoLauncher Native Profile packages selected content, configs, and portable profile metadata into a single restorable archive.");
}

void ProfileExportDialog::onBrowseDestClicked() {
    const auto fmt = static_cast<ProfileExportFormat>(m_formatCombo->currentData().toInt());
    const QString filter = (fmt == ProfileExportFormat::ModrinthMrpack)
                               ? "Modrinth Modpacks (*.mrpack)"
                               : "hikoLauncher Profile Archives (*.hikoprofile.zip *.zip)";
    const QString chosen = QFileDialog::getSaveFileName(this, "Export Profile Archive", m_destEdit->text(), filter);
    if (!chosen.isEmpty()) m_destEdit->setText(chosen);
}

void ProfileExportDialog::onExportClicked() {
    if (!m_state) return;
    ProfileExportOptions opts;
    opts.format = static_cast<ProfileExportFormat>(m_formatCombo->currentData().toInt());
    opts.destinationPath = m_destEdit->text().trimmed();
    opts.packName = m_nameEdit->text().trimmed();
    opts.packVersion = m_versionEdit->text().trimmed();
    opts.summary = m_summaryEdit->text().trimmed();
    opts.includeMods = m_modsChk->isChecked();
    opts.includeResourcePacks = m_rpChk->isChecked();
    opts.includeShaderPacks = m_spChk->isChecked();
    opts.includeDataPacks = m_dpChk->isChecked();
    opts.includeConfigs = m_cfgChk->isChecked();
    opts.includeIconAndCover = m_mediaChk->isChecked();
    opts.includeWorlds = m_worldsChk->isChecked();
    opts.includeUnattributedInOverrides = m_unattrOverridesChk->isChecked();

    if (opts.destinationPath.isEmpty()) {
        QMessageBox::warning(this, "Destination Required", "Please choose an output file path.");
        return;
    }

    const auto res = m_state->modpackService().exportProfile(m_profileId, opts);
    if (!res.ok) {
        QMessageBox::warning(this, "Profile Export Failed", res.errorMessage);
        return;
    }

    m_exportedPath = res.outputPath;
    QStringList summary;
    summary << QString("Exported cleanly to:\n%1").arg(res.outputPath);
    if (res.manifestReferencedCount > 0) summary << QString("• Manifest-referenced files: %1").arg(res.manifestReferencedCount);
    if (res.embeddedFilesCount > 0) summary << QString("• Embedded files / configs: %1").arg(res.embeddedFilesCount);
    if (res.skippedUnexportableCount > 0) {
        summary << QString("\nSkipped %1 file(s) without redistributable Modrinth CDN URLs:\n  - %2")
                       .arg(res.skippedUnexportableCount).arg(res.skippedItems.join("\n  - "));
    }
    if (!res.warnings.isEmpty()) {
        summary << ("\nNotes:\n• " + res.warnings.join("\n• "));
    }
    QMessageBox::information(this, "Profile Export Complete", summary.join("\n"));
    accept();
}

} // namespace hiko
