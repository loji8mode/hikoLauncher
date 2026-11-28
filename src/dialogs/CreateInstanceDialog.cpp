#include "CreateInstanceDialog.h"
#include "../widgets/IconFactory.h"

#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace hiko {

CreateInstanceDialog::CreateInstanceDialog(AppState* state,
                                           const QString& presetTemplateId,
                                           QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Create New Instance — hikoLauncher");
    resize(740, 590);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    // Top Identity Row
    auto* topCard = new QFrame(this);
    topCard->setObjectName("Card");
    auto* topLay = new QHBoxLayout(topCard);
    topLay->setSpacing(12);

    auto* iconPreview = new QLabel(topCard);
    iconPreview->setPixmap(IconFactory::instanceEmblem("sakura", 48));
    topLay->addWidget(iconPreview);

    auto* form = new QFormLayout();
    form->setSpacing(8);
    m_nameEdit = new QLineEdit(this);
    m_nameEdit->setPlaceholderText("e.g., Sakura Modded 1.21.4");

    auto* metaRow = new QHBoxLayout();
    m_iconCombo = new QComboBox(this);
    m_iconCombo->addItems({"sakura", "emerald", "cube", "fabric", "forge", "neoforge", "vanilla"});
    m_groupCombo = new QComboBox(this);
    m_groupCombo->setEditable(true);
    m_groupCombo->addItems({"Survival", "Modpacks", "Testing", "Creative", "General"});
    metaRow->addWidget(new QLabel("Icon:", this));
    metaRow->addWidget(m_iconCombo);
    metaRow->addSpacing(8);
    metaRow->addWidget(new QLabel("Group:", this));
    metaRow->addWidget(m_groupCombo, 1);

    form->addRow("Instance Name:", m_nameEdit);
    form->addRow("Appearance:", metaRow);
    topLay->addLayout(form, 1);
    root->addWidget(topCard);

    connect(m_iconCombo, &QComboBox::currentTextChanged, this, [iconPreview](const QString& key) {
        iconPreview->setPixmap(IconFactory::instanceEmblem(key, 48));
    });

    // Main Tabs
    auto* tabs = new QTabWidget(this);

    // Tab 1: Version & Mod Loader
    auto* verTab = new QWidget(tabs);
    auto* vl = new QVBoxLayout(verTab);
    vl->setSpacing(10);

    auto* filterRow = new QHBoxLayout();
    m_versionSearch = new QLineEdit(verTab);
    m_versionSearch->setPlaceholderText("Search Minecraft version (1.21.4, 1.20.1, 25w10a, b1.7.3)...");
    m_chkRelease = new QCheckBox("Releases", verTab); m_chkRelease->setChecked(true);
    m_chkSnapshot = new QCheckBox("Snapshots", verTab); m_chkSnapshot->setChecked(true);
    m_chkHistorical = new QCheckBox("Historical", verTab);
    filterRow->addWidget(m_versionSearch, 1);
    filterRow->addWidget(m_chkRelease);
    filterRow->addWidget(m_chkSnapshot);
    filterRow->addWidget(m_chkHistorical);
    vl->addLayout(filterRow);

    m_versionList = new QListWidget(verTab);
    vl->addWidget(m_versionList, 1);

    auto* loaderRow = new QHBoxLayout();
    m_loaderCombo = new QComboBox(verTab);
    m_loaderCombo->addItem(IconFactory::loaderIcon(LoaderType::Vanilla, 18), "Vanilla", static_cast<int>(LoaderType::Vanilla));
    m_loaderCombo->addItem(IconFactory::loaderIcon(LoaderType::Fabric, 18), "Fabric", static_cast<int>(LoaderType::Fabric));
    m_loaderCombo->addItem(IconFactory::loaderIcon(LoaderType::Forge, 18), "Forge", static_cast<int>(LoaderType::Forge));
    m_loaderCombo->addItem(IconFactory::loaderIcon(LoaderType::NeoForge, 18), "NeoForge", static_cast<int>(LoaderType::NeoForge));
    m_loaderCombo->setCurrentIndex(1);

    m_loaderVersionCombo = new QComboBox(verTab);
    loaderRow->addWidget(new QLabel("Mod Loader:", verTab));
    loaderRow->addWidget(m_loaderCombo);
    loaderRow->addSpacing(12);
    loaderRow->addWidget(new QLabel("Loader Version:", verTab));
    loaderRow->addWidget(m_loaderVersionCombo, 1);
    vl->addLayout(loaderRow);

    tabs->addTab(verTab, "Version && Loader");

    // Tab 2: Template or Import
    auto* tplTab = new QWidget(tabs);
    auto* tl = new QFormLayout(tplTab);
    tl->setSpacing(12);

    m_templateCombo = new QComboBox(tplTab);
    m_templateCombo->addItem("None (Start Clean)", "");
    for (const auto& t : m_state->templates()) {
        m_templateCombo->addItem(QString("%1 (%2 %3)").arg(t.name, t.targetMcVersion, loaderName(t.loader)), t.id);
    }
    if (!presetTemplateId.isEmpty()) {
        const int idx = m_templateCombo->findData(presetTemplateId);
        if (idx >= 0) m_templateCombo->setCurrentIndex(idx);
    }

    auto* impRow = new QHBoxLayout();
    m_importPathEdit = new QLineEdit(tplTab);
    m_importPathEdit->setPlaceholderText("Optional: .mrpack, .zip, or Prism/MultiMC export archive...");
    auto* browseBtn = new QPushButton("Browse...", tplTab);
    impRow->addWidget(m_importPathEdit, 1);
    impRow->addWidget(browseBtn);
    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, "Import Instance Archive (Mock)", "", "Modpacks & Archives (*.mrpack *.zip)");
        if (!p.isEmpty()) m_importPathEdit->setText(p);
    });

    tl->addRow("Optional Template:", m_templateCombo);
    tl->addRow("Optional Import Source:", impRow);
    auto* note = new QLabel("In this GUI milestone, creating an instance registers a realistic mock instance immediately without downloading Minecraft files.", tplTab);
    note->setObjectName("MutedText");
    note->setWordWrap(true);
    tl->addRow(note);
    tabs->addTab(tplTab, "Template / Import");

    // Tab 3: Java & Memory
    auto* jmTab = new QWidget(tabs);
    auto* jml = new QFormLayout(jmTab);
    jml->setSpacing(10);

    m_globalJavaCheck = new QCheckBox("Use global default Java configuration", jmTab);
    m_globalJavaCheck->setChecked(true);
    m_javaCombo = new QComboBox(jmTab);
    for (const auto& j : m_state->javaRuntimes()) {
        m_javaCombo->addItem(QString("%1 — %2 (%3)").arg(j.version, j.vendor, j.path), j.path);
    }
    m_javaCombo->setEnabled(false);
    connect(m_globalJavaCheck, &QCheckBox::toggled, this, [this](bool on) { m_javaCombo->setEnabled(!on); });

    m_globalMemCheck = new QCheckBox("Use global memory allocation settings", jmTab);
    m_globalMemCheck->setChecked(true);
    m_minRamSpin = new QSpinBox(jmTab); m_minRamSpin->setRange(512, 16384); m_minRamSpin->setSingleStep(512); m_minRamSpin->setValue(1024); m_minRamSpin->setSuffix(" MB"); m_minRamSpin->setEnabled(false);
    m_maxRamSpin = new QSpinBox(jmTab); m_maxRamSpin->setRange(1024, 16384); m_maxRamSpin->setSingleStep(512); m_maxRamSpin->setValue(4096); m_maxRamSpin->setSuffix(" MB"); m_maxRamSpin->setEnabled(false);
    connect(m_globalMemCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_minRamSpin->setEnabled(!on);
        m_maxRamSpin->setEnabled(!on);
    });

    jml->addRow(m_globalJavaCheck);
    jml->addRow("Custom Java Runtime:", m_javaCombo);
    jml->addRow(m_globalMemCheck);
    jml->addRow("Minimum RAM:", m_minRamSpin);
    jml->addRow("Maximum RAM:", m_maxRamSpin);
    tabs->addTab(jmTab, "Java && Memory");

    root->addWidget(tabs, 1);

    // Footer
    auto* footer = new QHBoxLayout();
    auto* mockLbl = new QLabel("Creates an interactive mock instance (no game download in GUI milestone).", this);
    mockLbl->setObjectName("MutedText");
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* createBtn = new QPushButton("Create Instance (Mock)", this);
    createBtn->setObjectName("PrimaryBtn");
    footer->addWidget(mockLbl);
    footer->addStretch();
    footer->addWidget(cancelBtn);
    footer->addWidget(createBtn);
    root->addLayout(footer);

    connect(m_versionSearch, &QLineEdit::textChanged, this, &CreateInstanceDialog::rebuildVersions);
    connect(m_chkRelease, &QCheckBox::toggled, this, &CreateInstanceDialog::rebuildVersions);
    connect(m_chkSnapshot, &QCheckBox::toggled, this, &CreateInstanceDialog::rebuildVersions);
    connect(m_chkHistorical, &QCheckBox::toggled, this, &CreateInstanceDialog::rebuildVersions);
    connect(m_loaderCombo, &QComboBox::currentIndexChanged, this, &CreateInstanceDialog::updateLoaderVersions);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    connect(createBtn, &QPushButton::clicked, this, [this]() {
        LaunchTarget inst;
        const QString selVer = m_versionList->currentItem() ? m_versionList->currentItem()->data(Qt::UserRole).toString() : "1.21.4";
        const auto loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
        inst.isInstance = true;
        inst.mcVersion = selVer;
        inst.loader = loader;
        inst.loaderVersion = (loader == LoaderType::Vanilla) ? "" : m_loaderVersionCombo->currentText();
        inst.name = m_nameEdit->text().trimmed().isEmpty()
                        ? QString("%1 %2").arg(loaderName(loader), selVer)
                        : m_nameEdit->text().trimmed();
        inst.iconKey = m_iconCombo->currentText();
        inst.groupName = m_groupCombo->currentText();
        inst.category = (loader == LoaderType::Vanilla) ? VersionCategory::Release : VersionCategory::Modded;
        inst.installed = true;
        inst.sizeText = "340 MB (Mock)";
        inst.lastPlayed = "Never";
        inst.installPath = "~/.local/share/hikoLauncher-dev/instances/" + inst.name.toLower().replace(' ', '-');
        inst.useGlobalJava = m_globalJavaCheck->isChecked();
        inst.javaPath = m_javaCombo->currentData().toString();
        inst.useGlobalMemory = m_globalMemCheck->isChecked();
        inst.minRamMb = m_minRamSpin->value();
        inst.maxRamMb = m_maxRamSpin->value();

        const QString tplId = m_templateCombo->currentData().toString();
        if (!tplId.isEmpty()) {
            for (const auto& t : m_state->templates()) {
                if (t.id == tplId) {
                    for (const auto& m : t.includedMods) {
                        inst.mods.push_back({"tpl-m-" + m, m, m + ".jar", "Template", "Template", "Template",
                                             "Added from template " + t.name, "Template", true, ModSide::Both,
                                             CompatState::Compatible, {}, "", "1.1 MB", "#72D6A0"});
                    }
                    break;
                }
            }
        }

        m_createdId = m_state->addInstance(inst);
        accept();
    });

    rebuildVersions();
    updateLoaderVersions();
}

