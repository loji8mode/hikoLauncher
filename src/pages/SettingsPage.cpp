#include "SettingsPage.h"
#include "../core/ContentMetadataParser.h"
#include "../core/DirectoryOpener.h"
#include "../core/StorageAuditService.h"
#include "../dialogs/AccountSkinDialog.h"
#include "../dialogs/MicrosoftAuthDialog.h"
#include "../widgets/SkinPreviewWidget.h"
#include "../dialogs/JavaInstallDialog.h"
#include "../widgets/Badge.h"
#include "../widgets/EmptyErrorLoading.h"
#include "../widgets/IconFactory.h"
#include "../widgets/SettingsSection.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSystemTrayIcon>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace hiko {

SettingsPage::SettingsPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* lay = new QHBoxLayout(this);
    lay->setContentsMargins(16, 14, 16, 12);
    lay->setSpacing(14);

    m_catList = new QListWidget(this);
    m_catList->setFixedWidth(208);
    m_catList->addItems({
        "General",
        "Appearance",
        "Language",
        "Accounts",
        "Minecraft",
        "Java & Performance",
        "Content Sources",
        "Downloads",
        "Local Servers",
        "Network & ZeroTier",
        "Storage",
        "Backups",
        "Updates",
        "Advanced & Diagnostics",
        "About"
    });

    m_stack = new QStackedWidget(this);
    m_categoryBuilt.fill(false, 15);
    for (int i = 0; i < 15; ++i) {
        m_stack->addWidget(new QWidget(m_stack)); // Lazy placeholders (Milestone 5.0D)
    }

    lay->addWidget(m_catList);
    lay->addWidget(m_stack, 1);

    connect(m_catList, &QListWidget::currentRowChanged, this, [this](int idx) {
        if (idx < 0 || idx >= m_stack->count()) return;
        ensureCategoryBuilt(idx);
        m_stack->setCurrentIndex(idx);
    });
    connect(m_state, &AppState::accountsChanged, this, &SettingsPage::rebuildAccountsList);
    connect(m_state, &AppState::javaRuntimesChanged, this, &SettingsPage::rebuildJavaTable);
    connect(&m_state->javaService(), &JavaRuntimeService::scanStarted, this, [this]() {
        if (m_javaStatusLbl) m_javaStatusLbl->setText("Scanning system and managed Java runtimes...");
    });
    connect(&m_state->javaService(), &JavaRuntimeService::scanFinished, this, [this](int valid, int total) {
        if (m_javaStatusLbl) {
            m_javaStatusLbl->setText(QString("Detected %1 valid Java runtime%2 (%3 total entries).")
                                         .arg(valid).arg(valid == 1 ? "" : "s").arg(total));
        }
        rebuildJavaTable();
    });
    m_catList->setCurrentRow(0);
}

void SettingsPage::ensureCategoryBuilt(int index) {
    if (index < 0 || index >= m_categoryBuilt.size() || m_categoryBuilt[index]) return;
    QWidget* built = nullptr;
    switch (index) {
        case CatGeneral:        built = buildGeneralPage(); break;
        case CatAppearance:     built = buildAppearancePage(); break;
        case CatLanguage:       built = buildLanguagePage(); break;
        case CatAccounts:       built = buildAccountsPage(); break;
        case CatMinecraft:      built = buildMinecraftPage(); break;
        case CatJavaPerf:       built = buildJavaPerfPage(); break;
        case CatContentSources: built = buildContentSourcesPage(); break;
        case CatDownloads:      built = buildDownloadsPage(); break;
        case CatLocalServers:   built = buildLocalServersPage(); break;
        case CatNetwork:        built = buildNetworkPage(); break;
        case CatStorage:        built = buildStoragePage(); break;
        case CatBackups:        built = buildBackupsPage(); break;
        case CatUpdates:        built = buildUpdatesPage(); break;
        case CatAdvanced:       built = buildAdvancedPage(); break;
        case CatAbout:          built = buildAboutPage(); break;
        default: return;
    }
    m_categoryBuilt[index] = true;
    QWidget* old = m_stack->widget(index);
    m_stack->removeWidget(old);
    if (old) old->deleteLater();
    m_stack->insertWidget(index, wrapScroll(built));
}

void SettingsPage::selectCategory(int index) {
    const int clamped = qBound(0, index, m_catList->count() - 1);
    ensureCategoryBuilt(clamped);
    m_catList->setCurrentRow(clamped);
    m_stack->setCurrentIndex(clamped);
}

QWidget* SettingsPage::wrapScroll(QWidget* inner) {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setWidget(inner);
    return scroll;
}

