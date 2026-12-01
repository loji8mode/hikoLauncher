#include "CreateInstanceDialog.h"
#include "../widgets/IconFactory.h"

#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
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
    setWindowTitle("Create Minecraft Profile — hikoLauncher");
    resize(780, 620);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    // Top Identity + Cover Preview Card
    auto* topCard = new QFrame(this);
    topCard->setObjectName("Card");
    auto* topLay = new QHBoxLayout(topCard);
    topLay->setContentsMargins(12, 10, 12, 10);
    topLay->setSpacing(12);

    auto* iconPreview = new QLabel(topCard);
    iconPreview->setPixmap(IconFactory::instanceEmblem("sakura", 48));
    topLay->addWidget(iconPreview, 0, Qt::AlignTop);

    auto* form = new QFormLayout();
    form->setSpacing(7);

    m_modeCombo = new QComboBox(topCard);
    m_modeCombo->addItems({
        "Custom Profile",
        "Install Standard Minecraft Version",
        "Duplicate Existing Profile",
        "Import Profile / Modpack (.mrpack / .zip)",
        "Create from Saved Preset"
    });
    if (!presetTemplateId.isEmpty()) m_modeCombo->setCurrentIndex(4);

    m_nameEdit = new QLineEdit(topCard);
    m_nameEdit->setPlaceholderText("e.g., Cozy Fabric 1.21.4 (leave blank to auto-name)");

    auto* appearRow = new QHBoxLayout();
    m_iconCombo = new QComboBox(topCard);
    m_iconCombo->addItems({"sakura", "emerald", "cube", "fabric", "forge", "neoforge", "vanilla"});

    m_coverCombo = new QComboBox(topCard);
    for (const QString& k : IconFactory::availableCoverKeys()) {
        m_coverCombo->addItem(IconFactory::coverDisplayName(k), k);
    }
    auto* browseCoverBtn = new QPushButton("Image...", topCard);
    m_customCoverEdit = new QLineEdit(topCard);
    m_customCoverEdit->setPlaceholderText("Optional custom cover image");
    m_customCoverEdit->setVisible(false);

    appearRow->addWidget(new QLabel("Icon:", topCard));
    appearRow->addWidget(m_iconCombo);
    appearRow->addSpacing(6);
    appearRow->addWidget(new QLabel("Cover:", topCard));
    appearRow->addWidget(m_coverCombo, 1);
    appearRow->addWidget(browseCoverBtn);

    form->addRow("Creation Mode:", m_modeCombo);
    form->addRow("Profile Name:", m_nameEdit);
    form->addRow("Visuals:", appearRow);
    topLay->addLayout(form, 1);

    m_coverPreview = new QLabel(topCard);
    m_coverPreview->setFixedSize(168, 96);
    topLay->addWidget(m_coverPreview, 0, Qt::AlignVCenter);
    root->addWidget(topCard);

    connect(m_iconCombo, &QComboBox::currentTextChanged, this, [iconPreview](const QString& key) {
        iconPreview->setPixmap(IconFactory::instanceEmblem(key, 48));
    });
    connect(m_coverCombo, &QComboBox::currentIndexChanged, this, [this]() {
        m_customCoverEdit->clear();
        refreshCoverPreview();
    });
    connect(browseCoverBtn, &QPushButton::clicked, this, [this]() {
        const QString img = QFileDialog::getOpenFileName(this, "Choose Profile Cover Image", "", "Images (*.png *.jpg *.jpeg *.webp)");
        if (!img.isEmpty()) {
            m_customCoverEdit->setText(img);
            refreshCoverPreview();
        }
    });

    // Main Tabs
    auto* tabs = new QTabWidget(this);

    // Tab 1: Version & Mod Loader
    auto* verTab = new QWidget(tabs);
    auto* vl = new QVBoxLayout(verTab);
    vl->setSpacing(9);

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
    loaderRow->addWidget(new QLabel("Loader:", verTab));
    loaderRow->addWidget(m_loaderCombo);
    loaderRow->addSpacing(12);
    loaderRow->addWidget(new QLabel("Loader Version:", verTab));
    loaderRow->addWidget(m_loaderVersionCombo, 1);
    vl->addLayout(loaderRow);

    tabs->addTab(verTab, "Version && Loader");

    // Tab 2: Preset, Duplicate, or Import
    auto* srcTab = new QWidget(tabs);
    auto* sl = new QFormLayout(srcTab);
    sl->setSpacing(11);

    m_templateCombo = new QComboBox(srcTab);
    m_templateCombo->addItem("None (Start Clean)", "");
    for (const auto& t : m_state->templates()) {
        m_templateCombo->addItem(QString("%1 (%2 %3 • %4 mods)")
                                     .arg(t.name, t.targetMcVersion, loaderName(t.loader))
                                     .arg(t.includedMods.size()),
                                 t.id);
    }
    if (!presetTemplateId.isEmpty()) {
        const int idx = m_templateCombo->findData(presetTemplateId);
        if (idx >= 0) m_templateCombo->setCurrentIndex(idx);
    }

    m_duplicateCombo = new QComboBox(srcTab);
    for (const auto& t : m_state->targets()) {
        m_duplicateCombo->addItem(QIcon(IconFactory::targetIcon(t, 18)),
                                  QString("%1  [%2 • %3]").arg(t.name, t.mcVersion, loaderName(t.loader)),
                                  t.id);
    }

    auto* impRow = new QHBoxLayout();
    m_importPathEdit = new QLineEdit(srcTab);
    m_importPathEdit->setPlaceholderText("Select .mrpack, CurseForge .zip, or Prism/MultiMC export archive...");
    auto* browseBtn = new QPushButton("Browse...", srcTab);
    impRow->addWidget(m_importPathEdit, 1);
    impRow->addWidget(browseBtn);
    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, "Import Profile / Modpack Archive (Mock)", "", "Modpacks & Archives (*.mrpack *.zip)");
        if (!p.isEmpty()) m_importPathEdit->setText(p);
    });

    sl->addRow("Apply Saved Preset:", m_templateCombo);
    sl->addRow("Duplicate Profile:", m_duplicateCombo);
    sl->addRow("Import Archive:", impRow);

    auto* note = new QLabel(
        "Standard versions, custom profiles, and imported modpacks share the same unified profile system. "
        "Immutable version/asset files are shared safely while mods, saves, shaders, and configs stay isolated per profile.",
        srcTab);
    note->setObjectName("MutedText");
    note->setWordWrap(true);
    sl->addRow(note);
    tabs->addTab(srcTab, "Preset / Duplicate / Import");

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

    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, [tabs](int mode) {
        if (mode >= 2) tabs->setCurrentIndex(1);
        else tabs->setCurrentIndex(0);
    });

    // Footer
    auto* footer = new QHBoxLayout();
    auto* mockLbl = new QLabel("Creates an interactive mock profile (no real game files downloaded yet).", this);
    mockLbl->setObjectName("MutedText");
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* createBtn = new QPushButton("Create Profile", this);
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
        const int mode = m_modeCombo->currentIndex();

        // Duplicate existing profile mode
        if (mode == 2) {
            const QString srcId = m_duplicateCombo->currentData().toString();
            if (const auto* orig = m_state->findTarget(srcId)) {
                LaunchTarget copy = *orig;
                copy.id.clear();
                copy.isInstance = true;
                copy.origin = (orig->origin == ProfileOrigin::Modpack) ? ProfileOrigin::Modpack : ProfileOrigin::CustomProfile;
                copy.name = m_nameEdit->text().trimmed().isEmpty() ? (orig->name + " (Copy)") : m_nameEdit->text().trimmed();
                copy.iconKey = m_iconCombo->currentText();
                copy.coverKey = m_coverCombo->currentData().toString();
                copy.coverImagePath = m_customCoverEdit->text().trimmed();
                copy.running = false;
                copy.lastPlayed = "Never";
                copy.sourceMetadata = "Duplicated from " + orig->name;
                m_createdId = m_state->addProfile(copy);
                accept();
                return;
            }
        }

        LaunchTarget prof;
        const QString selVer = m_versionList->currentItem() ? m_versionList->currentItem()->data(Qt::UserRole).toString() : "1.21.4";
        const auto loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());

        prof.mcVersion = selVer;
        prof.loader = loader;
        prof.loaderVersion = (loader == LoaderType::Vanilla) ? "" : m_loaderVersionCombo->currentText().section(' ', 0, 0);
        prof.iconKey = m_iconCombo->currentText();
        prof.coverKey = m_coverCombo->currentData().toString();
        prof.coverImagePath = m_customCoverEdit->text().trimmed();
        prof.category = (loader == LoaderType::Vanilla) ? VersionCategory::Release : VersionCategory::Modded;
        prof.installed = true;
        prof.sizeText = "340 MB (Mock)";
        prof.lastPlayed = "Never";
        prof.useGlobalJava = m_globalJavaCheck->isChecked();
        prof.javaPath = m_javaCombo->currentData().toString();
        prof.useGlobalMemory = m_globalMemCheck->isChecked();
        prof.minRamMb = m_minRamSpin->value();
        prof.maxRamMb = m_maxRamSpin->value();

        if (mode == 1) {
            prof.isInstance = false;
            prof.origin = ProfileOrigin::StandardVersion;
            prof.sourceMetadata = "Standard Minecraft Installation";
            prof.name = m_nameEdit->text().trimmed().isEmpty()
                            ? (loader == LoaderType::Vanilla ? ("Minecraft " + selVer) : (loaderName(loader) + " " + selVer))
                            : m_nameEdit->text().trimmed();
        } else if (mode == 3) {
            prof.isInstance = true;
            prof.origin = ProfileOrigin::Modpack;
            const QString fname = m_importPathEdit->text().section('/', -1);
            prof.sourceMetadata = fname.isEmpty() ? "Imported Modpack" : ("Imported: " + fname);
            prof.name = m_nameEdit->text().trimmed().isEmpty()
                            ? (fname.isEmpty() ? QString("Imported Pack %1").arg(selVer) : fname.section('.', 0, 0))
                            : m_nameEdit->text().trimmed();
        } else {
            prof.isInstance = true;
            prof.origin = ProfileOrigin::CustomProfile;
            prof.sourceMetadata = (mode == 4) ? "Created from Preset" : "Custom Profile";
            prof.name = m_nameEdit->text().trimmed().isEmpty()
                            ? QString("%1 %2").arg(loaderName(loader), selVer)
                            : m_nameEdit->text().trimmed();
        }
        prof.installPath = "~/.local/share/hikoLauncher-dev/instances/" + prof.name.toLower().replace(' ', '-');

        const QString tplId = m_templateCombo->currentData().toString();
        if (!tplId.isEmpty()) {
            for (const auto& t : m_state->templates()) {
                if (t.id == tplId) {
                    if (mode == 4) {
                        prof.mcVersion = t.targetMcVersion;
                        prof.loader = t.loader;
                    }
                    for (const auto& m : t.includedMods) {
                        prof.mods.push_back({"pre-m-" + m, m, m.toLower().replace(' ', '-') + ".jar",
                                             "Preset", "Preset", "Preset", "Added from preset " + t.name,
                                             "Preset", true, ModSide::Both, CompatState::Compatible, {}, "", "1.1 MB", "#72D6A0"});
                    }
                    for (const auto& rp : t.resourcePacks) {
                        prof.resourcePacks.push_back({"pre-rp-" + rp, rp, "Preset", "Preset", "Preset",
                                                      "ResourcePack", "Preset", true, CompatState::Compatible, "1.5 MB", prof.mcVersion});
                    }
                    for (const auto& sp : t.shaderPacks) {
                        prof.shaderPacks.push_back({"pre-sp-" + sp, sp, "Preset", "Preset", "Preset",
                                                    "ShaderPack", "Preset", true, CompatState::Compatible, "600 KB", "Iris"});
                    }
                    break;
                }
            }
        }

        m_createdId = m_state->addProfile(prof);
        accept();
    });

    rebuildVersions();
    updateLoaderVersions();
    refreshCoverPreview();
}

void CreateInstanceDialog::refreshCoverPreview() {
    LaunchTarget tmp;
    tmp.coverKey = m_coverCombo->currentData().toString();
    tmp.coverImagePath = m_customCoverEdit->text().trimmed();
    m_coverPreview->setPixmap(IconFactory::profileCoverPixmap(tmp, m_coverPreview->size()));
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
