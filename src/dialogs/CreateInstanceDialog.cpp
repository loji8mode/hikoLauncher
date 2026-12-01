#include "CreateInstanceDialog.h"
#include "../widgets/IconFactory.h"
#include "../widgets/ProfileMediaManager.h"

#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

namespace hiko {

CreateInstanceDialog::CreateInstanceDialog(AppState* state,
                                           const QString& /*presetTemplateId*/,
                                           bool selectAsLaunchTarget,
                                           QWidget* parent)
    : QDialog(parent), m_state(state), m_selectAsLaunchTarget(selectAsLaunchTarget) {
    setWindowTitle("Create Minecraft Profile — hikoLauncher");
    resize(800, 640);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    // ================= Top Identity + Visuals Card =================
    auto* topCard = new QFrame(this);
    topCard->setObjectName("Card");
    auto* topLay = new QHBoxLayout(topCard);
    topLay->setContentsMargins(12, 10, 12, 10);
    topLay->setSpacing(12);

    m_iconPreview = new QLabel(topCard);
    m_iconPreview->setFixedSize(52, 52);
    topLay->addWidget(m_iconPreview, 0, Qt::AlignTop);

    auto* form = new QFormLayout();
    form->setSpacing(7);

    m_modeCombo = new QComboBox(topCard);
    m_modeCombo->addItems({
        "Standard Minecraft Version",
        "Custom Profile",
        "Modpack Profile",
        "Duplicate Existing Profile"
    });
    m_modeCombo->setCurrentIndex(0);

    m_nameEdit = new QLineEdit(topCard);
    m_nameEdit->setPlaceholderText("Enter profile name (or leave blank to name after Minecraft version)");

    auto* iconRow = new QHBoxLayout();
    m_iconCombo = new QComboBox(topCard);
    m_iconCombo->addItems({"vanilla", "sakura", "emerald", "cube", "fabric", "forge", "neoforge"});
    auto* pickIconBtn = new QPushButton("Custom Icon...", topCard);
    auto* resetIconBtn = new QPushButton("Reset", topCard);
    iconRow->addWidget(m_iconCombo, 1);
    iconRow->addWidget(pickIconBtn);
    iconRow->addWidget(resetIconBtn);

    auto* coverRow = new QHBoxLayout();
    m_coverCombo = new QComboBox(topCard);
    for (const QString& k : IconFactory::availableCoverKeys()) {
        m_coverCombo->addItem(IconFactory::coverDisplayName(k), k);
    }
    m_coverCombo->setCurrentIndex(3); // Overworld Plains default
    auto* pickCoverBtn = new QPushButton("Custom Cover...", topCard);
    auto* resetCoverBtn = new QPushButton("Reset", topCard);
    coverRow->addWidget(m_coverCombo, 1);
    coverRow->addWidget(pickCoverBtn);
    coverRow->addWidget(resetCoverBtn);

    form->addRow("Profile Type:", m_modeCombo);
    form->addRow("Profile Name:", m_nameEdit);
    form->addRow("Icon:", iconRow);
    form->addRow("Cover:", coverRow);
    topLay->addLayout(form, 1);

    m_coverPreview = new QLabel(topCard);
    m_coverPreview->setFixedSize(172, 98);
    topLay->addWidget(m_coverPreview, 0, Qt::AlignVCenter);
    root->addWidget(topCard);

    connect(m_iconCombo, &QComboBox::currentTextChanged, this, [this]() {
        m_customIconSourcePath.clear();
        refreshVisualPreviews();
    });
    connect(pickIconBtn, &QPushButton::clicked, this, [this]() {
        const QString img = QFileDialog::getOpenFileName(this, "Choose Profile Icon", "", "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
        if (img.isEmpty()) return;
        QString err;
        if (!ProfileMediaManager::validateImageFile(img, &err)) {
            QMessageBox::warning(this, "Invalid Image", err);
            return;
        }
        m_customIconSourcePath = img;
        refreshVisualPreviews();
    });
    connect(resetIconBtn, &QPushButton::clicked, this, [this]() {
        m_customIconSourcePath.clear();
        refreshVisualPreviews();
    });

    connect(m_coverCombo, &QComboBox::currentIndexChanged, this, [this]() {
        m_customCoverSourcePath.clear();
        refreshVisualPreviews();
    });
    connect(pickCoverBtn, &QPushButton::clicked, this, [this]() {
        const QString img = QFileDialog::getOpenFileName(this, "Choose Profile Cover Image", "", "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
        if (img.isEmpty()) return;
        QString err;
        if (!ProfileMediaManager::validateImageFile(img, &err)) {
            QMessageBox::warning(this, "Invalid Image", err);
            return;
        }
        m_customCoverSourcePath = img;
        refreshVisualPreviews();
    });
    connect(resetCoverBtn, &QPushButton::clicked, this, [this]() {
        m_customCoverSourcePath.clear();
        refreshVisualPreviews();
    });

    // ================= Main Tabs =================
    auto* tabs = new QTabWidget(this);

    // Tab 1: Real Minecraft Version Metadata & Mod Loader
    auto* verTab = new QWidget(tabs);
    auto* vl = new QVBoxLayout(verTab);
    vl->setSpacing(8);

    // Metadata status + Refresh bar (§8, §9)
    auto* metaRow = new QHBoxLayout();
    m_metaStatusLbl = new QLabel(verTab);
    m_metaStatusLbl->setObjectName("SecondaryText");
    m_refreshMetaBtn = new QPushButton("Refresh Versions", verTab);
    metaRow->addWidget(m_metaStatusLbl, 1);
    metaRow->addWidget(m_refreshMetaBtn);
    vl->addLayout(metaRow);

    auto* filterRow = new QHBoxLayout();
    m_versionSearch = new QLineEdit(verTab);
    m_versionSearch->setPlaceholderText("Search official Minecraft Java Edition versions...");
    m_versionSearch->setClearButtonEnabled(true);
    m_chkRelease = new QCheckBox("Releases", verTab); m_chkRelease->setChecked(true);
    m_chkSnapshot = new QCheckBox("Snapshots", verTab); m_chkSnapshot->setChecked(false);
    m_chkHistorical = new QCheckBox("Historical", verTab); m_chkHistorical->setChecked(false);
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
    m_loaderCombo->setCurrentIndex(0);

    m_loaderVersionCombo = new QComboBox(verTab);
    m_refreshLoaderBtn = new QPushButton("Refresh", verTab);
    m_refreshLoaderBtn->setToolTip("Refresh compatible loader versions from official upstream metadata");
    loaderRow->addWidget(new QLabel("Loader:", verTab));
    loaderRow->addWidget(m_loaderCombo);
    loaderRow->addSpacing(10);
    loaderRow->addWidget(new QLabel("Loader Version:", verTab));
    loaderRow->addWidget(m_loaderVersionCombo, 1);
    loaderRow->addWidget(m_refreshLoaderBtn);
    vl->addLayout(loaderRow);

    m_loaderStatusLbl = new QLabel(verTab);
    m_loaderStatusLbl->setObjectName("MutedText");
    m_loaderStatusLbl->setWordWrap(true);
    vl->addWidget(m_loaderStatusLbl);

    tabs->addTab(verTab, "Minecraft Version && Loader");

    // Tab 2: Duplicate Existing Profile
    auto* dupTab = new QWidget(tabs);
    auto* dl = new QFormLayout(dupTab);
    dl->setSpacing(10);
    m_duplicateCombo = new QComboBox(dupTab);
    for (const auto& t : m_state->targets()) {
        m_duplicateCombo->addItem(
            QIcon(IconFactory::targetIcon(t, 18)),
            QString("%1  [%2 • %3]").arg(t.name, t.mcVersion, loaderName(t.loader)),
            t.id);
    }
    if (m_duplicateCombo->count() == 0) {
        m_duplicateCombo->addItem("No existing profiles to duplicate", "");
        m_duplicateCombo->setEnabled(false);
    }
    dl->addRow("Source Profile to Duplicate:", m_duplicateCombo);
    auto* dupNote = new QLabel(
        "Duplicating creates a brand-new profile identifier and an independent copy of the profile's mutable game directory. "
        "Symbolic links are skipped for safety.",
        dupTab);
    dupNote->setObjectName("MutedText");
    dupNote->setWordWrap(true);
    dl->addRow(dupNote);
    tabs->addTab(dupTab, "Duplicate Profile");

    // Tab 3: Java & Memory Defaults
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
        if (mode == 3) tabs->setCurrentIndex(1);
        else tabs->setCurrentIndex(0);
    });

    // Footer
    auto* footer = new QHBoxLayout();
    auto* statusHint = new QLabel("Creates a persistent configured profile (status: Not Installed — game binaries are not downloaded yet).", this);
    statusHint->setObjectName("MutedText");
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* createBtn = new QPushButton("Create Profile", this);
    createBtn->setObjectName("PrimaryBtn");
    footer->addWidget(statusHint, 1);
    footer->addWidget(cancelBtn);
    footer->addWidget(createBtn);
    root->addLayout(footer);

    // Connections
    connect(m_refreshMetaBtn, &QPushButton::clicked, this, [this]() {
        m_state->versionService().refresh(m_state->isOfflineMode(), true);
    });
    connect(&m_state->versionService(), &MinecraftVersionService::versionsChanged, this, &CreateInstanceDialog::rebuildVersions);
    connect(&m_state->versionService(), &MinecraftVersionService::stateChanged, this, [this]() {
        updateMetadataStatus();
        rebuildVersions();
    });

    connect(m_versionSearch, &QLineEdit::textChanged, this, &CreateInstanceDialog::rebuildVersions);
    connect(m_chkRelease, &QCheckBox::toggled, this, &CreateInstanceDialog::rebuildVersions);
    connect(m_chkSnapshot, &QCheckBox::toggled, this, &CreateInstanceDialog::rebuildVersions);
    connect(m_chkHistorical, &QCheckBox::toggled, this, &CreateInstanceDialog::rebuildVersions);
    connect(m_versionList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem*, QListWidgetItem*) {
        updateLoaderVersions();
    });
    connect(m_loaderCombo, &QComboBox::currentIndexChanged, this, &CreateInstanceDialog::updateLoaderVersions);
    connect(m_refreshLoaderBtn, &QPushButton::clicked, this, [this]() {
        const auto loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
        const QString selVer = m_versionList->currentItem() ? m_versionList->currentItem()->data(Qt::UserRole).toString() : QString();
        if (loader != LoaderType::Vanilla && !selVer.isEmpty()) {
            m_state->loaderMetadataService().fetchVersionsForMinecraft(loader, selVer, m_state->isOfflineMode(), true);
        }
    });
    connect(&m_state->loaderMetadataService(), &LoaderMetadataService::versionsUpdated,
            this, &CreateInstanceDialog::applyLoaderQueryResult);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    connect(createBtn, &QPushButton::clicked, this, [this]() {
        const int mode = m_modeCombo->currentIndex();

        // Duplicate mode
        if (mode == 3) {
            const QString srcId = m_duplicateCombo->currentData().toString();
            if (srcId.isEmpty()) {
                QMessageBox::warning(this, "No Source Profile", "There is no existing profile selected to duplicate.");
                return;
            }
            QString err;
            const QString newId = m_state->duplicateInstance(srcId, m_nameEdit->text().trimmed(), &err);
            if (newId.isEmpty()) {
                QMessageBox::warning(this, "Duplication Failed", err);
                return;
            }
            if (!m_customIconSourcePath.isEmpty()) {
                QString imgErr;
                const QString managed = ProfileMediaManager::importIconImage(m_state->dataPaths(), newId, m_customIconSourcePath, &imgErr);
                if (!managed.isEmpty()) m_state->setTargetIcon(newId, m_iconCombo->currentText(), managed);
            }
            if (!m_customCoverSourcePath.isEmpty()) {
                QString imgErr;
                const QString managed = ProfileMediaManager::importCoverImage(m_state->dataPaths(), newId, m_customCoverSourcePath, &imgErr);
                if (!managed.isEmpty()) m_state->setTargetCover(newId, m_coverCombo->currentData().toString(), managed);
            }
            if (m_selectAsLaunchTarget) m_state->setSelectedTarget(newId);
            m_createdId = newId;
            accept();
            return;
        }

        // Standard / Custom / Modpack creation from real Minecraft version metadata
        auto* selItem = m_versionList->currentItem();
        if (!selItem || selItem->data(Qt::UserRole).toString().isEmpty()) {
            QMessageBox::warning(this, "Select Minecraft Version",
                                 "Please select an official Minecraft version from the list (use Refresh Versions if metadata is not yet loaded).");
            return;
        }

        const QString selVer = selItem->data(Qt::UserRole).toString();
        const auto verCat = static_cast<VersionCategory>(selItem->data(Qt::UserRole + 1).toInt());
        const auto loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
        const QString selLoaderVer = (loader == LoaderType::Vanilla)
                                         ? QString()
                                         : m_loaderVersionCombo->currentData().toString().trimmed();

        if (loader != LoaderType::Vanilla && selLoaderVer.isEmpty()) {
            QMessageBox::warning(this, "Select Compatible Loader Version",
                                 QString("Please wait for compatible %1 versions to load for Minecraft %2, "
                                         "or select a Minecraft version supported by %1.")
                                     .arg(loaderName(loader), selVer));
            return;
        }

        GameProfile prof;
        prof.mcVersion = selVer;
        prof.category = verCat;
        prof.loader = loader;
        prof.loaderVersion = selLoaderVer;
        prof.iconKey = m_iconCombo->currentText();
        prof.coverKey = m_coverCombo->currentData().toString();
        prof.installState = ProfileInstallState::NotInstalled;
        prof.installed = false;
        prof.useGlobalJava = m_globalJavaCheck->isChecked();
        prof.javaOverrideMode = prof.useGlobalJava ? JavaOverrideMode::InheritGlobal : JavaOverrideMode::ManualPath;
        prof.javaPath = m_javaCombo->currentData().toString();
        prof.useGlobalMemory = m_globalMemCheck->isChecked();
        prof.minRamMb = qMin(m_minRamSpin->value(), m_maxRamSpin->value());
        prof.maxRamMb = qMax(m_minRamSpin->value(), m_maxRamSpin->value());

        if (mode == 0) {
            prof.origin = ProfileOrigin::StandardVersion;
            prof.sourceMetadata = "Mojang Official Metadata";
        } else if (mode == 2) {
            prof.origin = ProfileOrigin::Modpack;
            prof.sourceMetadata = "Modpack Profile (Configured)";
        } else {
            prof.origin = ProfileOrigin::CustomProfile;
            prof.sourceMetadata = "Custom Profile";
        }

        prof.name = m_nameEdit->text().trimmed().isEmpty()
                        ? (loader == LoaderType::Vanilla
                               ? QString("Minecraft %1").arg(selVer)
                               : QString("%1 %2").arg(loaderName(loader), selVer))
                        : m_nameEdit->text().trimmed();

        QString err;
        const QString newId = m_state->addProfile(prof, m_selectAsLaunchTarget, &err);
        if (newId.isEmpty()) {
            QMessageBox::warning(this, "Could Not Create Profile", err);
            return;
        }

        // Copy & attach any selected custom icon/cover into launcher-managed storage (§14)
        if (!m_customIconSourcePath.isEmpty()) {
            QString imgErr;
            const QString managed = ProfileMediaManager::importIconImage(m_state->dataPaths(), newId, m_customIconSourcePath, &imgErr);
            if (!managed.isEmpty()) {
                m_state->setTargetIcon(newId, prof.iconKey, managed);
            } else {
                QMessageBox::warning(this, "Icon Import Warning", imgErr);
            }
        }
        if (!m_customCoverSourcePath.isEmpty()) {
            QString imgErr;
            const QString managed = ProfileMediaManager::importCoverImage(m_state->dataPaths(), newId, m_customCoverSourcePath, &imgErr);
            if (!managed.isEmpty()) {
                m_state->setTargetCover(newId, prof.coverKey, managed);
            } else {
                QMessageBox::warning(this, "Cover Import Warning", imgErr);
            }
        }

        m_createdId = newId;
        accept();
    });