QWidget* SettingsPage::buildGeneralPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    auto* sec1 = new SettingsSection("General Preferences", "Language, startup behavior, and launch state persistence.", w);
    auto* lang = new QComboBox(sec1);
    lang->addItem("English (US)");
    lang->setCurrentIndex(0);
    sec1->addRow("Interface Language", "English (US) is currently supported.", lang);

    auto* launchBeh = new QComboBox(sec1);
    launchBeh->addItems({"Remember last selected version or instance", "Always select newest installed instance"});
    sec1->addRow("Default Launch Target Behavior", "Applies to selected version/instance — never forces world selection.", launchBeh);

    auto* remAcc = new QCheckBox("Enabled", sec1);
    remAcc->setChecked(m_state->settings().rememberSelectedAccount);
    connect(remAcc, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().rememberSelectedAccount = v; m_state->notifySettingsChanged();
    });
    sec1->addRow("Remember Selected Account", "Restores active account on next launch.", remAcc);

    auto* remTgt = new QCheckBox("Enabled", sec1);
    remTgt->setChecked(m_state->settings().rememberSelectedTarget);
    connect(remTgt, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().rememberSelectedTarget = v; m_state->notifySettingsChanged();
    });
    sec1->addRow("Remember Selected Version / Instance", "Persists the last selected launch target locally.", remTgt);
    lay->addWidget(sec1);

    auto* sec2 = new SettingsSection(
        "System Tray & Gameplay Visibility",
        "Control native Linux desktop system tray integration and automatic hiding while Minecraft is running.", w);

    auto* trayStatusLbl = new QLabel(sec2);
    trayStatusLbl->setWordWrap(true);
    trayStatusLbl->setObjectName("SecondaryText");
    auto refreshTrayStatus = [this, trayStatusLbl]() {
        const bool avail = QSystemTrayIcon::isSystemTrayAvailable();
        const bool en = m_state->settings().tray.enableSystemTray;
        if (!en) {
            trayStatusLbl->setText(avail
                ? "System tray detected, but tray integration is currently disabled."
                : "System tray integration is disabled (no desktop system tray detected).");
        } else if (avail) {
            trayStatusLbl->setText("Native desktop system tray detected and active.");
        } else {
            trayStatusLbl->setText("No usable desktop system tray detected — hikoLauncher will minimize or remain visible so it never becomes inaccessible.");
        }
    };

    auto* enTrayChk = new QCheckBox("Enabled", sec2);
    enTrayChk->setChecked(m_state->settings().tray.enableSystemTray);
    auto* hideOnGameChk = new QCheckBox("Enabled", sec2);
    hideOnGameChk->setChecked(m_state->settings().tray.hideToTrayOnGameLaunch);
    auto* restoreOnExitChk = new QCheckBox("Enabled", sec2);
    restoreOnExitChk->setChecked(m_state->settings().tray.restoreOnGameExit);
    auto* minToTrayChk = new QCheckBox("Enabled", sec2);
    minToTrayChk->setChecked(m_state->settings().tray.minimizeToTray);
    auto* closeToTrayChk = new QCheckBox("Enabled", sec2);
    closeToTrayChk->setChecked(m_state->settings().tray.closeToTray);

    auto syncSubChecks = [enTrayChk, hideOnGameChk, restoreOnExitChk, minToTrayChk, closeToTrayChk, refreshTrayStatus]() {
        const bool on = enTrayChk->isChecked();
        hideOnGameChk->setEnabled(on);
        restoreOnExitChk->setEnabled(on);
        minToTrayChk->setEnabled(on);
        closeToTrayChk->setEnabled(on);
        refreshTrayStatus();
    };
    syncSubChecks();

    connect(enTrayChk, &QCheckBox::toggled, this, [this, syncSubChecks](bool v) {
        m_state->settings().tray.enableSystemTray = v;
        m_state->settings().backgroundModeEnabled = v;
        m_state->notifySettingsChanged();
        syncSubChecks();
    });
    connect(hideOnGameChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().tray.hideToTrayOnGameLaunch = v;
        m_state->notifySettingsChanged();
    });
    connect(restoreOnExitChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().tray.restoreOnGameExit = v;
        m_state->notifySettingsChanged();
    });
    connect(minToTrayChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().tray.minimizeToTray = v;
        m_state->notifySettingsChanged();
    });
    connect(closeToTrayChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().tray.closeToTray = v;
        m_state->settings().closeBehavior = v ? CloseBehavior::KeepInBackground : CloseBehavior::CloseCompletely;
        m_state->notifySettingsChanged();
    });

    sec2->addRow("Enable System Tray Integration",
                 "Shows the hikoLauncher icon in your desktop system tray (default enabled).", enTrayChk);
    sec2->addRow("Hide Launcher When Minecraft Starts",
                 "Automatically hides hikoLauncher to the system tray once Minecraft successfully starts (never during downloads or dialogs).", hideOnGameChk);
    sec2->addRow("Restore Launcher When Minecraft Exits",
                 "Automatically brings hikoLauncher back after the last running Minecraft game exits (always restores on launch failure or crash).", restoreOnExitChk);
    sec2->addRow("Minimize to Tray",
                 "Optional: hides the window into the system tray instead of the taskbar when minimized (default disabled).", minToTrayChk);
    sec2->addRow("Close Window to Tray",
                 "Optional: keeps hikoLauncher in the system tray when clicking the window close button (default disabled; always confirms before stopping active servers or games).", closeToTrayChk);
    sec2->addRow("Tray Status", "Current desktop environment tray availability.", trayStatusLbl);
    lay->addWidget(sec2);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildAppearancePage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    auto* sec = new SettingsSection("Theme & Visual Identity", "hikoLauncher uses a clean white, mint-green (#72D6A0), and sakura-pink (#E99ABB) identity.", w);

    auto* themeCombo = new QComboBox(sec);
    themeCombo->addItems({"Dark Theme (Default)", "Light Theme", "Follow System Theme"});
    themeCombo->setCurrentIndex(static_cast<int>(m_state->settings().themeMode));
    connect(themeCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_state->settings().themeMode = static_cast<ThemeMode>(i);
        m_state->notifySettingsChanged();
    });
    sec->addRow("Color Theme", "Switch live between Dark, Light, and System themes.", themeCombo);

    auto* accentCombo = new QComboBox(sec);
    accentCombo->addItems({"Balanced Mint Green & Sakura Pink", "Green Primary Focus", "Pink Primary Focus"});
    accentCombo->setCurrentIndex(static_cast<int>(m_state->settings().accentPreset));
    connect(accentCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_state->settings().accentPreset = static_cast<AccentPreset>(i);
        m_state->notifySettingsChanged();
    });
    sec->addRow("Accent Balance", "Choose how green and pink primary controls are emphasized.", accentCombo);

    auto* scaleSpin = new QSpinBox(sec);
    scaleSpin->setRange(85, 125); scaleSpin->setSingleStep(5);
    scaleSpin->setValue(m_state->settings().uiScalePercent); scaleSpin->setSuffix(" %");
    connect(scaleSpin, &QSpinBox::valueChanged, this, [this](int v) {
        m_state->settings().uiScalePercent = v; m_state->notifySettingsChanged();
    });
    sec->addRow("Interface Font Scale", "Adjusts typography scale cleanly across all pages.", scaleSpin);

    auto* iconSpin = new QSpinBox(sec);
    iconSpin->setRange(28, 56); iconSpin->setSingleStep(4);
    iconSpin->setValue(m_state->settings().iconSizePx); iconSpin->setSuffix(" px");
    connect(iconSpin, &QSpinBox::valueChanged, this, [this](int v) {
        m_state->settings().iconSizePx = v; m_state->notifySettingsChanged();
    });
    sec->addRow("Instance Card Icon Size", "Preferred icon size in instance grids.", iconSpin);

    auto* compactChk = new QCheckBox("Enable compact spacing", sec);
    compactChk->setChecked(m_state->settings().compactLayout);
    connect(compactChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().compactLayout = v; m_state->notifySettingsChanged();
    });
    sec->addRow("Compact Layout", "Reduces control padding for 1280×720 / 1366×768 screens.", compactChk);

    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildMinecraftPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    auto* sec = new SettingsSection("Default Minecraft Launch Configuration",
                                    "Persisted global defaults inherited by all profiles unless overridden per-profile.", w);
    auto* resRow = new QWidget(sec);
    auto* rh = new QHBoxLayout(resRow);
    rh->setContentsMargins(0, 0, 0, 0);
    auto* wEd = new QLineEdit(m_state->settings().defaultGameWidth, resRow); wEd->setFixedWidth(72);
    auto* hEd = new QLineEdit(m_state->settings().defaultGameHeight, resRow); hEd->setFixedWidth(72);
    rh->addWidget(wEd); rh->addWidget(new QLabel("×", resRow)); rh->addWidget(hEd);
    connect(wEd, &QLineEdit::editingFinished, this, [this, wEd]() {
        bool ok = false;
        const int v = wEd->text().trimmed().toInt(&ok);
        if (ok && v >= 320 && v <= 7680) {
            m_state->settings().defaultGameWidth = QString::number(v);
            m_state->notifySettingsChanged();
        } else {
            wEd->setText(m_state->settings().defaultGameWidth);
        }
    });
    connect(hEd, &QLineEdit::editingFinished, this, [this, hEd]() {
        bool ok = false;
        const int v = hEd->text().trimmed().toInt(&ok);
        if (ok && v >= 240 && v <= 4320) {
            m_state->settings().defaultGameHeight = QString::number(v);
            m_state->notifySettingsChanged();
        } else {
            hEd->setText(m_state->settings().defaultGameHeight);
        }
    });
    sec->addRow("Default Game Window Size", "Initial resolution passed to Minecraft when not maximized/fullscreen.", resRow);

    auto* modeWrap = new QWidget(sec);
    auto* ml = new QHBoxLayout(modeWrap);
    ml->setContentsMargins(0, 0, 0, 0);
    ml->setSpacing(14);
    auto* maxChk = new QCheckBox("Start maximized", modeWrap);
    maxChk->setChecked(m_state->settings().defaultMaximized);
    auto* fullChk = new QCheckBox("Start fullscreen", modeWrap);
    fullChk->setChecked(m_state->settings().defaultFullscreen);
    ml->addWidget(maxChk);
    ml->addWidget(fullChk);
    connect(maxChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().defaultMaximized = v;
        m_state->notifySettingsChanged();
    });
    connect(fullChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().defaultFullscreen = v;
        m_state->notifySettingsChanged();
    });
    sec->addRow("Window Mode", "Default window presentation for Minecraft profiles.", modeWrap);

    auto* jvmEd = new QLineEdit(m_state->settings().globalJvmArgs, sec);
    jvmEd->setMinimumWidth(340);
    jvmEd->setPlaceholderText("e.g. -XX:+UseG1GC -XX:+UnlockExperimentalVMOptions");
    connect(jvmEd, &QLineEdit::editingFinished, this, [this, jvmEd]() {
        m_state->settings().globalJvmArgs = jvmEd->text().trimmed();
        m_state->notifySettingsChanged();
    });
    sec->addRow("Global JVM Launch Arguments", "Parsed as structured arguments (never shell-concatenated). Inherited by profiles.", jvmEd);

    auto* grpEd = new QLineEdit(m_state->settings().defaultInstanceGroup, sec);
    grpEd->setFixedWidth(180);
    connect(grpEd, &QLineEdit::editingFinished, this, [this, grpEd]() {
        m_state->settings().defaultInstanceGroup = grpEd->text().trimmed();
        m_state->notifySettingsChanged();
    });
    sec->addRow("Default Profile Group", "Group label assigned to newly created profiles.", grpEd);
    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildJavaPerfPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    // Real Java Runtime Management (§7, §9, §10, §11)
    auto* javaSec = new SettingsSection(
        "Java Runtimes",
        "Real Linux Java discovery (PATH, JAVA_HOME, /usr/lib/jvm, shared/java/) with executable probing and verified Eclipse Adoptium installs.",
        w);

    m_javaStatusLbl = new QLabel(
        m_state->javaService().isScanning()
            ? "Scanning system and managed Java runtimes..."
            : QString("%1 Java runtime entries loaded.").arg(m_state->javaRuntimes().size()),
        javaSec);
    m_javaStatusLbl->setObjectName("SecondaryText");
    javaSec->addFullWidget(m_javaStatusLbl);

    auto* jBar = new QWidget(javaSec);
    auto* jbl = new QVBoxLayout(jBar);
    jbl->setContentsMargins(0, 0, 0, 0);
    jbl->setSpacing(6);

    auto* row1 = new QHBoxLayout();
    row1->setSpacing(6);
    auto* scanBtn = new QPushButton("Scan System", jBar);
    auto* addBtn = new QPushButton("Add Java Manually", jBar);
    auto* installBtn = new QPushButton("Install Compatible Java...", jBar);
    installBtn->setObjectName("PrimaryBtn");
    auto* dirBtn = new QPushButton("Open Java Dir", jBar);
    row1->addWidget(scanBtn);
    row1->addWidget(addBtn);
    row1->addWidget(installBtn);
    row1->addStretch();
    row1->addWidget(dirBtn);
    jbl->addLayout(row1);

    auto* row2 = new QHBoxLayout();
    row2->setSpacing(6);
    auto* testBtn = new QPushButton("Test Selected", jBar);
    auto* defBtn = new QPushButton("Set Global Default", jBar);
    auto* remBtn = new QPushButton("Remove Managed Java", jBar);
    remBtn->setObjectName("DangerBtn");
    row2->addWidget(testBtn);
    row2->addWidget(defBtn);
    row2->addStretch();
    row2->addWidget(remBtn);
    jbl->addLayout(row2);
    javaSec->addFullWidget(jBar);

    m_javaTable = new QTableWidget(0, 7, javaSec);
    m_javaTable->setMinimumHeight(185);
    m_javaTable->setHorizontalHeaderLabels({"Default", "Version", "Vendor", "Arch", "Origin", "Status", "Executable Path"});
    m_javaTable->horizontalHeader()->setStretchLastSection(true);
    m_javaTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_javaTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_javaTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    javaSec->addFullWidget(m_javaTable);

    auto* autoSelChk = new QCheckBox("Automatically choose compatible Java version per Minecraft release", javaSec);
    autoSelChk->setChecked(m_state->settings().autoSelectJava);
    connect(autoSelChk, &QCheckBox::toggled, this, [this](bool on) {
        m_state->settings().autoSelectJava = on;
        m_state->notifySettingsChanged();
    });
    javaSec->addRow("Automatic Java Selection",
                    "Uses official Mojang per-version javaVersion metadata (with documented fallback rules) and never silently picks an incompatible JVM.",
                    autoSelChk);
    lay->addWidget(javaSec);

    connect(scanBtn, &QPushButton::clicked, this, [this]() { m_state->rescanJava(); });
    connect(addBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, "Select Java Executable", "/usr/lib/jvm");
        if (p.isEmpty()) return;
        QString err;
        if (!m_state->addManualJava(p, &err)) {
            QMessageBox::warning(this, "Invalid Java Executable", err);
        }
    });
    connect(installBtn, &QPushButton::clicked, this, [this]() {
        int suggested = 21;
        if (const auto* sel = m_state->selectedTarget()) {
            suggested = m_state->javaRequirementForProfile(*sel).recommendedMajor;
        }
        JavaInstallDialog dlg(m_state, suggested, this);
        dlg.exec();
    });
    connect(testBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_javaTable->currentRow();
        if (r < 0 || r >= m_state->javaRuntimes().size()) return;
        const QString path = m_state->javaRuntimes()[r].path;
        const JavaRuntime probed = m_state->javaService().testRuntime(path);
        const QString msg = QString("Path: %1\nCanonical: %2\nStatus: %3\nVersion: %4 (Major %5)\nVendor: %6\nArchitecture: %7\nDetails: %8")
                                .arg(probed.path,
                                     probed.canonicalPath,
                                     javaValidationStatusName(probed.validationStatus),
                                     probed.version.isEmpty() ? "(none)" : probed.version)
                                .arg(probed.majorVersion)
                                .arg(probed.vendor.isEmpty() ? "(unknown)" : probed.vendor,
                                     probed.arch.isEmpty() ? "(unknown)" : probed.arch,
                                     probed.statusMessage);
        if (probed.verified) {
            QMessageBox::information(this, "Java Runtime Verified", msg);
        } else {
            QMessageBox::warning(this, "Java Validation Failed", msg);
        }
    });
    connect(defBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_javaTable->currentRow();
        if (r < 0 || r >= m_state->javaRuntimes().size()) return;
        const auto& j = m_state->javaRuntimes()[r];
        if (!j.verified) {
            QMessageBox::warning(this, "Invalid Runtime", "Cannot set an invalid or missing Java runtime as the global default.");
            return;
        }
        m_state->setDefaultJavaPath(j.path);
    });
    connect(remBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_javaTable->currentRow();
        if (r < 0 || r >= m_state->javaRuntimes().size()) return;
        const JavaRuntime rt = m_state->javaRuntimes()[r];

        if (rt.origin == JavaOrigin::SystemDetected) {
            QMessageBox::information(
                this, "System Java Protected",
                "System-installed Java runtimes are managed by your Linux package manager and are never removed by hikoLauncher.");
            return;
        }

        const QStringList refs = m_state->profileRepository().profileNamesReferencingJavaPath(rt.path, rt.canonicalPath);
        QString prompt = (rt.origin == JavaOrigin::LauncherManaged)
                             ? QString("Delete launcher-managed Java %1 from:\n%2 ?").arg(rt.version, rt.path)
                             : QString("Remove manually added Java entry '%1' from hikoLauncher? (Disk files will NOT be deleted.)").arg(rt.path);
        if (!refs.isEmpty()) {
            prompt += QString("\n\nWarning: %1 profile(s) currently reference this Java runtime (%2).\n"
                              "Removing it will reset those profiles to Global Java selection.")
                          .arg(refs.size()).arg(refs.join(", "));
        }

        if (QMessageBox::warning(this, "Confirm Removal", prompt, QMessageBox::Yes | QMessageBox::Cancel) != QMessageBox::Yes) {
            return;
        }

        QString err;
        const bool ok = (rt.origin == JavaOrigin::LauncherManaged)
                            ? m_state->removeManagedJava(rt.id, &err)
                            : m_state->removeManualJava(rt.id, &err);
        if (!ok) {
            QMessageBox::warning(this, "Removal Failed", err);
        }
    });
    connect(dirBtn, &QPushButton::clicked, this, [this]() {
        const auto res = DirectoryOpener::openDirectory(m_state->dataPaths().sharedJavaDir(), true);
        if (!res.ok) {
            QMessageBox::warning(this, "Unable to Open Java Directory", res.errorMessage);
        }
    });

    // Real Global Memory & Linux Performance Configuration (§12, §13)
    const auto& sys = m_state->systemInfo();
    const auto rec = LaunchConfig::computeRecommendedMemory(sys.totalRamMb, sys.availableRamMb);
    auto* perfSec = new SettingsSection(
        "Memory & Linux Performance Integrations",
        QString("Detected system RAM: %1 MB total (%2 MB currently available). Recommended Minecraft heap: %3–%4 MB (safe ceiling: %5 MB).")
            .arg(sys.totalRamMb).arg(sys.availableRamMb)
            .arg(rec.recommendedMinMb).arg(rec.recommendedMaxMb).arg(rec.safeCeilingMb),
        w);

    auto* autoRamChk = new QCheckBox("Automatic RAM allocation (adapts safely to system RAM)", perfSec);
    autoRamChk->setChecked(m_state->settings().autoRamAllocation);
    perfSec->addRow("Allocation Mode", "Automatically selects safe -Xms / -Xmx defaults leaving headroom for Linux.", autoRamChk);

    auto* minSpin = new QSpinBox(perfSec);
    minSpin->setRange(256, qMax(1024, sys.totalRamMb - 512));
    minSpin->setSingleStep(256);
    minSpin->setValue(m_state->settings().globalMinRamMb);
    minSpin->setSuffix(" MB");
    minSpin->setEnabled(!m_state->settings().autoRamAllocation);
    perfSec->addRow("Global Minimum Heap (-Xms)", "Initial Java heap size when Manual allocation is selected.", minSpin);

    auto* maxSpin = new QSpinBox(perfSec);
    maxSpin->setRange(512, qMax(1024, sys.totalRamMb - 512));
    maxSpin->setSingleStep(256);
    maxSpin->setValue(m_state->settings().globalMaxRamMb);
    maxSpin->setSuffix(" MB");
    maxSpin->setEnabled(!m_state->settings().autoRamAllocation);
    perfSec->addRow("Global Maximum Heap (-Xmx)", "Maximum Java heap size (actual OS process memory will exceed -Xmx).", maxSpin);

    auto* warnLbl = new QLabel(perfSec);
    warnLbl->setWordWrap(true);
    perfSec->addFullWidget(warnLbl);

    auto updateMemValidation = [this, minSpin, maxSpin, warnLbl, sys, rec]() {
        const bool isAuto = m_state->settings().autoRamAllocation;
        const int effMin = isAuto ? rec.recommendedMinMb : minSpin->value();
        const int effMax = isAuto ? rec.recommendedMaxMb : maxSpin->value();
        const auto val = LaunchConfig::validateMemoryAllocation(effMin, effMax, sys.totalRamMb, sys.availableRamMb);
        warnLbl->setText(val.message);
        if (!val.valid) {
            warnLbl->setStyleSheet("color: #E57373; font-weight: 600;");
        } else if (val.hasWarning) {
            warnLbl->setStyleSheet("color: #E6B86A; font-weight: 600;");
        } else {
            warnLbl->setStyleSheet("");
            warnLbl->setObjectName("MutedText");
        }
    };

    connect(autoRamChk, &QCheckBox::toggled, this, [this, minSpin, maxSpin, updateMemValidation](bool on) {
        m_state->settings().autoRamAllocation = on;
        minSpin->setEnabled(!on);
        maxSpin->setEnabled(!on);
        updateMemValidation();
        m_state->notifySettingsChanged();
    });
    connect(minSpin, &QSpinBox::valueChanged, this, [this, minSpin, maxSpin, updateMemValidation](int val) {
        if (val > maxSpin->value()) {
            maxSpin->blockSignals(true);
            maxSpin->setValue(val);
            maxSpin->blockSignals(false);
            m_state->settings().globalMaxRamMb = val;
        }
        m_state->settings().globalMinRamMb = val;
        updateMemValidation();
        m_state->notifySettingsChanged();
    });
    connect(maxSpin, &QSpinBox::valueChanged, this, [this, minSpin, maxSpin, updateMemValidation](int val) {
        if (val < minSpin->value()) {
            minSpin->blockSignals(true);
            minSpin->setValue(val);
            minSpin->blockSignals(false);
            m_state->settings().globalMinRamMb = val;
        }
        m_state->settings().globalMaxRamMb = val;
        updateMemValidation();
        m_state->notifySettingsChanged();
    });
    updateMemValidation();

    auto* gmChk = new QCheckBox(sys.hasGameMode ? "Enable Feral GameMode (gamemoderun detected)" : "Feral GameMode not installed on system", perfSec);
    gmChk->setChecked(m_state->settings().useGameMode && sys.hasGameMode);
    gmChk->setEnabled(sys.hasGameMode);
    connect(gmChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().useGameMode = v;
        m_state->notifySettingsChanged();
    });
    perfSec->addRow("Feral GameMode", "Wraps future Minecraft launches with gamemoderun when available.", gmChk);

    auto* mhChk = new QCheckBox(sys.hasMangoHud ? "Enable MangoHud overlay (mangohud detected)" : "MangoHud not installed on system", perfSec);
    mhChk->setChecked(m_state->settings().useMangoHud && sys.hasMangoHud);
    mhChk->setEnabled(sys.hasMangoHud);
    connect(mhChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().useMangoHud = v;
        m_state->notifySettingsChanged();
    });
    perfSec->addRow("MangoHud Overlay", "Optional FPS/frametime HUD when installed on Linux.", mhChk);

    lay->addWidget(perfSec);
    lay->addStretch();
    rebuildJavaTable();
    return w;
}

