#include "TemplateEditorDialog.h"
#include "../widgets/Badge.h"

#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace hiko {

static QStringList splitLines(const QString& text) {
    QStringList out;
    for (const auto& l : text.split('\n')) {
        if (!l.trimmed().isEmpty()) out << l.trimmed();
    }
    return out;
}

TemplateEditorDialog::TemplateEditorDialog(const TemplateItem* existing, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(existing ? "Edit Template — " + existing->name : "Create New Template");
    resize(620, 540);
    if (existing) m_result = *existing;

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    auto* form = new QFormLayout();
    m_nameEdit = new QLineEdit(existing ? existing->name : "", this);
    m_nameEdit->setPlaceholderText("e.g., Fabric Optimization & Shaders Core");
    m_iconCombo = new QComboBox(this);
    m_iconCombo->addItems({"sakura", "emerald", "cube", "fabric", "forge", "neoforge"});
    if (existing) m_iconCombo->setCurrentText(existing->iconKey);
    m_descEdit = new QLineEdit(existing ? existing->description : "", this);
    m_mcVerEdit = new QLineEdit(existing ? existing->targetMcVersion : "1.21.4", this);
    m_loaderCombo = new QComboBox(this);
    m_loaderCombo->addItems({"Vanilla", "Fabric", "Forge", "NeoForge"});
    if (existing) m_loaderCombo->setCurrentIndex(static_cast<int>(existing->loader));

    form->addRow("Template Name:", m_nameEdit);
    form->addRow("Icon:", m_iconCombo);
    form->addRow("Description:", m_descEdit);
    form->addRow("Target MC Version:", m_mcVerEdit);
    form->addRow("Target Loader:", m_loaderCombo);
    root->addLayout(form);

    auto* tabs = new QTabWidget(this);
    m_modsEdit = new QPlainTextEdit(existing ? existing->includedMods.join("\n") : "", tabs);
    m_modsEdit->setPlaceholderText("One mod per line (e.g., Sodium 0.6.9)...");
    m_rpEdit = new QPlainTextEdit(existing ? existing->resourcePacks.join("\n") : "", tabs);
    m_spEdit = new QPlainTextEdit(existing ? existing->shaderPacks.join("\n") : "", tabs);
    m_dpEdit = new QPlainTextEdit(existing ? existing->dataPacks.join("\n") : "", tabs);
    m_cfgEdit = new QPlainTextEdit(existing ? existing->configFiles.join("\n") : "", tabs);

    tabs->addTab(m_modsEdit, "Included Mods");
    tabs->addTab(m_rpEdit, "Resource Packs");
    tabs->addTab(m_spEdit, "Shader Packs");
    tabs->addTab(m_dpEdit, "Data Packs");
    tabs->addTab(m_cfgEdit, "Optional Config Files");
    root->addWidget(tabs, 1);

    auto* btns = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* saveBtn = new QPushButton("Save Template (Mock)", this);
    saveBtn->setObjectName("PrimaryBtn");
    btns->addStretch();
    btns->addWidget(cancelBtn);
    btns->addWidget(saveBtn);
    root->addLayout(btns);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(saveBtn, &QPushButton::clicked, this, [this]() {
        m_result.name = m_nameEdit->text().trimmed().isEmpty() ? "Untitled Template" : m_nameEdit->text().trimmed();
        m_result.iconKey = m_iconCombo->currentText();
        m_result.description = m_descEdit->text().trimmed();
        m_result.targetMcVersion = m_mcVerEdit->text().trimmed();
        m_result.loader = static_cast<LoaderType>(m_loaderCombo->currentIndex());
        m_result.includedMods = splitLines(m_modsEdit->toPlainText());
        m_result.resourcePacks = splitLines(m_rpEdit->toPlainText());
        m_result.shaderPacks = splitLines(m_spEdit->toPlainText());
        m_result.dataPacks = splitLines(m_dpEdit->toPlainText());
        m_result.configFiles = splitLines(m_cfgEdit->toPlainText());
        m_result.compatibilitySummary = QString("Targets %1 %2").arg(loaderName(m_result.loader), m_result.targetMcVersion);
        accept();
    });
}

ApplyTemplatePreviewDialog::ApplyTemplatePreviewDialog(const TemplateItem& tpl, AppState* state, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("Apply Template — Preview of Changes");
    resize(560, 440);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto* hdr = new QHBoxLayout();
    auto* t = new QLabel("Apply Template: " + tpl.name, this);
    t->setObjectName("SectionTitle");
    hdr->addWidget(t);
    hdr->addStretch();
    hdr->addWidget(new Badge(tpl.compatibilitySummary, BadgeTone::Green, this));
    root->addLayout(hdr);

    auto* targetRow = new QHBoxLayout();
    targetRow->addWidget(new QLabel("Target Instance:", this));
    m_targetCombo = new QComboBox(this);
    for (const auto& inst : state->targets()) {
        if (inst.isInstance) {
            m_targetCombo->addItem(QString("%1 (%2 %3)").arg(inst.name, inst.mcVersion, loaderName(inst.loader)), inst.id);
        }
    }
    targetRow->addWidget(m_targetCombo, 1);
    root->addLayout(targetRow);

    auto* preview = new QFrame(this);
    preview->setObjectName("Card");
    auto* pl = new QVBoxLayout(preview);
    pl->addWidget(new QLabel("<b>Proposed Changes Preview (Mock):</b>", preview));
    pl->addWidget(new QLabel(QString("• Mods to add/ensure (%1): %2").arg(tpl.includedMods.size()).arg(tpl.includedMods.isEmpty() ? "None" : tpl.includedMods.join(", ")), preview));
    pl->addWidget(new QLabel(QString("• Resource Packs (%1): %2").arg(tpl.resourcePacks.size()).arg(tpl.resourcePacks.isEmpty() ? "None" : tpl.resourcePacks.join(", ")), preview));
    pl->addWidget(new QLabel(QString("• Shader Packs (%1): %2").arg(tpl.shaderPacks.size()).arg(tpl.shaderPacks.isEmpty() ? "None" : tpl.shaderPacks.join(", ")), preview));
    pl->addWidget(new QLabel(QString("• Data Packs (%1): %2").arg(tpl.dataPacks.size()).arg(tpl.dataPacks.isEmpty() ? "None" : tpl.dataPacks.join(", ")), preview));
    pl->addWidget(new QLabel(QString("• Optional Configs (%1): %2").arg(tpl.configFiles.size()).arg(tpl.configFiles.isEmpty() ? "None" : tpl.configFiles.join(", ")), preview));
    for (auto* lbl : preview->findChildren<QLabel*>()) lbl->setWordWrap(true);
    root->addWidget(preview, 1);

    auto* btns = new QHBoxLayout();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* applyBtn = new QPushButton("Confirm && Apply Template (Mock)", this);
    applyBtn->setObjectName("PrimaryBtn");
    btns->addStretch();
    btns->addWidget(cancelBtn);
    btns->addWidget(applyBtn);
    root->addLayout(btns);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(applyBtn, &QPushButton::clicked, this, &QDialog::accept);
}

QString ApplyTemplatePreviewDialog::selectedTargetName() const {
    return m_targetCombo ? m_targetCombo->currentText() : QString();
}

} // namespace hiko