    // If cache is empty and online, kick off async fetch automatically
    if (!m_state->versionService().hasCachedData() && !m_state->isOfflineMode() &&
        m_state->versionService().state() != MetadataFetchState::Loading) {
        m_state->versionService().refresh(false, false);
    }

    updateMetadataStatus();
    rebuildVersions();
    updateLoaderVersions();
    refreshVisualPreviews();
}

void CreateInstanceDialog::refreshVisualPreviews() {
    GameProfile tmp;
    tmp.isInstance = true;
    tmp.iconKey = m_iconCombo->currentText();
    tmp.customIconPath = m_customIconSourcePath;
    tmp.coverKey = m_coverCombo->currentData().toString();
    tmp.coverImagePath = m_customCoverSourcePath;
    m_iconPreview->setPixmap(IconFactory::targetIcon(tmp, 48));
    m_coverPreview->setPixmap(IconFactory::profileCoverPixmap(tmp, m_coverPreview->size()));
}

void CreateInstanceDialog::updateMetadataStatus() {
    const auto& svc = m_state->versionService();
    const auto st = svc.state();
    m_metaStatusLbl->setText(svc.statusSummary());
    m_refreshMetaBtn->setEnabled(st != MetadataFetchState::Loading && !m_state->isOfflineMode());

    if (st == MetadataFetchState::ErrorNoCache || st == MetadataFetchState::OfflineNoCache) {
        m_metaStatusLbl->setStyleSheet("color: #E57373; font-weight: 600;");
    } else if (st == MetadataFetchState::ErrorWithCache) {
        m_metaStatusLbl->setStyleSheet("color: #E6B86A; font-weight: 600;");
    } else if (st == MetadataFetchState::ReadyLive) {
        m_metaStatusLbl->setStyleSheet("color: #72D6A0;");
    } else {
        m_metaStatusLbl->setStyleSheet("");
    }
}