void SettingsPage::rebuildJavaTable() {
    if (!m_javaTable) return;
    const auto& list = m_state->javaRuntimes();
    m_javaTable->setRowCount(list.size());
    int validCount = 0;
    for (int i = 0; i < list.size(); ++i) {
        const auto& j = list[i];
        if (j.verified) ++validCount;
        m_javaTable->setItem(i, 0, new QTableWidgetItem(j.isDefault ? "★ Default" : ""));
        m_javaTable->setItem(i, 1, new QTableWidgetItem(j.version.isEmpty() ? "(unknown)" : j.version));
        m_javaTable->setItem(i, 2, new QTableWidgetItem(j.vendor.isEmpty() ? "Unknown" : j.vendor));
        m_javaTable->setItem(i, 3, new QTableWidgetItem(j.arch.isEmpty() ? "?" : j.arch));
        m_javaTable->setItem(i, 4, new QTableWidgetItem(javaOriginName(j.origin)));
        auto* statusItem = new QTableWidgetItem(javaValidationStatusName(j.validationStatus));
        statusItem->setToolTip(j.statusMessage);
        m_javaTable->setItem(i, 5, statusItem);
        m_javaTable->setItem(i, 6, new QTableWidgetItem(j.path));
    }
    m_javaTable->resizeColumnsToContents();
    if (m_javaStatusLbl && !m_state->javaService().isScanning()) {
        m_javaStatusLbl->setText(QString("Detected %1 valid Java runtime%2 (%3 total entries).")
                                     .arg(validCount).arg(validCount == 1 ? "" : "s").arg(list.size()));
    }
}

void SettingsPage::openAddLocalAccountDialog() {
    AccountSkinDialog dlg(m_state, nullptr, this);
    dlg.exec();
}

void SettingsPage::openEditLocalAccountDialog(const QString& accountId) {
    const auto* acc = m_state->accountRepository().findById(accountId);
    if (!acc) return;
    if (acc->type != AccountType::Local) {
        QMessageBox::information(this, "Edit Account", "Only local offline accounts can be edited here.");
        return;
    }

    AccountSkinDialog dlg(m_state, acc, this);
    dlg.exec();
}

QWidget* SettingsPage::buildAccountsPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    auto* sec = new SettingsSection(
        "Minecraft Accounts",
        "Manage persistent local offline accounts stored in SQLite. Per-profile account overrides are configured in each Profile Editor.",
        w);

    auto* actionWrap = new QWidget(sec);
    auto* awl = new QVBoxLayout(actionWrap);
    awl->setContentsMargins(0, 0, 0, 0);
    awl->setSpacing(6);

    auto* addRow = new QHBoxLayout();
    addRow->setSpacing(6);
    auto* addMsBtn = new QPushButton("+ Sign in with Microsoft...", actionWrap);
    addMsBtn->setObjectName("PrimaryBtn");
    auto* addLocalBtn = new QPushButton("+ Add Local Account", actionWrap);
    addRow->addWidget(addMsBtn);
    addRow->addWidget(addLocalBtn);
    addRow->addStretch();
    awl->addLayout(addRow);

    auto* mgmtRow = new QHBoxLayout();
    mgmtRow->setSpacing(6);
    auto* switchBtn = new QPushButton("Set Active", actionWrap);
    auto* defaultBtn = new QPushButton("Set Default", actionWrap);
    auto* editBtn = new QPushButton("Edit / Skin...", actionWrap);
    auto* reauthBtn = new QPushButton("Reauthenticate", actionWrap);
    auto* officialSkinBtn = new QPushButton("Upload Official Skin...", actionWrap);
    auto* removeBtn = new QPushButton("Delete", actionWrap);
    removeBtn->setObjectName("DangerBtn");
    mgmtRow->addWidget(switchBtn);
    mgmtRow->addWidget(defaultBtn);
    mgmtRow->addWidget(editBtn);
    mgmtRow->addWidget(reauthBtn);
    mgmtRow->addWidget(officialSkinBtn);
    mgmtRow->addStretch();
    mgmtRow->addWidget(removeBtn);
    awl->addLayout(mgmtRow);

    auto* keyringInfo = new QLabel(
        QStringLiteral("Credential Storage: %1").arg(m_state->secretStore().statusDescription()),
        actionWrap);
    keyringInfo->setObjectName("MutedText");
    keyringInfo->setWordWrap(true);
    awl->addWidget(keyringInfo);
    sec->addFullWidget(actionWrap);

    m_accountsStack = new QStackedWidget(sec);
    m_accountsStack->setMinimumHeight(215);

    m_accountsList = new QListWidget(m_accountsStack);
    m_accountsList->setSpacing(3);
    m_accountsStack->addWidget(m_accountsList);

    auto* emptyAcc = new StatePlaceholderWidget(
        StatePlaceholderWidget::Kind::Empty,
        "No Local Accounts Configured",
        "Create a local offline account for singleplayer and offline-compatible servers. "
        "No fictional accounts are created automatically.",
        "+ Add Local Account",
        m_accountsStack);
    connect(emptyAcc, &StatePlaceholderWidget::actionTriggered, this, &SettingsPage::openAddLocalAccountDialog);
    m_accountsStack->addWidget(emptyAcc);

    sec->addFullWidget(m_accountsStack);

    auto* skinEnableChk = new QCheckBox("Enabled (CustomSkinLoader)", sec);
    skinEnableChk->setChecked(m_state->settings().enableCustomLocalSkins);
    connect(skinEnableChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().enableCustomLocalSkins = v;
        m_state->notifySettingsChanged();
    });
    sec->addRow("Custom Local Skin Rendering",
                "Uses open-source CustomSkinLoader (GPL-3.0-only, offline LocalSkin + multiplayer CustomSkinAPI) in supported Fabric, Forge, and NeoForge profiles.",
                skinEnableChk);

    auto* expVanillaChk = new QCheckBox("Experimental Vanilla Skin Support (Opt-In)", sec);
    expVanillaChk->setChecked(m_state->settings().experimentalVanillaSkins);
    connect(expVanillaChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().experimentalVanillaSkins = v;
        m_state->notifySettingsChanged();
    });
    sec->addRow("Experimental Vanilla Skin Support",
                "Experimental (opt-in): Starts a local loopback-only (127.0.0.1) ephemeral RSA-2048 authlib session service when launching Vanilla profiles "
                "so you see your selected custom skin (Classic/Slim + 3D outer layers) locally in Vanilla singleplayer (verified on MC 1.21.4 & 26.3). "
                "Zero shared JAR edits, zero mod loaders, and zero external skin uploads.",
                expVanillaChk);

    auto* expWarnLbl = new QLabel(
        "Experimental Limitation: Works locally in Vanilla singleplayer without modifying Minecraft JARs. "
        "Standard offline-mode (online-mode=false) Vanilla servers and unmodified Vanilla peers still render default skins. "
        "For reliable mutual multiplayer skin visibility across players without external uploads, use Fabric, Forge, or NeoForge with CustomSkinLoader.",
        sec);
    expWarnLbl->setWordWrap(true);
    expWarnLbl->setStyleSheet(
        "QLabel { background: rgba(245, 158, 11, 0.14); border: 1px solid rgba(245, 158, 11, 0.45); "
        "border-radius: 6px; padding: 6px 10px; font-size: 11px; font-weight: 600; }");
    sec->addFullWidget(expWarnLbl);

    auto* notice = new QLabel(
        "Microsoft accounts use official OAuth 2.0 + PKCE in your system browser and store tokens exclusively in your Linux keyring "
        "(or explicit session-only memory when no keyring is available) — never in SQLite, logs, or backups. "
        "Local offline accounts remain strictly separated from Microsoft authentication.",
        sec);
    notice->setObjectName("MutedText");
    notice->setWordWrap(true);
    sec->addFullWidget(notice);

    auto selectedAccId = [this]() -> QString {
        if (m_accountsList && m_accountsList->currentItem()) {
            return m_accountsList->currentItem()->data(Qt::UserRole).toString();
        }
        return {};
    };

    connect(addMsBtn, &QPushButton::clicked, this, [this]() {
        MicrosoftAuthDialog dlg(m_state, QString(), this);
        dlg.exec();
    });
    connect(addLocalBtn, &QPushButton::clicked, this, &SettingsPage::openAddLocalAccountDialog);
    connect(switchBtn, &QPushButton::clicked, this, [this, selectedAccId]() {
        const QString id = selectedAccId();
        if (!id.isEmpty()) m_state->setActiveAccount(id);
    });
    connect(m_accountsList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        if (!it) return;
        const QString id = it->data(Qt::UserRole).toString();
        if (!id.isEmpty()) {
            // Defer so QListWidget::mouseDoubleClickEvent unwinds before accountsChanged rebuilds/clears m_accountsList (§15)
            QTimer::singleShot(0, this, [this, id]() { m_state->setActiveAccount(id); });
        }
    });
    connect(defaultBtn, &QPushButton::clicked, this, [this, selectedAccId]() {
        const QString id = selectedAccId();
        if (id.isEmpty()) return;
        QString err;
        if (!m_state->setDefaultAccount(id, &err)) {
            QMessageBox::warning(this, "Set Default Failed", err);
        }
    });
    connect(editBtn, &QPushButton::clicked, this, [this, selectedAccId]() {
        const QString id = selectedAccId();
        if (id.isEmpty()) return;
        const auto* acc = m_state->accountRepository().findById(id);
        if (acc && acc->type == AccountType::Microsoft) {
            QMessageBox::information(
                this, "Official Microsoft Account",
                QString("Username: %1\nOfficial UUID: %2\nStatus: %3\nOfficial Skin Model: %4%5\n\n"
                        "Official Microsoft profiles are managed by Mojang. Use 'Upload Official Skin...' "
                        "to update your official Minecraft skin or 'Reauthenticate' to refresh your session.")
                    .arg(acc->username,
                         acc->minecraftUuid.isEmpty() ? "(pending)" : acc->minecraftUuid,
                         microsoftAuthStateName(acc->authState),
                         acc->officialSkinVariant == "slim" ? "Slim (3px)" : "Classic (4px)",
                         acc->officialCapeAlias.isEmpty() ? QString() : QString("\nActive Cape: %1").arg(acc->officialCapeAlias)));
            return;
        }
        openEditLocalAccountDialog(id);
    });
    connect(reauthBtn, &QPushButton::clicked, this, [this, selectedAccId]() {
        const QString id = selectedAccId();
        const auto* acc = m_state->accountRepository().findById(id);
        if (!acc || acc->type != AccountType::Microsoft) {
            QMessageBox::information(this, "Reauthenticate", "Select a Microsoft account to reauthenticate.");
            return;
        }
        MicrosoftAuthDialog dlg(m_state, id, this);
        dlg.exec();
    });
    connect(officialSkinBtn, &QPushButton::clicked, this, [this, selectedAccId]() {
        const QString id = selectedAccId();
        const auto* acc = m_state->accountRepository().findById(id);
        if (!acc || acc->type != AccountType::Microsoft) {
            QMessageBox::information(this, "Official Skin Upload", "Select an authenticated Microsoft account to upload an official Minecraft skin.");
            return;
        }
        const QString pngPath = QFileDialog::getOpenFileName(this, "Select Official Minecraft Skin PNG", QDir::homePath(), "PNG Skin (*.png)");
        if (pngPath.isEmpty()) return;
        QFile f(pngPath);
        if (!f.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(this, "Read Error", "Could not read selected PNG file.");
            return;
        }
        const auto val = LocalSkinService::validateAndNormalizeSkinPngBytes(f.read(LocalSkinService::kMaxSkinFileBytes));
        if (!val.ok) {
            QMessageBox::warning(this, "Invalid Skin PNG", val.errorMessage);
            return;
        }
        const auto modelChoice = QMessageBox::question(
            this, "Select Official Skin Geometry & Confirm Upload",
            QString("Upload '%1' to Mojang's official Minecraft Services API for '%2'?\n\n"
                    "Click Yes for Classic (4px arms) or No for Slim (3px arms), or Cancel to abort.")
                .arg(QFileInfo(pngPath).fileName(), acc->username),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Cancel);
        if (modelChoice == QMessageBox::Cancel) return;
        const SkinModel chosenModel = (modelChoice == QMessageBox::No) ? SkinModel::Slim : SkinModel::Classic;
        QString err;
        if (!m_state->microsoftAuthService().uploadOfficialSkin(id, val.normalizedPng64x64, chosenModel, &err)) {
            QMessageBox::warning(this, "Official Skin Upload Failed", err);
        } else {
            QMessageBox::information(this, "Official Skin Upload Started",
                                     "Uploading your official skin to Minecraft Services. Your profile metadata will update once complete.");
        }
    });
    connect(removeBtn, &QPushButton::clicked, this, [this, selectedAccId]() {
        const QString id = selectedAccId();
        if (id.isEmpty()) return;
        const auto* acc = m_state->accountRepository().findById(id);
        if (!acc) return;

        const QStringList refProfiles = m_state->profileRepository().profileNamesReferencingAccount(id);
        QString prompt = (acc->type == AccountType::Microsoft)
                             ? QString("Sign out and remove Microsoft account '%1' (and clear all stored session tokens)?").arg(acc->username)
                             : QString("Delete local account '%1' from hikoLauncher?").arg(acc->username);
        if (!refProfiles.isEmpty()) {
            prompt += QString("\n\nThis account is set as a per-profile override on %1 profile(s): %2.\n"
                              "Those profiles will safely revert to using the Global Active Account.")
                          .arg(refProfiles.size()).arg(refProfiles.join(", "));
        }
        if (QMessageBox::question(this, "Remove Account", prompt) == QMessageBox::Yes) {
            QString err;
            if (!m_state->removeAccount(id, &err)) {
                QMessageBox::warning(this, "Remove Account Failed", err);
            }
        }
    });

    lay->addWidget(sec);
    lay->addStretch();
    rebuildAccountsList();
    return w;
}