void CreateInstanceDialog::rebuildVersions() {
    m_versionList->clear();
    struct V { QString ver; VersionCategory cat; QString date; };
    const QVector<V> catalog = {
        {"1.21.4", VersionCategory::Release, "2024-12-03"},
        {"1.21.3", VersionCategory::Release, "2024-10-23"},
        {"1.21.1", VersionCategory::Release, "2024-08-08"},
        {"1.20.6", VersionCategory::Release, "2024-04-29"},
        {"1.20.4", VersionCategory::Release, "2023-12-07"},
        {"1.20.1", VersionCategory::Release, "2023-06-12"},
        {"1.19.4", VersionCategory::Release, "2023-03-14"},
        {"1.18.2", VersionCategory::Release, "2022-02-28"},
        {"1.16.5", VersionCategory::Release, "2021-01-15"},
        {"1.12.2", VersionCategory::Release, "2017-09-18"},
        {"1.8.9",  VersionCategory::Release, "2015-12-09"},
        {"25w10a", VersionCategory::Snapshot, "2025-03-05"},
        {"25w08a", VersionCategory::Snapshot, "2025-02-19"},
        {"b1.7.3", VersionCategory::Historical, "2011-07-08"},
        {"rd-132211", VersionCategory::Historical, "2009-05-13"}
    };

    const QString q = m_versionSearch->text().trimmed();
    for (const auto& v : catalog) {
        if (v.cat == VersionCategory::Release && !m_chkRelease->isChecked()) continue;
        if (v.cat == VersionCategory::Snapshot && !m_chkSnapshot->isChecked()) continue;
        if (v.cat == VersionCategory::Historical && !m_chkHistorical->isChecked()) continue;
        if (!q.isEmpty() && !v.ver.contains(q, Qt::CaseInsensitive)) continue;

        auto* item = new QListWidgetItem(
            QString("Minecraft %1   •   %2   •   Released %3").arg(v.ver, versionCategoryName(v.cat), v.date),
            m_versionList);
        item->setData(Qt::UserRole, v.ver);
    }
    if (m_versionList->count() > 0) m_versionList->setCurrentRow(0);
}

void CreateInstanceDialog::updateLoaderVersions() {
    m_loaderVersionCombo->clear();
    const auto loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
    if (loader == LoaderType::Vanilla) {
        m_loaderVersionCombo->addItem("None (Pure Vanilla)");
        m_loaderVersionCombo->setEnabled(false);
    } else if (loader == LoaderType::Fabric) {
        m_loaderVersionCombo->setEnabled(true);
        m_loaderVersionCombo->addItems({"0.16.10 (Recommended)", "0.16.9", "0.16.7"});
    } else if (loader == LoaderType::Forge) {
        m_loaderVersionCombo->setEnabled(true);
        m_loaderVersionCombo->addItems({"54.1.0 (Latest)", "47.3.12 (1.20.1)", "14.23.5.2860 (1.12.2)"});
    } else {
        m_loaderVersionCombo->setEnabled(true);
        m_loaderVersionCombo->addItems({"21.4.84-beta", "21.1.124 (Recommended)", "21.1.92"});
    }
}

} // namespace hiko