void CreateInstanceDialog::rebuildVersions() {
    const QString prevId = m_versionList->currentItem() ? m_versionList->currentItem()->data(Qt::UserRole).toString() : QString();
    m_versionList->clear();

    const auto& allVersions = m_state->versionService().versions();
    if (allVersions.isEmpty()) {
        const auto st = m_state->versionService().state();
        QString msg = "No Minecraft version metadata cached yet.";
        if (st == MetadataFetchState::Loading) msg = "Loading official Minecraft Java Edition version manifest...";
        else if (st == MetadataFetchState::ErrorNoCache) msg = "Network error: " + m_state->versionService().lastError();
        else if (st == MetadataFetchState::OfflineNoCache) msg = "Offline mode active and no cached version metadata is available.";
        auto* placeholder = new QListWidgetItem(msg, m_versionList);
        placeholder->setFlags(Qt::NoItemFlags);
        return;
    }

    const QString q = m_versionSearch->text().trimmed();
    int restoreRow = -1;
    int shown = 0;

    for (const auto& v : allVersions) {
        if (v.category == VersionCategory::Release && !m_chkRelease->isChecked()) continue;
        if (v.category == VersionCategory::Snapshot && !m_chkSnapshot->isChecked()) continue;
        if (v.category == VersionCategory::Historical && !m_chkHistorical->isChecked()) continue;
        if (!q.isEmpty() && !v.id.contains(q, Qt::CaseInsensitive) && !v.type.contains(q, Qt::CaseInsensitive)) continue;

        const QString typeLabel = (v.type == "release") ? "Release"
                                : (v.type == "snapshot") ? "Snapshot"
                                : (v.type == "old_beta") ? "Old Beta" : "Old Alpha";

        auto* item = new QListWidgetItem(
            QString("Minecraft %1   •   %2   •   %3").arg(v.id, typeLabel, v.releaseDateShort),
            m_versionList);
        item->setData(Qt::UserRole, v.id);
        item->setData(Qt::UserRole + 1, static_cast<int>(v.category));
        if (!prevId.isEmpty() && v.id == prevId) restoreRow = shown;
        ++shown;
    }

    if (shown == 0) {
        auto* none = new QListWidgetItem("No Minecraft versions match your search/filters.", m_versionList);
        none->setFlags(Qt::NoItemFlags);
    } else {
        m_versionList->setCurrentRow(restoreRow >= 0 ? restoreRow : 0);
    }
}