void SettingsPage::rebuildAccountsList() {
    if (!m_accountsList || !m_accountsStack) return;
    m_accountsList->clear();

    if (m_state->accounts().isEmpty()) {
        m_accountsStack->setCurrentIndex(1);
        return;
    }
    m_accountsStack->setCurrentIndex(0);

    for (const auto& a : m_state->accounts()) {
        auto* item = new QListWidgetItem(m_accountsList);
        item->setData(Qt::UserRole, a.id);

        auto* row = new QWidget(m_accountsList);
        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(8, 6, 8, 6);
        hl->setSpacing(10);

        auto* av = new QLabel(row);
        const QString mcVerHint = m_state->selectedTarget() ? m_state->selectedTarget()->mcVersion : QString();
        const auto effSkin = m_state->localSkinService().resolveEffectiveSkin(a, mcVerHint);
        QPixmap avPm = effSkin.hasTextureFile ? SkinPreviewWidget::extractSkinHeadAvatar(effSkin.pngFilePath, 32) : QPixmap();
        if (avPm.isNull()) {
            avPm = IconFactory::avatarPixmap(a.username, a.avatarColor, a.type == AccountType::Microsoft, 32);
        }
        av->setPixmap(avPm);
        hl->addWidget(av);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(1);
        auto* nLbl = new QLabel(a.username, row);
        nLbl->setStyleSheet("font-weight: 700;");
        const QString createdShort = a.createdAt.left(10);
        const QString skinTag = effSkin.displayLabel;
        auto* sLbl = new QLabel(QString("%1 • %2%3")
                                    .arg(skinTag, a.statusText,
                                         createdShort.isEmpty() ? "" : (" • Created " + createdShort)),
                                row);
        sLbl->setObjectName("MutedText");
        mid->addWidget(nLbl);
        mid->addWidget(sLbl);
        hl->addLayout(mid, 1);

        if (a.id == m_state->activeAccountId()) hl->addWidget(new Badge("Active", BadgeTone::Green, row));
        if (a.isDefault) hl->addWidget(new Badge("Default", BadgeTone::Pink, row));
        if (a.type == AccountType::Microsoft) {
            const BadgeTone stTone =
                (a.authState == MicrosoftAccountAuthState::Authenticated) ? BadgeTone::Green :
                (a.authState == MicrosoftAccountAuthState::SessionOnly)   ? BadgeTone::Info :
                                                                            BadgeTone::Warning;
            hl->addWidget(new Badge(microsoftAuthStateName(a.authState), stTone, row));
            if (!a.officialCapeAlias.isEmpty()) {
                hl->addWidget(new Badge(QStringLiteral("Cape: ") + a.officialCapeAlias, BadgeTone::Neutral, row));
            }
        }
        hl->addWidget(new Badge(a.type == AccountType::Local ? "Local Offline" : "Microsoft",
                                a.type == AccountType::Local ? BadgeTone::Neutral : BadgeTone::Info, row));

        item->setSizeHint(QSize(0, 52));
        m_accountsList->addItem(item);
        m_accountsList->setItemWidget(item, row);
        if (a.id == m_state->activeAccountId()) m_accountsList->setCurrentItem(item);
    }
}

QWidget* SettingsPage::buildLanguagePage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    auto* sec = new SettingsSection("Language & Localization", "Display language and regional formatting for hikoLauncher.", w);
    auto* lang = new QComboBox(sec);
    lang->addItem("English (US)");
    lang->setCurrentIndex(0);
    sec->addRow("Interface Language", "English (US) is currently supported.", lang);

    auto* fmt = new QComboBox(sec);
    fmt->addItems({"24-hour clock (System default)", "12-hour clock (AM/PM)"});
    sec->addRow("Date & Time Format", "Used in logs, backups, and last-played timestamps.", fmt);

    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildContentSourcesPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    auto* sec = new SettingsSection(
        "Content Sources & Providers",
        "Modrinth is the primary online catalog. GitHub, GitLab, direct HTTPS URLs, and local files are available for explicit import.",
        w);

    auto* bar = new QWidget(sec);
    auto* bl = new QHBoxLayout(bar);
    bl->setContentsMargins(0, 0, 0, 0);
    auto* toggleBtn = new QPushButton("Enable / Disable Selected", bar);
    auto* upBtn = new QPushButton("Priority ↑", bar);
    auto* downBtn = new QPushButton("Priority ↓", bar);
    auto* testBtn = new QPushButton("Test Connection", bar);
    testBtn->setObjectName("PrimaryBtn");
    auto* clearCacheBtn = new QPushButton("Clear Provider Cache", bar);
    auto* resetBtn = new QPushButton("Reset Defaults", bar);
    bl->addWidget(toggleBtn); bl->addWidget(upBtn); bl->addWidget(downBtn);
    bl->addWidget(testBtn); bl->addWidget(clearCacheBtn); bl->addStretch(); bl->addWidget(resetBtn);
    sec->addFullWidget(bar);

    m_providersTable = new QTableWidget(0, 5, sec);
    m_providersTable->setMinimumHeight(290);
    m_providersTable->verticalHeader()->setVisible(false);
    m_providersTable->setHorizontalHeaderLabels({"#", "Provider", "State", "Supported Content Types", "Connection Status / Notes"});
    m_providersTable->horizontalHeader()->setStretchLastSection(true);
    m_providersTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_providersTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    sec->addFullWidget(m_providersTable);

    auto* testStatusLbl = new QLabel(sec);
    testStatusLbl->setObjectName("MutedText");
    testStatusLbl->setWordWrap(true);
    auto updateCacheInfo = [this, testStatusLbl]() {
        const qint64 apiBytes = m_state->contentBrowserManager().cache().totalCachedBytes();
        const int apiCount = m_state->contentBrowserManager().cache().totalEntryCount();
        const qint64 mediaBytes = m_state->remoteMediaCache().totalCacheBytes();
        testStatusLbl->setText(
            QString("Provider cache: %1 API entries (%2 KB) · Media thumbnails/gallery: %3 KB")
                .arg(apiCount)
                .arg(apiBytes / 1024)
                .arg(mediaBytes / 1024));
    };
    updateCacheInfo();
    sec->addFullWidget(testStatusLbl);

    auto* chanCombo = new QComboBox(sec);
    const ReleaseChannelMask chRel = ReleaseChannelFlag::Release;
    const ReleaseChannelMask chRelBeta = ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta;
    const ReleaseChannelMask chAll = ReleaseChannelFlag::Release | ReleaseChannelFlag::Beta | ReleaseChannelFlag::Alpha;
    chanCombo->addItem("Release Only (Recommended)", static_cast<int>(chRel.toInt()));
    chanCombo->addItem("Release + Beta", static_cast<int>(chRelBeta.toInt()));
    chanCombo->addItem("Release + Beta + Alpha", static_cast<int>(chAll.toInt()));
    const int curChanIdx = chanCombo->findData(static_cast<int>(m_state->contentUpdateService().defaultAllowedChannels().toInt()));
    if (curChanIdx >= 0) chanCombo->setCurrentIndex(curChanIdx);
    connect(chanCombo, &QComboBox::currentIndexChanged, this, [this, chanCombo](int idx) {
        if (idx < 0) return;
        const auto mask = ReleaseChannelMask::fromInt(chanCombo->itemData(idx).toInt());
        m_state->contentUpdateService().setDefaultAllowedChannels(mask);
        emit m_state->toastRequested("Release Channel Preference Saved",
                                     QString("Default content update channel set to %1.").arg(chanCombo->currentText()));
    });
    sec->addRow("Default Update Release Channels",
                "Controls which release channels are eligible for automatic dependency resolution and content updates (can be overridden per item).",
                chanCombo);

    lay->addWidget(sec);
    lay->addStretch();

    connect(toggleBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_providersTable->currentRow();
        const auto descs = m_state->providerRegistry().allProviderDescriptors();
        if (r < 0 || r >= descs.size()) return;
        const auto& d = descs[r];
        if (d.state == ProviderRuntimeState::NotImplemented) {
            QMessageBox::information(this, d.displayName, d.notes);
            return;
        }
        m_state->providerRegistry().setProviderEnabled(d.id, !d.userEnabled);
        rebuildProvidersTable();
        m_providersTable->selectRow(r);
    });
    connect(upBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_providersTable->currentRow();
        const auto descs = m_state->providerRegistry().allProviderDescriptors();
        if (r > 0 && r < descs.size()) {
            m_state->providerRegistry().swapProviderPriorities(descs[r].id, descs[r - 1].id);
            rebuildProvidersTable();
            m_providersTable->selectRow(r - 1);
        }
    });
    connect(downBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_providersTable->currentRow();
        const auto descs = m_state->providerRegistry().allProviderDescriptors();
        if (r >= 0 && r + 1 < descs.size()) {
            m_state->providerRegistry().swapProviderPriorities(descs[r].id, descs[r + 1].id);
            rebuildProvidersTable();
            m_providersTable->selectRow(r + 1);
        }
    });
    connect(testBtn, &QPushButton::clicked, this, [this, testStatusLbl]() {
        const int r = m_providersTable->currentRow();
        const auto descs = m_state->providerRegistry().allProviderDescriptors();
        if (r < 0 || r >= descs.size()) return;
        const auto& d = descs[r];
        testStatusLbl->setText(QString("Testing connection to %1...").arg(d.displayName));
        m_state->contentBrowserManager().testProviderConnection(d.id);
    });
    connect(&m_state->contentBrowserManager(), &ContentBrowserManager::connectionTestFinished, this,
            [this, testStatusLbl](const ProviderConnectionTestResult& res) {
                testStatusLbl->setText(QString("%1 test %2: %3")
                                           .arg(providerDisplayName(res.providerId),
                                                res.ok ? "succeeded" : "failed",
                                                res.message));
                rebuildProvidersTable();
            });
    connect(clearCacheBtn, &QPushButton::clicked, this, [this, updateCacheInfo]() {
        m_state->contentBrowserManager().clearAllCaches();
        updateCacheInfo();
        emit m_state->toastRequested("Provider Cache Cleared", "Cleared cached API responses and downloaded thumbnails.");
    });
    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        m_state->providerRegistry().resetToDefaults();
        rebuildProvidersTable();
    });

    connect(m_state, &AppState::providersChanged, this, &SettingsPage::rebuildProvidersTable);

    rebuildProvidersTable();
    return w;
}