void CreateInstanceDialog::updateLoaderVersions() {
    m_loaderVersionCombo->clear();
    const auto loader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
    const QString selVer = m_versionList->currentItem() ? m_versionList->currentItem()->data(Qt::UserRole).toString() : QString();

    if (loader == LoaderType::Vanilla) {
        m_loaderVersionCombo->addItem("None (Pure Vanilla)", "");
        m_loaderVersionCombo->setEnabled(false);
        m_refreshLoaderBtn->setEnabled(false);
        m_loaderStatusLbl->setText("Pure official Mojang Vanilla Minecraft.");
        m_loaderStatusLbl->setStyleSheet("");
        return;
    }

    if (selVer.isEmpty()) {
        m_loaderVersionCombo->addItem("Select a Minecraft version first", "");
        m_loaderVersionCombo->setEnabled(false);
        m_refreshLoaderBtn->setEnabled(false);
        m_loaderStatusLbl->setText("Choose a Minecraft version above to load compatible loader versions.");
        m_loaderStatusLbl->setStyleSheet("");
        return;
    }

    m_refreshLoaderBtn->setEnabled(!m_state->isOfflineMode());
    const auto cached = m_state->loaderMetadataService().cachedVersions(loader, selVer);
    if (cached.state != LoaderQueryState::Idle) {
        applyLoaderQueryResult(loader, selVer, cached);
    }
    m_state->loaderMetadataService().fetchVersionsForMinecraft(loader, selVer, m_state->isOfflineMode(), false);
}

void CreateInstanceDialog::applyLoaderQueryResult(LoaderType loader,
                                                  const QString& mcVersion,
                                                  const LoaderVersionQueryResult& result) {
    const auto curLoader = static_cast<LoaderType>(m_loaderCombo->currentData().toInt());
    const QString curMc = m_versionList->currentItem() ? m_versionList->currentItem()->data(Qt::UserRole).toString() : QString();
    if (loader != curLoader || mcVersion != curMc) return;

    const QString prevVer = m_loaderVersionCombo->currentData().toString();
    m_loaderVersionCombo->clear();

    if (result.state == LoaderQueryState::Loading && result.versions.isEmpty()) {
        m_loaderVersionCombo->addItem(QString("Loading %1 versions...").arg(loaderName(loader)), "");
        m_loaderVersionCombo->setEnabled(false);
        m_loaderStatusLbl->setText(result.statusMessage);
        m_loaderStatusLbl->setStyleSheet("");
        return;
    }

    if (result.versions.isEmpty()) {
        const QString msg = result.statusMessage.isEmpty()
                                ? QString("No compatible %1 versions for Minecraft %2.").arg(loaderName(loader), mcVersion)
                                : result.statusMessage;
        m_loaderVersionCombo->addItem(msg, "");
        m_loaderVersionCombo->setEnabled(false);
        m_loaderStatusLbl->setText(msg);
        m_loaderStatusLbl->setStyleSheet(result.state == LoaderQueryState::Error
                                             ? "color: #E57373; font-weight: 600;"
                                             : "color: #E6B86A; font-weight: 600;");
        return;
    }

    int preferredIdx = 0;
    bool foundPreferred = false;
    for (int i = 0; i < result.versions.size(); ++i) {
        const auto& v = result.versions[i];
        const bool isCached = m_state->loaderMetadataService().isProfileOverlayCached(loader, mcVersion, v.version);
        const QString label = isCached ? (v.displayLabel() + "  [Cached]") : v.displayLabel();
        m_loaderVersionCombo->addItem(label, v.version);
        if (!prevVer.isEmpty() && v.version == prevVer) {
            preferredIdx = i;
            foundPreferred = true;
        } else if (!foundPreferred && (v.recommended || v.stable)) {
            preferredIdx = i;
            foundPreferred = true;
        }
    }
    m_loaderVersionCombo->setCurrentIndex(preferredIdx);
    m_loaderVersionCombo->setEnabled(true);
    m_loaderStatusLbl->setText(result.statusMessage);
    m_loaderStatusLbl->setStyleSheet(result.state == LoaderQueryState::Ready
                                         ? "color: #72D6A0;"
                                         : (result.state == LoaderQueryState::OfflineCached ? "color: #E6B86A;" : ""));
}

} // namespace hiko