void SettingsPage::rebuildProvidersTable() {
    if (!m_providersTable) return;
    const int prevRow = m_providersTable->currentRow();
    const auto list = m_state->providerRegistry().allProviderDescriptors();
    m_providersTable->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const auto& d = list[i];
        m_providersTable->setItem(i, 0, new QTableWidgetItem(QString::number(d.priority)));
        m_providersTable->setItem(i, 1, new QTableWidgetItem(d.displayName));
        m_providersTable->setItem(i, 2, new QTableWidgetItem(providerRuntimeStateName(d.state)));
        m_providersTable->setItem(i, 3, new QTableWidgetItem(d.supportedTypesText));
        const QString statusCol = d.statusMessage.isEmpty() ? d.notes : d.statusMessage;
        m_providersTable->setItem(i, 4, new QTableWidgetItem(statusCol));
    }
    m_providersTable->resizeColumnsToContents();
    m_providersTable->setColumnWidth(0, 38);
    m_providersTable->setColumnWidth(1, 130);
    m_providersTable->setColumnWidth(2, 152);
    m_providersTable->setColumnWidth(3, 215);
    if (prevRow >= 0 && prevRow < list.size()) m_providersTable->selectRow(prevRow);
}

QWidget* SettingsPage::buildDownloadsPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    auto* sec = new SettingsSection("Downloads & Cache", "Balanced concurrency defaults to keep weak computers responsive.", w);

    auto* conc = new QSpinBox(sec); conc->setRange(1, 12); conc->setValue(m_state->settings().maxConcurrentDownloads);
    connect(conc, &QSpinBox::valueChanged, this, [this](int v) {
        m_state->settings().maxConcurrentDownloads = v; m_state->notifySettingsChanged();
    });
    sec->addRow("Maximum Concurrent Downloads", "Recommended: 3–4 on modest CPUs/disks.", conc);

    auto* retries = new QSpinBox(sec); retries->setRange(0, 10); retries->setValue(m_state->settings().retryCount);
    sec->addRow("Automatic Retry Attempts", "Number of retries on transient network failure.", retries);

    auto* dlDirWrap = new QWidget(sec);
    auto* dlDirLay = new QHBoxLayout(dlDirWrap);
    dlDirLay->setContentsMargins(0, 0, 0, 0);
    dlDirLay->setSpacing(6);
    auto* dlDir = new QLineEdit(m_state->dataPaths().cacheDir(), dlDirWrap); dlDir->setReadOnly(true); dlDir->setMinimumWidth(260);
    auto* openCacheBtn = new QPushButton("Open Folder", dlDirWrap);
    connect(openCacheBtn, &QPushButton::clicked, this, [this]() {
        const auto res = DirectoryOpener::openDirectory(m_state->dataPaths().cacheDir(), true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
    });
    dlDirLay->addWidget(dlDir, 1);
    dlDirLay->addWidget(openCacheBtn);
    sec->addRow("Download & Cache Directory", "Isolated inside the hikoLauncher dev data folder.", dlDirWrap);

    auto* cacheSpin = new QSpinBox(sec); cacheSpin->setRange(128, 8192); cacheSpin->setValue(m_state->settings().cacheLimitMb); cacheSpin->setSuffix(" MB");
    sec->addRow("Metadata & Icon Cache Limit", "Used for offline-first browsing.", cacheSpin);

    auto* openDlBtn = new QPushButton("Open Downloads Manager...", sec);
    openDlBtn->setObjectName("PinkBtn");
    connect(openDlBtn, &QPushButton::clicked, this, &SettingsPage::openDownloadsRequested);
    sec->addRow("Download Queue", "Inspect active, paused, completed, and failed tasks.", openDlBtn);

    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildLocalServersPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    auto* sec = new SettingsSection("Local Server Hosting & Resource Protection", "Protects your computer from overload when hosting multiple servers.", w);

    auto* polCombo = new QComboBox(sec);
    polCombo->addItems({"Automatic (Evaluate available RAM & CPU)", "Maximum 1 Running Server", "Maximum 2 Running Servers", "Unlimited (Advanced)"});
    polCombo->setCurrentIndex(static_cast<int>(m_state->settings().serverResourcePolicy));
    connect(polCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_state->settings().serverResourcePolicy = static_cast<ResourcePolicy>(i);
        m_state->notifySettingsChanged();
    });
    sec->addRow("Multi-Server Resource Policy", "Refuses starting additional servers when memory headroom is insufficient.", polCombo);

    auto* portSpin = new QSpinBox(sec); portSpin->setRange(1024, 65535); portSpin->setValue(m_state->settings().defaultServerPort);
    sec->addRow("Default Server Port", "Base port used by the Server Creation Wizard.", portSpin);

    auto* ramSpin = new QSpinBox(sec); ramSpin->setRange(1024, 12288); ramSpin->setSingleStep(512); ramSpin->setValue(m_state->settings().defaultServerRamMb); ramSpin->setSuffix(" MB");
    sec->addRow("Default Server RAM", "Default heap size for newly created servers.", ramSpin);

    auto* srvDirWrap = new QWidget(sec);
    auto* srvDirLay = new QHBoxLayout(srvDirWrap);
    srvDirLay->setContentsMargins(0, 0, 0, 0);
    srvDirLay->setSpacing(6);
    auto* srvDir = new QLineEdit(m_state->dataPaths().serversDir(), srvDirWrap); srvDir->setReadOnly(true); srvDir->setMinimumWidth(260);
    auto* openSrvDirBtn = new QPushButton("Open Folder", srvDirWrap);
    connect(openSrvDirBtn, &QPushButton::clicked, this, [this]() {
        const auto res = DirectoryOpener::openDirectory(m_state->dataPaths().serversDir(), true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
    });
    srvDirLay->addWidget(srvDir, 1);
    srvDirLay->addWidget(openSrvDirBtn);
    sec->addRow("Local Servers Directory", "Each local server receives its own isolated folder and mod set.", srvDirWrap);

    lay->addWidget(sec);

    auto* bgSec = new SettingsSection(
        "Persistent Background Hosting (Milestone 4.2)",
        "Run dedicated servers inside the lightweight headless hikoServerSupervisor daemon so they stay online even after completely exiting hikoLauncher.",
        w);

    auto* bgEnChk = new QCheckBox("Enable persistent background hosting via hikoServerSupervisor", bgSec);
    bgEnChk->setChecked(m_state->settings().backgroundHosting.enabled);
    connect(bgEnChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().backgroundHosting.enabled = v;
        m_state->notifySettingsChanged();
    });
    bgSec->addRow("Background Supervisor", "Runs servers in a same-user authenticated headless C++ supervisor process (no root required).", bgEnChk);

    auto* exitPolCombo = new QComboBox(bgSec);
    exitPolCombo->addItem("Ask every time (Recommended)", static_cast<int>(BackgroundHostingExitPolicy::AskEveryTime));
    exitPolCombo->addItem("Keep servers running and exit launcher GUI", static_cast<int>(BackgroundHostingExitPolicy::KeepServersRunning));
    exitPolCombo->addItem("Stop servers gracefully before exiting", static_cast<int>(BackgroundHostingExitPolicy::StopServersGracefully));
    exitPolCombo->setCurrentIndex(static_cast<int>(m_state->settings().backgroundHosting.exitPolicy));
    connect(exitPolCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_state->settings().backgroundHosting.exitPolicy = static_cast<BackgroundHostingExitPolicy>(idx);
        m_state->notifySettingsChanged();
    });
    bgSec->addRow("When Exiting with Running Servers", "Choose default behavior when quitting the hikoLauncher GUI completely.", exitPolCombo);

    auto* onDemandChk = new QCheckBox("Start supervisor automatically when starting a dedicated server", bgSec);
    onDemandChk->setChecked(m_state->settings().backgroundHosting.startSupervisorOnDemand);
    connect(onDemandChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().backgroundHosting.startSupervisorOnDemand = v;
        m_state->notifySettingsChanged();
    });
    bgSec->addRow("On-Demand Startup", "Starts hikoServerSupervisor only when needed (never enables OS autostart or systemd lingering silently).", onDemandChk);

    auto* idleStopChk = new QCheckBox("Stop unused supervisor automatically when no servers remain", bgSec);
    idleStopChk->setChecked(m_state->settings().backgroundHosting.stopUnusedSupervisorWhenIdle);
    connect(idleStopChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().backgroundHosting.stopUnusedSupervisorWhenIdle = v;
        m_state->notifySettingsChanged();
    });
    bgSec->addRow("Idle Cleanup", "Exits the background supervisor cleanly once 0 servers and 0 launcher windows remain.", idleStopChk);

    auto* supStatusLbl = new QLabel(bgSec);
    supStatusLbl->setWordWrap(true);
    supStatusLbl->setObjectName("SecondaryText");
    auto updateSupStatus = [this, supStatusLbl]() {
        const bool supUp = m_state->serverSupervisorClient().isConnected();
        supStatusLbl->setText(
            supUp ? QString("Connected • PID %1 (%2 active server(s))")
                        .arg(m_state->serverSupervisorClient().supervisorPid())
                        .arg(m_state->serverProcessManager().backgroundHostedServerCount())
                  : QStringLiteral("Idle — Not currently running (starts on demand when launching a server)"));
    };
    updateSupStatus();
    connect(m_state, &AppState::serversChanged, supStatusLbl, updateSupStatus);
    bgSec->addRow("Supervisor Status",
                  "Scope: closing the launcher window or exiting the GUI keeps servers alive; logging out of your Linux session or rebooting stops user-session processes.",
                  supStatusLbl);

    lay->addWidget(bgSec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildNetworkPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    auto* sec = new SettingsSection(
        "General Networking & LAN",
        "ZeroTier is strictly optional — Localhost (127.0.0.1) and LAN remain fully usable without ZeroTier.",
        w);

    auto* offlineChk = new QCheckBox("Work Offline (use cached Minecraft version && mod metadata without network requests)", sec);
    offlineChk->setChecked(m_state->isOfflineMode());
    connect(offlineChk, &QCheckBox::toggled, this, [this](bool off) {
        m_state->setOfflineMode(off);
    });
    sec->addRow("Offline Mode", "Disables remote metadata fetches and uses the local SQLite/JSON cache.", offlineChk);

    auto* lanChk = new QCheckBox("Enable LAN address discovery (" + ZeroTierService::detectPrimaryLanIp() + ")", sec);
    lanChk->setChecked(m_state->settings().lanDiscoveryEnabled);
    connect(lanChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().lanDiscoveryEnabled = v;
        m_state->notifySettingsChanged();
    });
    sec->addRow("LAN Hosting", "Detects real local network interface IPs via Qt QNetworkInterface (no automatic 0.0.0.0 exposure).", lanChk);
    lay->addWidget(sec);

    // ================= REAL ZEROTIER INTEGRATION SECTION (§§16-19) =================
    auto* ztSec = new SettingsSection(
        "ZeroTier Private Virtual Networking (Milestone 4.2)",
        "Inspect installed ZeroTier status, joined networks, and assigned managed IPs without weakening ZeroTier permissions or modifying existing memberships.",
        w);

    auto* ztStatusLbl = new QLabel(ztSec);
    ztStatusLbl->setWordWrap(true);
    ztStatusLbl->setStyleSheet("font-weight: 600;");
    auto* ztGuidLbl = new QLabel(ztSec);
    ztGuidLbl->setWordWrap(true);
    ztGuidLbl->setObjectName("SecondaryText");

    auto* ztHdrBar = new QWidget(ztSec);
    auto* zhl = new QHBoxLayout(ztHdrBar);
    zhl->setContentsMargins(0, 0, 0, 0);
    zhl->setSpacing(6);
    auto* ztRefreshBtn = new QPushButton("Refresh Status", ztHdrBar);
    auto* ztCopyNodeBtn = new QPushButton("Copy Node ID", ztHdrBar);
    auto* ztCentralBtn = new QPushButton("Open ZeroTier Central", ztHdrBar);
    zhl->addWidget(ztRefreshBtn);
    zhl->addWidget(ztCopyNodeBtn);
    zhl->addWidget(ztCentralBtn);
    zhl->addStretch();

    ztSec->addRow("Service & Node Status", "Non-destructive read-only detection of zerotier-one & local zt* interfaces.", ztStatusLbl);
    ztSec->addRow("Permissions & Guidance", "hikoLauncher never reads authtoken.secret or runs sudo automatically.", ztGuidLbl);
    ztSec->addRow("ZeroTier Actions", "Manage authorization and create private networks on official ZeroTier Central.", ztHdrBar);

    auto* ztTable = new QTableWidget(0, 4, ztSec);
    ztTable->setHorizontalHeaderLabels({"Network ID", "Name / Interface", "Status", "Assigned Managed IPs"});
    ztTable->verticalHeader()->setVisible(false);
    ztTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    ztTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    ztTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    ztTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    ztTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    ztTable->setSelectionMode(QAbstractItemView::SingleSelection);
    ztTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ztTable->setMinimumHeight(96);
    ztTable->setMaximumHeight(130);
    ztSec->addFullWidget(ztTable);

    auto* ztNetBtns = new QWidget(ztSec);
    auto* znb = new QHBoxLayout(ztNetBtns);
    znb->setContentsMargins(0, 0, 0, 0);
    znb->setSpacing(6);
    auto* ztJoinBtn = new QPushButton("Join Network...", ztNetBtns);
    ztJoinBtn->setObjectName("PrimaryBtn");
    auto* ztCopyNwidBtn = new QPushButton("Copy Network ID", ztNetBtns);
    auto* ztCopyIpBtn = new QPushButton("Copy Assigned IP", ztNetBtns);
    auto* ztLeaveBtn = new QPushButton("Leave Selected...", ztNetBtns);
    ztLeaveBtn->setObjectName("DangerBtn");
    znb->addWidget(ztJoinBtn);
    znb->addWidget(ztCopyNwidBtn);
    znb->addWidget(ztCopyIpBtn);
    znb->addStretch();
    znb->addWidget(ztLeaveBtn);
    ztSec->addFullWidget(ztNetBtns);

    auto currentNodeId = std::make_shared<QString>();
    auto cliPermDenied = std::make_shared<bool>(false);

    auto refreshZeroTierUi = [this, ztStatusLbl, ztGuidLbl, ztTable, ztCopyNodeBtn, ztJoinBtn, currentNodeId, cliPermDenied]() {
        const auto st = m_state->zeroTierService().inspectSystemStatus(true);
        *currentNodeId = st.nodeId;
        *cliPermDenied = st.cliPermissionDenied;

        QString hdr = zeroTierAvailabilityName(st.availability);
        if (!st.nodeId.isEmpty()) hdr += QString("  •  Node ID: %1").arg(st.nodeId);
        if (!st.version.isEmpty()) hdr += QString("  •  v%1").arg(st.version);
        ztStatusLbl->setText(hdr + "\n" + st.statusMessage);
        ztGuidLbl->setText(st.permissionGuidance.isEmpty()
                               ? QStringLiteral("ZeroTier CLI access is ready. Local networks and assigned IPs are shown below.")
                               : st.permissionGuidance);
        ztCopyNodeBtn->setEnabled(!st.nodeId.isEmpty());
        ztJoinBtn->setEnabled(st.cliInstalled && st.serviceRunning);

        ztTable->setRowCount(0);
        for (const auto& n : st.networks) {
            const int row = ztTable->rowCount();
            ztTable->insertRow(row);
            auto* c0 = new QTableWidgetItem(n.networkId.isEmpty() ? QStringLiteral("(CLI elevation needed)") : n.networkId);
            c0->setData(Qt::UserRole, n.networkId);
            c0->setData(Qt::UserRole + 1, n.primaryIp());
            QString nameIface = n.name;
            if (!n.interfaceName.isEmpty() && !nameIface.contains(n.interfaceName)) {
                nameIface += nameIface.isEmpty() ? n.interfaceName : QString(" (%1)").arg(n.interfaceName);
            }
            QStringList ips = n.assignedIpv4;
            for (const QString& v6 : n.assignedIpv6) ips << v6;
            ztTable->setItem(row, 0, c0);
            ztTable->setItem(row, 1, new QTableWidgetItem(nameIface.isEmpty() ? QStringLiteral("—") : nameIface));
            ztTable->setItem(row, 2, new QTableWidgetItem(zeroTierNetworkAuthStateName(n.authState)));
            ztTable->setItem(row, 3, new QTableWidgetItem(ips.isEmpty() ? QStringLiteral("No managed IP assigned") : ips.join(", ")));
        }
    };

    connect(ztRefreshBtn, &QPushButton::clicked, this, refreshZeroTierUi);
    connect(ztCopyNodeBtn, &QPushButton::clicked, this, [this, currentNodeId]() {
        if (!currentNodeId->isEmpty()) {
            QApplication::clipboard()->setText(*currentNodeId);
            emit m_state->toastRequested("ZeroTier Node ID Copied", *currentNodeId);
        }
    });
    connect(ztCentralBtn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QString::fromLatin1(ZeroTierService::kZeroTierCentralUrl)));
    });
    connect(ztCopyNwidBtn, &QPushButton::clicked, this, [this, ztTable]() {
        const int r = ztTable->currentRow();
        if (r < 0) return;
        const QString nwid = ztTable->item(r, 0)->data(Qt::UserRole).toString();
        if (nwid.isEmpty()) {
            QMessageBox::information(this, "Network ID Unavailable",
                                     "Network ID requires elevated zerotier-cli access on this system.");
            return;
        }
        QApplication::clipboard()->setText(nwid);
        emit m_state->toastRequested("Network ID Copied", nwid);
    });
    connect(ztCopyIpBtn, &QPushButton::clicked, this, [this, ztTable]() {
        const int r = ztTable->currentRow();
        if (r < 0) return;
        const QString ip = ztTable->item(r, 0)->data(Qt::UserRole + 1).toString();
        if (ip.isEmpty()) {
            QMessageBox::information(this, "No Assigned IP", "Selected ZeroTier network has no assigned managed IP yet.");
            return;
        }
        QApplication::clipboard()->setText(ip);
        emit m_state->toastRequested("ZeroTier IP Copied", ip);
    });
    connect(ztJoinBtn, &QPushButton::clicked, this, [this, cliPermDenied, refreshZeroTierUi]() {
        bool ok = false;
        const QString nwid = QInputDialog::getText(
            this, "Join ZeroTier Network",
            "Enter the 16-character hexadecimal ZeroTier Network ID:\n"
            "(Joining a private network still requires member authorization in ZeroTier Central.)",
            QLineEdit::Normal, QString(), &ok).trimmed().toLower();
        if (!ok || nwid.isEmpty()) return;
        if (!ZeroTierService::isValidNetworkId(nwid)) {
            QMessageBox::warning(this, "Invalid Network ID", "ZeroTier Network IDs must be exactly 16 hexadecimal characters.");
            return;
        }
        bool usePkexec = false;
        if (*cliPermDenied) {
            const auto ans = QMessageBox::question(
                this, "Privileged Authorization Required",
                QString("ZeroTier CLI requires root authorization to join networks.\n\n"
                        "Exact command to run via pkexec:\n  zerotier-cli join %1\n\n"
                        "Proceed with pkexec authorization? (Choose No to run manually in your terminal.)")
                    .arg(nwid),
                QMessageBox::Yes | QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
            usePkexec = true;
        }
        const auto res = ZeroTierService::joinNetwork(nwid, usePkexec);
        if (res.ok) {
            QMessageBox::information(this, "ZeroTier Join Requested", res.message);
            refreshZeroTierUi();
        } else {
            QMessageBox::warning(this, "ZeroTier Join Failed",
                                 res.message + "\n\nManual command: " + res.manualCommand);
        }
    });
    connect(ztLeaveBtn, &QPushButton::clicked, this, [this, ztTable, cliPermDenied, refreshZeroTierUi]() {
        const int r = ztTable->currentRow();
        if (r < 0) return;
        const QString nwid = ztTable->item(r, 0)->data(Qt::UserRole).toString();
        if (!ZeroTierService::isValidNetworkId(nwid)) {
            QMessageBox::information(this, "Network ID Required",
                                     "Cannot leave a network whose 16-char Network ID is not accessible without CLI elevation.");
            return;
        }
        if (QMessageBox::question(
                this, "Confirm Leave ZeroTier Network",
                QString("Are you sure you want to leave ZeroTier network '%1'?\n"
                        "Any active connections using this ZeroTier network will disconnect.")
                    .arg(nwid),
                QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
        const auto res = ZeroTierService::leaveNetwork(nwid, *cliPermDenied);
        if (res.ok) {
            QMessageBox::information(this, "Left ZeroTier Network", res.message);
            refreshZeroTierUi();
        } else {
            QMessageBox::warning(this, "Leave Failed", res.message + "\n\nManual command: " + res.manualCommand);
        }
    });

    refreshZeroTierUi();
    lay->addWidget(ztSec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildBackupsPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    auto* sec = new SettingsSection(
        "Backup & Recovery Configuration",
        "Create verified, portable .hikobackup.zip archives (excludes shared Minecraft binaries, credentials & API keys). Supports external drives.",
        w);

    auto* bkDirWrap = new QWidget(sec);
    auto* bkDirLay = new QHBoxLayout(bkDirWrap);
    bkDirLay->setContentsMargins(0, 0, 0, 0);
    bkDirLay->setSpacing(6);
    auto* dirEdit = new QLineEdit(m_state->backupService().effectiveDestinationDir(), bkDirWrap);
    dirEdit->setReadOnly(true);
    dirEdit->setMinimumWidth(240);
    auto* browseBkDirBtn = new QPushButton("Browse...", bkDirWrap);
    auto* openBkDirBtn = new QPushButton("Open", bkDirWrap);
    bkDirLay->addWidget(dirEdit, 1);
    bkDirLay->addWidget(browseBkDirBtn);
    bkDirLay->addWidget(openBkDirBtn);
    sec->addRow("Backup Destination", "Default isolated backups folder or an external HDD/directory.", bkDirWrap);

    auto* storageLbl = new QLabel(sec);
    storageLbl->setObjectName("SecondaryText");
    storageLbl->setWordWrap(true);
    sec->addRow("Backup Storage Usage", "Live archive storage usage and available free space on destination drive.", storageLbl);

    auto* autoBkChk = new QCheckBox("Enable scheduled automatic backups (opt-in; runs while hikoLauncher is open)", sec);
    autoBkChk->setChecked(m_state->settings().backups.autoBackupEnabled);
    connect(autoBkChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().backups.autoBackupEnabled = v;
        m_state->notifySettingsChanged();
    });
    sec->addRow("Scheduled Backups", "Note: scheduled GUI backups pause when GUI exits; manual live-server backups remain available anytime.", autoBkChk);

    auto* freqCombo = new QComboBox(sec);
    freqCombo->addItem("Every 6 hours", 6);
    freqCombo->addItem("Every 12 hours", 12);
    freqCombo->addItem("Daily (24 hours)", 24);
    freqCombo->addItem("Weekly (7 days)", 168);
    const int fIdx = freqCombo->findData(m_state->settings().backups.frequencyHours);
    freqCombo->setCurrentIndex(fIdx >= 0 ? fIdx : 2);
    connect(freqCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, freqCombo](int) {
        m_state->settings().backups.frequencyHours = freqCombo->currentData().toInt();
        m_state->notifySettingsChanged();
    });
    sec->addRow("Schedule Frequency", "Interval between automatic backups when enabled.", freqCombo);

    auto* retRow = new QWidget(sec);
    auto* retLay = new QHBoxLayout(retRow);
    retLay->setContentsMargins(0, 0, 0, 0);
    retLay->setSpacing(10);
    auto* retSpin = new QSpinBox(retRow);
    retSpin->setRange(1, 100);
    retSpin->setValue(m_state->settings().backups.retentionCount);
    retSpin->setSuffix(" per target");
    auto* maxMbSpin = new QSpinBox(retRow);
    maxMbSpin->setRange(128, 524288);
    maxMbSpin->setSingleStep(256);
    maxMbSpin->setValue(m_state->settings().backups.maxStorageMb);
    maxMbSpin->setSuffix(" MiB cap");
    connect(retSpin, &QSpinBox::valueChanged, this, [this](int v) {
        m_state->settings().backups.retentionCount = v;
        m_state->settings().backupRetentionCount = v;
        m_state->notifySettingsChanged();
    });
    connect(maxMbSpin, &QSpinBox::valueChanged, this, [this](int v) {
        m_state->settings().backups.maxStorageMb = v;
        m_state->notifySettingsChanged();
    });
    retLay->addWidget(retSpin);
    retLay->addWidget(maxMbSpin);
    retLay->addStretch();
    sec->addRow("Retention & Storage Cap", "Prunes oldest archives only after new backup verifies intact.", retRow);

    auto* trigBox = new QWidget(sec);
    auto* trigLay = new QHBoxLayout(trigBox);
    trigLay->setContentsMargins(0, 0, 0, 0);
    trigLay->setSpacing(12);
    auto* trigUpd = new QCheckBox("Before mod/pack updates", trigBox);
    trigUpd->setChecked(m_state->settings().backups.backupBeforeContentUpdates);
    auto* trigWorld = new QCheckBox("Before replacing worlds", trigBox);
    trigWorld->setChecked(m_state->settings().backups.backupBeforeWorldReplace);
    auto* trigDb = new QCheckBox("Before DB migrations", trigBox);
    trigDb->setChecked(m_state->settings().backups.backupBeforeDbMigration);
    connect(trigUpd, &QCheckBox::toggled, this, [this](bool v) { m_state->settings().backups.backupBeforeContentUpdates = v; m_state->notifySettingsChanged(); });
    connect(trigWorld, &QCheckBox::toggled, this, [this](bool v) { m_state->settings().backups.backupBeforeWorldReplace = v; m_state->notifySettingsChanged(); });
    connect(trigDb, &QCheckBox::toggled, this, [this](bool v) { m_state->settings().backups.backupBeforeDbMigration = v; m_state->notifySettingsChanged(); });
    trigLay->addWidget(trigUpd);
    trigLay->addWidget(trigWorld);
    trigLay->addWidget(trigDb);
    trigLay->addStretch();
    sec->addRow("Automatic Safety Snapshots", "Protect against risky updates, world replacements, or schema upgrades.", trigBox);

    lay->addWidget(sec);

    auto* mgrSec = new SettingsSection(
        "Create, Verify & Restore Backups",
        "Running dedicated servers automatically coordinate save-off → save-all flush → archive → save-on. Restoration creates a new copy by default.",
        w);

    auto* createWrap = new QWidget(mgrSec);
    auto* createLay = new QHBoxLayout(createWrap);
    createLay->setContentsMargins(0, 0, 0, 0);
    createLay->setSpacing(8);
    auto* targetCombo = new QComboBox(createWrap);
    auto* createNowBtn = new QPushButton("Create Backup Now", createWrap);
    createNowBtn->setObjectName("PrimaryBtn");
    createLay->addWidget(targetCombo, 1);
    createLay->addWidget(createNowBtn);
    mgrSec->addRow("Backup Target", "Select a client profile, dedicated server, skins, presets, or database snapshot.", createWrap);

    auto* bkTable = new QTableWidget(mgrSec);
    bkTable->setColumnCount(5);
    bkTable->setHorizontalHeaderLabels({"Created", "Scope", "Target", "Size", "Trigger"});
    bkTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    bkTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    bkTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    bkTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    bkTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    bkTable->verticalHeader()->setVisible(false);
    bkTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    bkTable->setSelectionMode(QAbstractItemView::SingleSelection);
    bkTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    bkTable->setMinimumHeight(130);
    bkTable->setMaximumHeight(180);
    mgrSec->addFullWidget(bkTable);

    auto* actRow = new QWidget(mgrSec);
    auto* actLay = new QHBoxLayout(actRow);
    actLay->setContentsMargins(0, 0, 0, 0);
    actLay->setSpacing(8);
    auto* verifyBtn = new QPushButton("Verify Integrity", actRow);
    auto* restoreNewBtn = new QPushButton("Restore as New Copy", actRow);
    restoreNewBtn->setObjectName("PrimaryBtn");
    auto* deleteBkBtn = new QPushButton("Delete Selected", actRow);
    deleteBkBtn->setObjectName("DangerBtn");
    actLay->addWidget(verifyBtn);
    actLay->addWidget(restoreNewBtn);
    actLay->addStretch();
    actLay->addWidget(deleteBkBtn);
    mgrSec->addFullWidget(actRow);

    auto refreshBackupsUi = [this, dirEdit, storageLbl, targetCombo, bkTable]() {
        dirEdit->setText(m_state->backupService().effectiveDestinationDir());
        const auto sum = m_state->backupService().storageSummary();
        storageLbl->setText(QString("%1 backup(s) • Using %2 • Available disk space: %3")
                                .arg(sum.backupCount)
                                .arg(ContentMetadataParser::formatByteSize(sum.totalBackupBytes),
                                     ContentMetadataParser::formatByteSize(sum.availableDiskBytes)));

        const QVariant prevSel = targetCombo->currentData();
        targetCombo->clear();
        for (const auto& p : m_state->targets()) {
            targetCombo->addItem(QString("Profile: %1 (%2 %3)").arg(p.name, loaderName(p.loader), p.mcVersion),
                                 QVariantList{static_cast<int>(BackupScope::ClientProfile), p.id});
        }
        for (const auto& s : m_state->dedicatedServers()) {
            targetCombo->addItem(QString("Server: %1 (%2 %3)").arg(s.name, loaderName(s.loader), s.mcVersion),
                                 QVariantList{static_cast<int>(BackupScope::DedicatedServer), s.id});
        }
        targetCombo->addItem("Local Account Skins", QVariantList{static_cast<int>(BackupScope::LocalSkins), QString("skins")});
        targetCombo->addItem("Launcher Presets", QVariantList{static_cast<int>(BackupScope::Presets), QString("presets")});
        targetCombo->addItem("SQLite Database Snapshot", QVariantList{static_cast<int>(BackupScope::Database), QString("hiko.sqlite")});
        const int prevIdx = targetCombo->findData(prevSel);
        if (prevIdx >= 0) targetCombo->setCurrentIndex(prevIdx);

        const auto& list = m_state->backupService().backups();
        bkTable->setRowCount(list.size());
        for (int i = 0; i < list.size(); ++i) {
            const auto& b = list[i];
            auto* c0 = new QTableWidgetItem(b.createdAt.left(19).replace('T', ' '));
            c0->setData(Qt::UserRole, b.id);
            bkTable->setItem(i, 0, c0);
            bkTable->setItem(i, 1, new QTableWidgetItem(backupScopeDisplayName(b.scope)));
            bkTable->setItem(i, 2, new QTableWidgetItem(b.targetName));
            bkTable->setItem(i, 3, new QTableWidgetItem(ContentMetadataParser::formatByteSize(b.sizeBytes)));
            bkTable->setItem(i, 4, new QTableWidgetItem(b.consistentLive ? (b.triggerReason + " (live)") : b.triggerReason));
        }
    };

    connect(browseBkDirBtn, &QPushButton::clicked, this, [this, refreshBackupsUi]() {
        const QString dir = QFileDialog::getExistingDirectory(
            this, "Select Backup Destination Directory", m_state->backupService().effectiveDestinationDir());
        if (!dir.isEmpty()) {
            m_state->settings().backups.destinationDir = dir;
            m_state->notifySettingsChanged();
            refreshBackupsUi();
        }
    });
    connect(openBkDirBtn, &QPushButton::clicked, this, [this]() {
        const auto res = DirectoryOpener::openDirectory(m_state->backupService().effectiveDestinationDir(), true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
    });
    connect(createNowBtn, &QPushButton::clicked, this, [this, targetCombo, refreshBackupsUi]() {
        const auto vals = targetCombo->currentData().toList();
        if (vals.size() < 2) return;
        BackupCreateRequest req;
        req.scope = static_cast<BackupScope>(vals[0].toInt());
        req.targetId = vals[1].toString();
        req.triggerReason = "manual";
        const auto res = m_state->backupService().createBackupSync(req);
        refreshBackupsUi();
        if (res.ok) {
            emit m_state->toastRequested("Backup Created",
                                         QString("Saved verified %1 backup (%2 files).").arg(res.record.targetName).arg(res.record.fileCount));
        } else {
            QMessageBox::warning(this, "Backup Failed", res.errorMessage);
        }
    });
    connect(verifyBtn, &QPushButton::clicked, this, [this, bkTable]() {
        const int r = bkTable->currentRow();
        if (r < 0 || !bkTable->item(r, 0)) return;
        const auto* rec = m_state->backupService().findById(bkTable->item(r, 0)->data(Qt::UserRole).toString());
        if (!rec) return;
        const auto rep = BackupService::verifyBackupArchive(rec->archivePath);
        if (rep.valid) {
            QMessageBox::information(this, "Backup Integrity Verified",
                                     QString("Archive SHA-256 & manifest verified cleanly!\n\n"
                                             "Scope: %1\nTarget: %2\nVerified files: %3 / %4\nUncompressed: %5")
                                         .arg(backupScopeDisplayName(rep.scope), rep.targetName)
                                         .arg(rep.verifiedFiles).arg(rep.fileCount)
                                         .arg(ContentMetadataParser::formatByteSize(rep.totalUncompressedBytes)));
        } else {
            QMessageBox::warning(this, "Backup Integrity Check Failed", rep.errorMessage);
        }
    });
    connect(restoreNewBtn, &QPushButton::clicked, this, [this, bkTable, refreshBackupsUi]() {
        const int r = bkTable->currentRow();
        if (r < 0 || !bkTable->item(r, 0)) return;
        const QString bid = bkTable->item(r, 0)->data(Qt::UserRole).toString();
        BackupRestoreOptions opts;
        opts.mode = BackupRestoreMode::NewIndependentTarget;
        const auto res = m_state->backupService().restoreBackupSync(bid, opts);
        refreshBackupsUi();
        if (res.ok) {
            QMessageBox::information(this, "Backup Restored", res.summary);
        } else {
            QMessageBox::warning(this, "Restore Failed", res.errorMessage);
        }
    });
    connect(deleteBkBtn, &QPushButton::clicked, this, [this, bkTable, refreshBackupsUi]() {
        const int r = bkTable->currentRow();
        if (r < 0 || !bkTable->item(r, 0)) return;
        const QString bid = bkTable->item(r, 0)->data(Qt::UserRole).toString();
        if (QMessageBox::question(this, "Delete Backup", "Delete the selected backup archive from disk?") != QMessageBox::Yes) return;
        QString err;
        if (!m_state->backupService().deleteBackup(bid, true, &err)) {
            QMessageBox::warning(this, "Delete Failed", err);
        }
        refreshBackupsUi();
    });

    connect(m_state, &AppState::backupsChanged, this, refreshBackupsUi);
    connect(m_state, &AppState::targetsChanged, this, refreshBackupsUi);
    connect(m_state, &AppState::serversChanged, this, refreshBackupsUi);
    refreshBackupsUi();

    lay->addWidget(mgrSec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildUpdatesPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    auto* sec = new SettingsSection(
        "Secure Automatic Launcher Updates",
        "Cryptographically signed Ed25519 release verification, atomic dual-binary replacement (GUI + supervisor), and automatic rollback.",
        w);

    const auto installMode = LauncherUpdateService::detectInstallationMode();
    auto* verLbl = new QLabel(
        QString("v%1  •  Install Mode: %2  •  Production Signing Key: %3")
            .arg(LauncherUpdateService::currentLauncherVersion(),
                 launcherInstallModeName(installMode),
                 m_state->launcherUpdateService().isProductionSigningConfigured()
                     ? QStringLiteral("Configured (Ed25519)")
                     : QStringLiteral("Unconfigured (awaiting maintainer release key)")),
        sec);
    verLbl->setObjectName("SecondaryText");
    verLbl->setWordWrap(true);
    sec->addRow("Current Installation", "Package-managed installations (Arch pacman/AUR, Flatpak) defer cleanly to the package manager.", verLbl);

    auto* chan = new QComboBox(sec);
    chan->addItems({"Stable", "Beta", "Development"});
    const int cIdx = chan->findText(m_state->settings().updates.channel, Qt::MatchFixedString);
    chan->setCurrentIndex(cIdx >= 0 ? cIdx : 0);
    connect(chan, &QComboBox::currentTextChanged, this, [this](const QString& t) {
        m_state->settings().updates.channel = t;
        m_state->settings().updateChannel = t;
        m_state->notifySettingsChanged();
    });
    sec->addRow("Release Channel", "Select Stable, Beta, or Development (explicit opt-in).", chan);

    auto* autoChk = new QCheckBox("Check for signed updates before opening main GUI", sec);
    autoChk->setChecked(m_state->settings().updates.autoCheckBeforeGui);
    connect(autoChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().updates.autoCheckBeforeGui = v;
        m_state->settings().checkUpdatesOnStartup = v;
        m_state->notifySettingsChanged();
    });
    sec->addRow("Pre-GUI Update Check", "Never interrupts active Minecraft games or background dedicated servers.", autoChk);

    auto* autoInst = new QCheckBox("Automatically apply verified updates and continue into updated launcher", sec);
    autoInst->setChecked(m_state->settings().updates.autoInstallUpdates);
    connect(autoInst, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().updates.autoInstallUpdates = v;
        m_state->notifySettingsChanged();
    });
    sec->addRow("Automatic Install", "Applies only Ed25519-signed releases matching Linux x86_64 with downgrade protection.", autoInst);

    auto* statusLbl = new QLabel("Ready — unsigned or unverified updates are strictly refused.", sec);
    statusLbl->setObjectName("SecondaryText");
    statusLbl->setWordWrap(true);
    sec->addRow("Update Status", "Checks official GitHub release manifests over HTTPS.", statusLbl);

    auto* btnRow = new QWidget(sec);
    auto* btnLay = new QHBoxLayout(btnRow);
    btnLay->setContentsMargins(0, 0, 0, 0);
    btnLay->setSpacing(8);
    auto* checkNowBtn = new QPushButton("Check for Updates Now", btnRow);
    checkNowBtn->setObjectName("PrimaryBtn");
    auto* clearSkipBtn = new QPushButton("Clear Skipped Version", btnRow);
    clearSkipBtn->setEnabled(!m_state->settings().updates.skippedVersion.isEmpty());
    btnLay->addWidget(checkNowBtn);
    btnLay->addWidget(clearSkipBtn);
    btnLay->addStretch();
    sec->addRow("Actions", "Inspect latest signed release status without modifying running games or servers.", btnRow);

    connect(checkNowBtn, &QPushButton::clicked, this, [this, statusLbl]() {
        const auto res = m_state->launcherUpdateService().checkForUpdatesSync();
        statusLbl->setText(res.statusSummary.isEmpty() ? res.errorMessage : res.statusSummary);
    });
    connect(clearSkipBtn, &QPushButton::clicked, this, [this, clearSkipBtn, statusLbl]() {
        m_state->settings().updates.skippedVersion.clear();
        m_state->notifySettingsChanged();
        clearSkipBtn->setEnabled(false);
        statusLbl->setText("Cleared skipped version preference.");
    });

    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildStoragePage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    auto* sec = new SettingsSection("Storage & Data Safety", "Isolated Linux XDG development directory — existing ~/.minecraft, Prism, and TLauncher data are never touched.", w);

    auto* d1 = new QLineEdit(m_state->dataPaths().rootDir(), sec); d1->setReadOnly(true); d1->setMinimumWidth(340);
    auto* dDb = new QLineEdit(m_state->dataPaths().databaseFilePath(), sec); dDb->setReadOnly(true); dDb->setMinimumWidth(340);
    auto* d2 = new QLineEdit(m_state->dataPaths().profilesDir(), sec); d2->setReadOnly(true); d2->setMinimumWidth(340);
    auto* d3 = new QLineEdit(m_state->dataPaths().sharedDir(), sec); d3->setReadOnly(true); d3->setMinimumWidth(340);
    auto* d4 = new QLineEdit(m_state->dataPaths().mediaDir(), sec); d4->setReadOnly(true); d4->setMinimumWidth(340);
    sec->addRow("Launcher Data Root", "Primary isolated hikoLauncher storage root.", d1);
    sec->addRow("SQLite Database", QString("Schema v%1 (%2)").arg(m_state->database().schemaVersion()).arg(m_state->isDatabaseHealthy() ? "Healthy" : "Error"), dDb);
    sec->addRow("Profiles Directory", "Isolated per-profile mutable game directories.", d2);
    sec->addRow("Shared Directory", "Future shared immutable assets, libraries, versions, and Java.", d3);
    sec->addRow("Managed Media", "Validated copies of custom profile icons and covers.", d4);

    auto* inspectWrap = new QWidget(sec);
    auto* inspectLay = new QHBoxLayout(inspectWrap);
    inspectLay->setContentsMargins(0, 0, 0, 0);
    inspectLay->setSpacing(6);
    auto* openRootBtn = new QPushButton("Open Data Folder", inspectWrap);
    auto* openLogsBtn = new QPushButton("Open Logs Folder", inspectWrap);
    connect(openRootBtn, &QPushButton::clicked, this, [this]() {
        const auto res = DirectoryOpener::openDirectory(m_state->dataPaths().rootDir(), true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
    });
    connect(openLogsBtn, &QPushButton::clicked, this, [this]() {
        const auto res = DirectoryOpener::openDirectory(m_state->dataPaths().logsDir(), true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Folder", res.errorMessage);
    });
    inspectLay->addWidget(openRootBtn);
    inspectLay->addWidget(openLogsBtn);
    sec->addRow("Inspect Storage", "Open hikoLauncher's isolated data or logs directory in your file manager.", inspectWrap);

    auto* metaWrap = new QWidget(sec);
    auto* metaLay = new QHBoxLayout(metaWrap);
    metaLay->setContentsMargins(0, 0, 0, 0);
    metaLay->setSpacing(10);
    auto* metaStatusLbl = new QLabel(m_state->versionService().statusSummary(), metaWrap);
    metaStatusLbl->setObjectName("SecondaryText");
    auto* refreshMetaBtn = new QPushButton("Refresh Now", metaWrap);
    refreshMetaBtn->setObjectName("PrimaryBtn");
    metaLay->addWidget(metaStatusLbl, 1);
    metaLay->addWidget(refreshMetaBtn);

    auto updateMetaLbl = [this, metaStatusLbl]() {
        metaStatusLbl->setText(m_state->versionService().statusSummary());
    };
    connect(&m_state->versionService(), &MinecraftVersionService::stateChanged, this, [updateMetaLbl](MetadataFetchState) { updateMetaLbl(); });
    connect(&m_state->versionService(), &MinecraftVersionService::versionsChanged, this, updateMetaLbl);
    connect(refreshMetaBtn, &QPushButton::clicked, this, [this]() {
        m_state->versionService().refresh(m_state->isOfflineMode(), true);
    });
    sec->addRow("Minecraft Metadata Cache", "Official Mojang version_manifest_v2.json cached locally in SQLite.", metaWrap);

    // Temporary Modpack Staging & Storage Usage (§13)
    auto* stageWrap = new QWidget(sec);
    auto* stageLay = new QHBoxLayout(stageWrap);
    stageLay->setContentsMargins(0, 0, 0, 0);
    stageLay->setSpacing(10);
    auto* stageSizeLbl = new QLabel(stageWrap);
    stageSizeLbl->setObjectName("SecondaryText");
    auto refreshStageLbl = [this, stageSizeLbl]() {
        const qint64 bytes = m_state->modpackService().stagingDiskUsageBytes();
        stageSizeLbl->setText(bytes == 0
                                  ? QStringLiteral("0 B (clean)")
                                  : ContentMetadataParser::formatByteSize(bytes));
    };
    refreshStageLbl();
    auto* cleanStageBtn = new QPushButton("Clean Temporary Staging", stageWrap);
    connect(cleanStageBtn, &QPushButton::clicked, this, [this, refreshStageLbl]() {
        QStringList removed;
        const int cnt = m_state->modpackService().purgeAbandonedStaging(&removed);
        refreshStageLbl();
        emit m_state->toastRequested(
            "Temporary Staging",
            cnt > 0
                ? QString("Removed %1 abandoned temporary staging item(s). Active operations and profiles were untouched.").arg(cnt)
                : QStringLiteral("Temporary modpack staging is already clean."));
    });
    stageLay->addWidget(stageSizeLbl, 1);
    stageLay->addWidget(cleanStageBtn);
    sec->addRow("Temporary Modpack Staging", "Temporary download & install staging inside cache/modpack_staging (auto-cleaned on completion/startup).", stageWrap);

    lay->addWidget(sec);

    // Reference-Safe Launcher Storage Breakdown & Cleanup (Milestone 5.0D, §25)
    auto* auditSec = new SettingsSection(
        "Managed Storage Usage & Reference-Safe Cleanup",
        "Audits all 13 launcher-managed categories. Cleanup never removes files referenced by active profiles/servers or personal worlds, skins, or backups.",
        w);

    auto* auditSumLbl = new QLabel(auditSec);
    auditSumLbl->setObjectName("SecondaryText");
    auditSumLbl->setWordWrap(true);
    auditSec->addFullWidget(auditSumLbl);

    auto* auditTable = new QTableWidget(auditSec);
    auditTable->setColumnCount(4);
    auditTable->setHorizontalHeaderLabels({"Category", "Usage", "Files", "Notes"});
    auditTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    auditTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    auditTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    auditTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    auditTable->verticalHeader()->setVisible(false);
    auditTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    auditTable->setMinimumHeight(180);
    auditTable->setMaximumHeight(240);
    auditSec->addFullWidget(auditTable);

    auto* auditBtns = new QWidget(auditSec);
    auto* abLay = new QHBoxLayout(auditBtns);
    abLay->setContentsMargins(0, 0, 0, 0);
    abLay->setSpacing(8);
    auto* refreshAuditBtn = new QPushButton("Refresh Usage", auditBtns);
    auto* cleanCachesBtn = new QPushButton("Clean Safe Caches", auditBtns);
    cleanCachesBtn->setObjectName("PrimaryBtn");
    auto* pruneVersBtn = new QPushButton("Prune Unreferenced Versions", auditBtns);
    abLay->addWidget(refreshAuditBtn);
    abLay->addWidget(cleanCachesBtn);
    abLay->addWidget(pruneVersBtn);
    abLay->addStretch();
    auditSec->addFullWidget(auditBtns);

    auto populateAudit = [this, auditSumLbl, auditTable]() {
        const auto rep = StorageAuditService::auditManagedStorage(
            m_state->dataPaths(), m_state->backupService().effectiveDestinationDir());
        auditSumLbl->setText(QString("Total Managed: %1  •  Cleanable Caches: %2  •  Available Disk: %3")
                                 .arg(ContentMetadataParser::formatByteSize(rep.totalManagedBytes),
                                      ContentMetadataParser::formatByteSize(rep.cleanableCacheBytes),
                                      ContentMetadataParser::formatByteSize(rep.availableDiskBytes)));
        auditTable->setRowCount(rep.categories.size());
        for (int i = 0; i < rep.categories.size(); ++i) {
            const auto& c = rep.categories[i];
            auditTable->setItem(i, 0, new QTableWidgetItem(c.label));
            auditTable->setItem(i, 1, new QTableWidgetItem(ContentMetadataParser::formatByteSize(c.bytes)));
            auditTable->setItem(i, 2, new QTableWidgetItem(QString::number(c.fileCount)));
            auditTable->setItem(i, 3, new QTableWidgetItem(c.note));
        }
    };
    populateAudit();

    connect(refreshAuditBtn, &QPushButton::clicked, this, populateAudit);
    connect(cleanCachesBtn, &QPushButton::clicked, this, [this, populateAudit]() {
        const auto res = StorageAuditService::cleanSafeCaches(
            m_state->dataPaths(), m_state->activeTransactionCount() > 0);
        populateAudit();
        if (res.ok) emit m_state->toastRequested("Safe Cache Cleanup", res.summary);
        else QMessageBox::warning(this, "Cleanup Blocked", res.errorMessage);
    });
    connect(pruneVersBtn, &QPushButton::clicked, this, [this, populateAudit]() {
        const auto res = StorageAuditService::pruneUnreferencedSharedVersions(
            m_state->dataPaths(), &m_state->profileRepository(), &m_state->serverRepository(),
            m_state->activeTransactionCount() > 0);
        populateAudit();
        if (res.ok) emit m_state->toastRequested("Shared Version Cleanup", res.summary);
        else QMessageBox::warning(this, "Cleanup Blocked", res.errorMessage);
    });

    lay->addWidget(auditSec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildAdvancedPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    auto* sec = new SettingsSection("Advanced & Diagnostics", "Logging controls and system diagnostics.", w);

    auto* lvl = new QComboBox(sec); lvl->addItems({"Debug", "Info", "Warning", "Error"});
    lvl->setCurrentText(m_state->settings().logLevel);
    connect(lvl, &QComboBox::currentTextChanged, this, [this](const QString& t) {
        m_state->settings().logLevel = t;
        m_state->notifySettingsChanged();
    });
    sec->addRow("Launcher Log Level", "Controls verbosity saved to launcher logs.", lvl);

    auto* diagBtn = new QPushButton("Open Logs && Diagnostics Window...", sec);
    diagBtn->setObjectName("PinkBtn");
    connect(diagBtn, &QPushButton::clicked, this, &SettingsPage::openDiagnosticsRequested);
    sec->addRow("Logs & Diagnostics", "Inspect Launcher, Minecraft, Server, and Download logs.", diagBtn);

    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildAboutPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    auto* hero = new QFrame(w);
    hero->setObjectName("Card");
    auto* hl = new QHBoxLayout(hero);
    hl->setContentsMargins(18, 16, 18, 16);
    hl->setSpacing(16);

    auto* logo = new QLabel(hero);
    logo->setPixmap(IconFactory::appLogoPixmap(64));
    hl->addWidget(logo, 0, Qt::AlignTop);

    auto* info = new QVBoxLayout();
    info->setSpacing(6);
    auto* name = new QLabel("hikoLauncher", hero);
    name->setObjectName("HeroTitle");
    auto* ver = new QLabel("Version 0.6.0 — Microsoft Auth, ZeroTier Cosmetics & Universal Linux", hero);
    ver->setObjectName("SecondaryText");
    auto* desc = new QLabel(
        "Lightweight, native, Linux-first Minecraft launcher built with C++20 and Qt 6 Widgets.\n"
        "Combining streamlined launching, deep instance management, unified content browsing, and integrated local dedicated server hosting.",
        hero);
    desc->setWordWrap(true);
    auto* lic = new QLabel(
        "<b>License:</b> GNU General Public License v3.0 (GPL-3.0-only)<br>"
        "<b>Attribution &amp; Inspiration:</b> Architecture inspired by "
        "Prism Launcher (GPL-3.0-only) and MultiMC (Apache-2.0) contributors. "
        "hikoLauncher is an independent C++20/Qt 6 codebase with its own identity, branding, and UI.<br>"
        "<b>Trademark Notice:</b> Minecraft is a trademark of Mojang Synergies AB. Not an official Minecraft product.",
        hero);
    lic->setObjectName("MutedText");
    lic->setWordWrap(true);

    info->addWidget(name);
    info->addWidget(ver);
    info->addWidget(desc);
    info->addSpacing(6);
    info->addWidget(lic);
    hl->addLayout(info, 1);

    lay->addWidget(hero);
    lay->addStretch();
    return w;
}

} // namespace hiko
