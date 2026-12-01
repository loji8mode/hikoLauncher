#include "SettingsPage.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"
#include "../widgets/SettingsSection.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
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
    m_stack->addWidget(wrapScroll(buildGeneralPage()));
    m_stack->addWidget(wrapScroll(buildAppearancePage()));
    m_stack->addWidget(wrapScroll(buildLanguagePage()));
    m_stack->addWidget(wrapScroll(buildAccountsPage()));
    m_stack->addWidget(wrapScroll(buildMinecraftPage()));
    m_stack->addWidget(wrapScroll(buildJavaPerfPage()));
    m_stack->addWidget(wrapScroll(buildContentSourcesPage()));
    m_stack->addWidget(wrapScroll(buildDownloadsPage()));
    m_stack->addWidget(wrapScroll(buildLocalServersPage()));
    m_stack->addWidget(wrapScroll(buildNetworkPage()));
    m_stack->addWidget(wrapScroll(buildStoragePage()));
    m_stack->addWidget(wrapScroll(buildBackupsPage()));
    m_stack->addWidget(wrapScroll(buildUpdatesPage()));
    m_stack->addWidget(wrapScroll(buildAdvancedPage()));
    m_stack->addWidget(wrapScroll(buildAboutPage()));

    lay->addWidget(m_catList);
    lay->addWidget(m_stack, 1);

    connect(m_catList, &QListWidget::currentRowChanged, m_stack, &QStackedWidget::setCurrentIndex);
    connect(m_state, &AppState::accountsChanged, this, &SettingsPage::rebuildAccountsList);
    m_catList->setCurrentRow(0);
}

void SettingsPage::selectCategory(int index) {
    m_catList->setCurrentRow(qBound(0, index, m_catList->count() - 1));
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
    lang->addItems({"English (US)", "Українська (Planned)", "Deutsch (Planned)", "日本語 (Planned)"});
    lang->setCurrentText(m_state->settings().language);
    connect(lang, &QComboBox::currentTextChanged, this, [this](const QString& t) {
        m_state->settings().language = t; m_state->notifySettingsChanged();
    });
    sec1->addRow("Interface Language", "Translations will be loaded via Qt Linguist in a future milestone.", lang);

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

    auto* sec2 = new SettingsSection("Window Close & Background Mode (§34)", "Control what happens when closing the main window.", w);
    auto* closeBeh = new QComboBox(sec2);
    closeBeh->addItems({"Ask every time", "Keep running in background (Tray)", "Close launcher completely"});
    closeBeh->setCurrentIndex(static_cast<int>(m_state->settings().closeBehavior));
    connect(closeBeh, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_state->settings().closeBehavior = static_cast<CloseBehavior>(i); m_state->notifySettingsChanged();
    });
    sec2->addRow("Close-Window Behavior", "If local servers are running, hikoLauncher warns you before stopping them.", closeBeh);

    auto* bgChk = new QCheckBox("Enable system tray & background mode", sec2);
    bgChk->setChecked(m_state->settings().backgroundModeEnabled);
    connect(bgChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().backgroundModeEnabled = v; m_state->notifySettingsChanged();
    });
    sec2->addRow("Background Mode", "Allows hikoLauncher to remain accessible from the desktop tray.", bgChk);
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

    auto* sec = new SettingsSection("Default Minecraft Configuration", "Applied globally unless overridden per-instance or per-version.", w);
    auto* resRow = new QWidget(sec);
    auto* rh = new QHBoxLayout(resRow);
    rh->setContentsMargins(0, 0, 0, 0);
    auto* wEd = new QLineEdit(m_state->settings().defaultGameWidth, resRow); wEd->setFixedWidth(72);
    auto* hEd = new QLineEdit(m_state->settings().defaultGameHeight, resRow); hEd->setFixedWidth(72);
    rh->addWidget(wEd); rh->addWidget(new QLabel("×", resRow)); rh->addWidget(hEd);
    sec->addRow("Default Game Window Size", "Initial resolution passed to Minecraft.", resRow);

    auto* maxChk = new QCheckBox("Start maximized", sec);
    maxChk->setChecked(m_state->settings().defaultMaximized);
    sec->addRow("Window Mode", "Start Minecraft maximized by default.", maxChk);

    auto* jvmEd = new QLineEdit(m_state->settings().globalJvmArgs, sec);
    jvmEd->setMinimumWidth(340);
    connect(jvmEd, &QLineEdit::editingFinished, this, [this, jvmEd]() {
        m_state->settings().globalJvmArgs = jvmEd->text(); m_state->notifySettingsChanged();
    });
    sec->addRow("Global JVM Launch Arguments", "Default JVM flags inherited by instances.", jvmEd);

    auto* grpEd = new QLineEdit(m_state->settings().defaultInstanceGroup, sec);
    grpEd->setFixedWidth(180);
    sec->addRow("Default Instance Group", "Group assigned to newly created instances.", grpEd);
    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildJavaPerfPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    // §26 Java Management
    auto* javaSec = new SettingsSection("Java Runtimes (§26)", "Real /usr/lib/jvm read-only detection combined with mock launcher-managed runtimes.", w);
    auto* jBar = new QWidget(javaSec);
    auto* jbl = new QHBoxLayout(jBar);
    jbl->setContentsMargins(0, 0, 0, 0);
    auto* scanBtn = new QPushButton("Scan System", jBar);
    auto* addBtn = new QPushButton("Add Java Manually", jBar);
    auto* autoInstBtn = new QPushButton("Auto-Install Java (Mock)", jBar);
    autoInstBtn->setObjectName("PrimaryBtn");
    auto* testBtn = new QPushButton("Test Selected", jBar);
    auto* defBtn = new QPushButton("Set Global Default", jBar);
    auto* remBtn = new QPushButton("Remove Managed", jBar);
    auto* dirBtn = new QPushButton("Open Java Dir", jBar);
    jbl->addWidget(scanBtn); jbl->addWidget(addBtn); jbl->addWidget(autoInstBtn);
    jbl->addWidget(testBtn); jbl->addWidget(defBtn); jbl->addWidget(remBtn);
    jbl->addStretch(); jbl->addWidget(dirBtn);
    javaSec->addFullWidget(jBar);

    m_javaTable = new QTableWidget(0, 6, javaSec);
    m_javaTable->setMinimumHeight(180);
    m_javaTable->setHorizontalHeaderLabels({"Default", "Version", "Vendor", "Arch", "Origin", "Executable Path"});
    m_javaTable->horizontalHeader()->setStretchLastSection(true);
    m_javaTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_javaTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    javaSec->addFullWidget(m_javaTable);

    auto* autoSelChk = new QCheckBox("Automatically choose compatible Java version per Minecraft release", javaSec);
    autoSelChk->setChecked(m_state->settings().autoSelectJava);
    javaSec->addRow("Automatic Java Selection", "Selects Java 8 for 1.12.2, Java 17 for 1.18–1.20.4, Java 21 for 1.20.5+.", autoSelChk);
    lay->addWidget(javaSec);

    connect(scanBtn, &QPushButton::clicked, this, [this]() { m_state->rescanJava(); rebuildJavaTable(); });
    connect(addBtn, &QPushButton::clicked, this, [this]() {
        const QString p = QFileDialog::getOpenFileName(this, "Select java Executable (Mock)", "/usr/lib/jvm");
        if (!p.isEmpty()) {
            m_state->javaRuntimes().push_back({"manual-java", "Custom JVM", "Manual", "x86_64", p, false, false, false, true});
            rebuildJavaTable();
        }
    });
    connect(autoInstBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Auto-Install Java (Mock)",
                                 "In the real Prism-backed phase, this downloads verified Eclipse Temurin runtimes without cluttering system packages. No runtime downloaded in Milestone 1.");
    });
    connect(testBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_javaTable->currentRow();
        if (r >= 0 && r < m_state->javaRuntimes().size()) {
            const auto& j = m_state->javaRuntimes()[r];
            QMessageBox::information(this, "Test Java Installation",
                                     QString("Runtime: %1 (%2, %3)\nPath: %4\nStatus: %5")
                                         .arg(j.version, j.vendor, j.arch, j.path,
                                              j.isSystemDetected ? "Detected on local filesystem" : "Mock launcher-managed entry"));
        }
    });
    connect(defBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_javaTable->currentRow();
        if (r >= 0 && r < m_state->javaRuntimes().size()) {
            for (int i = 0; i < m_state->javaRuntimes().size(); ++i) m_state->javaRuntimes()[i].isDefault = (i == r);
            m_state->settings().defaultJavaPath = m_state->javaRuntimes()[r].path;
            rebuildJavaTable();
        }
    });
    connect(remBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_javaTable->currentRow();
        if (r >= 0 && r < m_state->javaRuntimes().size()) {
            if (!m_state->javaRuntimes()[r].isLauncherManaged) {
                QMessageBox::information(this, "System Java", "System-installed JVM packages are managed by pacman and cannot be removed here.");
                return;
            }
            m_state->javaRuntimes().removeAt(r);
            rebuildJavaTable();
        }
    });
    connect(dirBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Java Directory (Mock)", "~/.local/share/hikoLauncher-dev/runtimes");
    });

    // §27 Memory & Performance
    const auto& sys = m_state->systemInfo();
    auto* perfSec = new SettingsSection(
        "Memory & Linux Performance Integrations (§27)",
        QString("Detected system RAM: %1 MB total (%2 MB currently available). Recommended Minecraft max: 4096–6144 MB.").arg(sys.totalRamMb).arg(sys.availableRamMb),
        w);

    auto* autoRamChk = new QCheckBox("Automatic RAM allocation", perfSec);
    autoRamChk->setChecked(m_state->settings().autoRamAllocation);
    perfSec->addRow("Allocation Mode", "Automatically selects safe defaults based on available system memory.", autoRamChk);

    auto* minSpin = new QSpinBox(perfSec);
    minSpin->setRange(512, sys.totalRamMb); minSpin->setSingleStep(512);
    minSpin->setValue(m_state->settings().globalMinRamMb); minSpin->setSuffix(" MB");
    perfSec->addRow("Global Minimum RAM", "Initial heap allocation (-Xms).", minSpin);

    auto* maxSpin = new QSpinBox(perfSec);
    maxSpin->setRange(1024, sys.totalRamMb); maxSpin->setSingleStep(512);
    maxSpin->setValue(m_state->settings().globalMaxRamMb); maxSpin->setSuffix(" MB");
    perfSec->addRow("Global Maximum RAM", "Maximum heap allocation (-Xmx). Warning appears if > 70% of total RAM.", maxSpin);

    auto* warnLbl = new QLabel("Memory allocation is within a safe range for your system.", perfSec);
    warnLbl->setObjectName("MutedText");
    perfSec->addFullWidget(warnLbl);

    connect(maxSpin, &QSpinBox::valueChanged, this, [this, warnLbl, sys](int val) {
        m_state->settings().globalMaxRamMb = val;
        if (val > sys.totalRamMb * 0.7) {
            warnLbl->setText("Warning: Allocating more than 70% of system RAM may cause OS swapping or GC stutter.");
            warnLbl->setStyleSheet("color: #E6B86A; font-weight: 600;");
        } else {
            warnLbl->setText("Memory allocation is within a safe range for your system.");
            warnLbl->setStyleSheet("");
        }
        m_state->notifySettingsChanged();
    });

    auto* gmChk = new QCheckBox(sys.hasGameMode ? "Enable GameMode (gamemoderun detected)" : "GameMode not installed", perfSec);
    gmChk->setChecked(m_state->settings().useGameMode);
    gmChk->setEnabled(sys.hasGameMode);
    perfSec->addRow("Feral GameMode", "Wraps Minecraft launch with gamemoderun when available on Linux.", gmChk);

    auto* mhChk = new QCheckBox(sys.hasMangoHud ? "Enable MangoHud (mangohud detected)" : "MangoHud not installed", perfSec);
    mhChk->setChecked(m_state->settings().useMangoHud);
    mhChk->setEnabled(sys.hasMangoHud);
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
    for (int i = 0; i < list.size(); ++i) {
        const auto& j = list[i];
        m_javaTable->setItem(i, 0, new QTableWidgetItem(j.isDefault ? "★ Default" : ""));
        m_javaTable->setItem(i, 1, new QTableWidgetItem(j.version));
        m_javaTable->setItem(i, 2, new QTableWidgetItem(j.vendor));
        m_javaTable->setItem(i, 3, new QTableWidgetItem(j.arch));
        m_javaTable->setItem(i, 4, new QTableWidgetItem(j.isSystemDetected ? "System" : (j.isLauncherManaged ? "Managed (Mock)" : "Manual")));
        m_javaTable->setItem(i, 5, new QTableWidgetItem(j.path));
    }
    m_javaTable->resizeColumnsToContents();
}

QWidget* SettingsPage::buildAccountsPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(12);

    auto* sec = new SettingsSection(
        "Minecraft Accounts",
        "Manage local offline profiles and Microsoft accounts directly in Settings. Per-profile overrides are available inside each Profile Editor.",
        w);

    auto* actionWrap = new QWidget(sec);
    auto* awl = new QVBoxLayout(actionWrap);
    awl->setContentsMargins(0, 0, 0, 0);
    awl->setSpacing(6);

    auto* addRow = new QHBoxLayout();
    addRow->setSpacing(6);
    auto* addLocalBtn = new QPushButton("+ Add Local Account", actionWrap);
    addLocalBtn->setObjectName("PrimaryBtn");
    auto* signInMsBtn = new QPushButton("Sign in with Microsoft (Mock)", actionWrap);
    signInMsBtn->setObjectName("PinkBtn");
    addRow->addWidget(addLocalBtn);
    addRow->addWidget(signInMsBtn);
    addRow->addStretch();
    awl->addLayout(addRow);

    auto* mgmtRow = new QHBoxLayout();
    mgmtRow->setSpacing(6);
    auto* switchBtn = new QPushButton("Set Active", actionWrap);
    auto* defaultBtn = new QPushButton("Set Default", actionWrap);
    auto* renameBtn = new QPushButton("Rename", actionWrap);
    auto* refreshBtn = new QPushButton("Refresh", actionWrap);
    auto* removeBtn = new QPushButton("Remove", actionWrap);
    removeBtn->setObjectName("DangerBtn");
    mgmtRow->addWidget(switchBtn);
    mgmtRow->addWidget(defaultBtn);
    mgmtRow->addWidget(renameBtn);
    mgmtRow->addWidget(refreshBtn);
    mgmtRow->addStretch();
    mgmtRow->addWidget(removeBtn);
    awl->addLayout(mgmtRow);
    sec->addFullWidget(actionWrap);

    m_accountsList = new QListWidget(sec);
    m_accountsList->setMinimumHeight(210);
    m_accountsList->setSpacing(3);
    sec->addFullWidget(m_accountsList);

    auto* notice = new QLabel(
        "Local accounts work offline and on offline-compatible local servers. "
        "Microsoft OAuth authentication will be wired in the backend milestone — no credentials or tokens are stored yet.",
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

    connect(addLocalBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Add Local Account",
                                                   "Offline username (3–16 characters):", QLineEdit::Normal, "", &ok);
        if (ok && !name.trimmed().isEmpty()) m_state->addLocalAccount(name);
    });
    connect(signInMsBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, "Sign in with Microsoft (Mock)",
            "Real Microsoft OAuth is planned for the backend phase.\nEnter a mock display name:",
            QLineEdit::Normal, "PlayerMS", &ok);
        if (ok && !name.trimmed().isEmpty()) m_state->addMockMicrosoftAccount(name);
    });
    connect(switchBtn, &QPushButton::clicked, this, [this, selectedAccId]() {
        const QString id = selectedAccId();
        if (!id.isEmpty()) m_state->setActiveAccount(id);
    });
    connect(m_accountsList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
        if (it) m_state->setActiveAccount(it->data(Qt::UserRole).toString());
    });
    connect(defaultBtn, &QPushButton::clicked, this, [this, selectedAccId]() {
        const QString id = selectedAccId();
        if (!id.isEmpty()) m_state->setDefaultAccount(id);
    });
    connect(renameBtn, &QPushButton::clicked, this, [this, selectedAccId]() {
        const QString id = selectedAccId();
        for (const auto& a : m_state->accounts()) {
            if (a.id == id) {
                if (a.type != AccountType::Local) {
                    QMessageBox::information(this, "Rename Account", "Microsoft usernames cannot be renamed locally.");
                    return;
                }
                bool ok = false;
                const QString n = QInputDialog::getText(this, "Rename Local Account", "New username:", QLineEdit::Normal, a.username, &ok);
                if (ok && !n.trimmed().isEmpty()) m_state->renameAccount(id, n);
                return;
            }
        }
    });
    connect(refreshBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Refresh Auth (Mock)", "Simulated account status refresh complete (no network calls in GUI prototype).");
    });
    connect(removeBtn, &QPushButton::clicked, this, [this, selectedAccId]() {
        const QString id = selectedAccId();
        if (id.isEmpty()) return;
        if (QMessageBox::question(this, "Remove Account", "Remove the selected account from hikoLauncher?") == QMessageBox::Yes) {
            m_state->removeAccount(id);
        }
    });

    lay->addWidget(sec);
    lay->addStretch();
    rebuildAccountsList();
    return w;
}

void SettingsPage::rebuildAccountsList() {
    if (!m_accountsList) return;
    m_accountsList->clear();
    for (const auto& a : m_state->accounts()) {
        auto* item = new QListWidgetItem(m_accountsList);
        item->setData(Qt::UserRole, a.id);

        auto* row = new QWidget(m_accountsList);
        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(8, 6, 8, 6);
        hl->setSpacing(10);

        auto* av = new QLabel(row);
        av->setPixmap(IconFactory::avatarPixmap(a.username, a.avatarColor, a.type == AccountType::Microsoft, 32));
        hl->addWidget(av);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(1);
        auto* nLbl = new QLabel(a.username, row);
        nLbl->setStyleSheet("font-weight: 700;");
        auto* sLbl = new QLabel(a.statusText, row);
        sLbl->setObjectName("MutedText");
        mid->addWidget(nLbl);
        mid->addWidget(sLbl);
        hl->addLayout(mid, 1);

        if (a.id == m_state->activeAccountId()) hl->addWidget(new Badge("Active", BadgeTone::Green, row));
        if (a.isDefault) hl->addWidget(new Badge("Default", BadgeTone::Pink, row));
        hl->addWidget(new Badge(a.type == AccountType::Local ? "Local" : "Microsoft (Mock)",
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

    auto* sec = new SettingsSection("Language & Localization", "Select the display language for hikoLauncher.", w);
    auto* lang = new QComboBox(sec);
    lang->addItems({"English (US)", "Українська (Planned)", "Deutsch (Planned)", "日本語 (Planned)", "Español (Planned)"});
    lang->setCurrentText(m_state->settings().language);
    connect(lang, &QComboBox::currentTextChanged, this, [this](const QString& t) {
        m_state->settings().language = t;
        m_state->notifySettingsChanged();
    });
    sec->addRow("Interface Language", "Translations will be loaded cleanly via Qt Linguist (.qm) files.", lang);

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
        "Unified Content Sources & Providers (§20)",
        "Providers without a supported API are represented honestly as Not Implemented or Unavailable. No live API calls are made in Milestone 1.",
        w);

    auto* bar = new QWidget(sec);
    auto* bl = new QHBoxLayout(bar);
    bl->setContentsMargins(0, 0, 0, 0);
    auto* toggleBtn = new QPushButton("Enable / Disable Selected", bar);
    auto* upBtn = new QPushButton("Priority ↑", bar);
    auto* downBtn = new QPushButton("Priority ↓", bar);
    auto* testBtn = new QPushButton("Test Connection (Mock)", bar);
    testBtn->setObjectName("PrimaryBtn");
    auto* resetBtn = new QPushButton("Reset Defaults", bar);
    bl->addWidget(toggleBtn); bl->addWidget(upBtn); bl->addWidget(downBtn);
    bl->addWidget(testBtn); bl->addStretch(); bl->addWidget(resetBtn);
    sec->addFullWidget(bar);

    m_providersTable = new QTableWidget(0, 5, sec);
    m_providersTable->setMinimumHeight(290);
    m_providersTable->setHorizontalHeaderLabels({"Priority", "Provider", "State", "Supported Content Types", "Connection Status / Notes"});
    m_providersTable->horizontalHeader()->setStretchLastSection(true);
    m_providersTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_providersTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    sec->addFullWidget(m_providersTable);

    auto* apiEd = new QLineEdit(sec);
    apiEd->setPlaceholderText("CurseForge personal API key (never reused from Prism Launcher)...");
    apiEd->setEchoMode(QLineEdit::Password);
    apiEd->setMinimumWidth(300);
    sec->addRow("CurseForge API Key (Optional)", "Stored locally when real backend integration is enabled.", apiEd);

    lay->addWidget(sec);
    lay->addStretch();

    connect(toggleBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_providersTable->currentRow();
        if (r < 0 || r >= m_state->providers().size()) return;
        auto& p = m_state->providers()[r];
        if (p.state == ProviderState::NotImplemented || p.state == ProviderState::Unavailable) {
            QMessageBox::information(this, p.name, p.notes);
            return;
        }
        p.state = (p.state == ProviderState::Enabled) ? ProviderState::Disabled : ProviderState::Enabled;
        m_state->notifyProvidersChanged();
        rebuildProvidersTable();
    });
    connect(upBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_providersTable->currentRow();
        if (r > 0 && r < m_state->providers().size()) {
            m_state->providers().swapItemsAt(r, r - 1);
            for (int i = 0; i < m_state->providers().size(); ++i) m_state->providers()[i].priority = i + 1;
            rebuildProvidersTable();
            m_providersTable->selectRow(r - 1);
        }
    });
    connect(downBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_providersTable->currentRow();
        if (r >= 0 && r + 1 < m_state->providers().size()) {
            m_state->providers().swapItemsAt(r, r + 1);
            for (int i = 0; i < m_state->providers().size(); ++i) m_state->providers()[i].priority = i + 1;
            rebuildProvidersTable();
            m_providersTable->selectRow(r + 1);
        }
    });
    connect(testBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_providersTable->currentRow();
        if (r >= 0 && r < m_state->providers().size()) {
            const auto& p = m_state->providers()[r];
            QMessageBox::information(this, "Test Provider Connection (Mock)",
                                     QString("Provider: %1\nState: %2\nResult: %3\n\n(No live network request made in Milestone 1.)")
                                         .arg(p.name, providerStateName(p.state), p.connectionStatus));
        }
    });
    connect(resetBtn, &QPushButton::clicked, this, [this]() {
        m_state->resetProvidersToDefault();
        rebuildProvidersTable();
    });

    rebuildProvidersTable();
    return w;
}

void SettingsPage::rebuildProvidersTable() {
    if (!m_providersTable) return;
    const auto& list = m_state->providers();
    m_providersTable->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const auto& p = list[i];
        m_providersTable->setItem(i, 0, new QTableWidgetItem(QString::number(p.priority)));
        m_providersTable->setItem(i, 1, new QTableWidgetItem(p.name));
        m_providersTable->setItem(i, 2, new QTableWidgetItem(providerStateName(p.state)));
        m_providersTable->setItem(i, 3, new QTableWidgetItem(p.supportedTypes));
        m_providersTable->setItem(i, 4, new QTableWidgetItem(p.connectionStatus));
    }
    m_providersTable->resizeColumnsToContents();
    m_providersTable->setColumnWidth(0, 64);
    m_providersTable->setColumnWidth(1, 145);
    m_providersTable->setColumnWidth(2, 150);
    m_providersTable->setColumnWidth(3, 250);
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

    auto* dlDir = new QLineEdit(m_state->settings().downloadDir, sec); dlDir->setMinimumWidth(300);
    sec->addRow("Download Staging Directory", "Isolated inside the hikoLauncher dev data folder.", dlDir);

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
    auto* sec = new SettingsSection("Local Server Hosting & Resource Protection (§33)", "Protects your computer from overload when hosting multiple servers.", w);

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

    auto* srvDir = new QLineEdit(m_state->settings().serversDir, sec); srvDir->setMinimumWidth(300);
    sec->addRow("Local Servers Directory", "Each local server receives its own isolated folder and mod set.", srvDir);

    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildNetworkPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    auto* sec = new SettingsSection("Network & ZeroTier Integration (§32)", "ZeroTier is strictly optional — Localhost and LAN remain fully usable without it.", w);

    auto* offlineChk = new QCheckBox("Work Offline (use cached Minecraft version metadata without network requests)", sec);
    offlineChk->setChecked(m_state->isOfflineMode());
    connect(offlineChk, &QCheckBox::toggled, this, [this](bool off) {
        m_state->setOfflineMode(off);
    });
    sec->addRow("Offline Mode", "Disables remote metadata fetches and uses the local SQLite/JSON cache.", offlineChk);

    auto* lanChk = new QCheckBox("Enable LAN address auto-detection (" + m_state->systemInfo().localLanIp + ")", sec);
    lanChk->setChecked(m_state->settings().lanDiscoveryEnabled);
    sec->addRow("LAN Hosting", "Displays your local LAN IP for quick friend connections on the same network.", lanChk);

    auto* ztChk = new QCheckBox(
        m_state->systemInfo().hasZeroTier ? "Enable optional ZeroTier integration (zerotier-cli detected)" : "ZeroTier not installed (optional)", sec);
    ztChk->setChecked(m_state->settings().zeroTierEnabled);
    sec->addRow("ZeroTier Integration", "No network interfaces are modified during the GUI milestone.", ztChk);

    auto* diagBtn = new QPushButton("Run Network Diagnostics (Mock)", sec);
    connect(diagBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Network Diagnostics (Mock)",
                                 QString("Local LAN IP: %1\nZeroTier CLI: %2\nOffline Simulation Mode: %3")
                                     .arg(m_state->systemInfo().localLanIp,
                                          m_state->systemInfo().hasZeroTier ? "Available" : "Not installed",
                                          m_state->isOfflineMode() ? "Enabled" : "Disabled"));
    });
    sec->addRow("Diagnostics", "Verify local ports and optional ZeroTier availability.", diagBtn);
    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildBackupsPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    auto* sec = new SettingsSection("Backup Policy & Retention (§36)", "Protect worlds, instances, local servers, and launcher configs.", w);

    auto* dir = new QLineEdit(m_state->settings().backupDir, sec); dir->setMinimumWidth(300);
    sec->addRow("Backup Directory", "Where manual and automatic backup archives are stored.", dir);

    auto* ret = new QSpinBox(sec); ret->setRange(1, 100); ret->setValue(m_state->settings().backupRetentionCount); ret->setSuffix(" backups");
    connect(ret, &QSpinBox::valueChanged, this, [this](int v) {
        m_state->settings().backupRetentionCount = v; m_state->notifySettingsChanged();
    });
    sec->addRow("Retention Limit", "Maximum automatic snapshots kept per target before pruning oldest.", ret);

    auto* autoUpd = new QCheckBox("Auto-backup before mod/version updates", sec);
    autoUpd->setChecked(m_state->settings().autoBackupBeforeUpdate);
    connect(autoUpd, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().autoBackupBeforeUpdate = v; m_state->notifySettingsChanged();
    });
    sec->addRow("Automatic Pre-Update Backups", "Creates a safety snapshot prior to risky upgrades.", autoUpd);

    auto* autoW = new QCheckBox("Auto-backup worlds after sessions", sec);
    autoW->setChecked(m_state->settings().autoBackupWorlds);
    sec->addRow("World Session Backups", "Optional automatic save backups (never modifies original saves).", autoW);

    auto* openBkBtn = new QPushButton("Open Backup Manager...", sec);
    openBkBtn->setObjectName("PrimaryBtn");
    connect(openBkBtn, &QPushButton::clicked, this, &SettingsPage::openBackupsRequested);
    sec->addRow("Manage Backups", "Create, inspect, export, restore, or delete saved backups.", openBkBtn);

    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildUpdatesPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    auto* sec = new SettingsSection("hikoLauncher Updates (§37)", "In-place update flow — asks before opening the main GUI and continues seamlessly.", w);

    auto* chan = new QComboBox(sec); chan->addItems({"Stable", "Beta / Preview"});
    sec->addRow("Update Channel", "Select release channel for future self-updates.", chan);

    auto* autoChk = new QCheckBox("Check for updates on startup", sec);
    autoChk->setChecked(m_state->settings().checkUpdatesOnStartup);
    connect(autoChk, &QCheckBox::toggled, this, [this](bool v) {
        m_state->settings().checkUpdatesOnStartup = v; m_state->notifySettingsChanged();
    });
    sec->addRow("Startup Check", "When an update is ready, asks before loading the full main window.", autoChk);

    auto* checkNow = new QPushButton("Preview Update Dialog (Mock)...", sec);
    checkNow->setObjectName("PrimaryBtn");
    connect(checkNow, &QPushButton::clicked, this, &SettingsPage::openUpdateDialogRequested);
    sec->addRow("Manual Update Check", "Current version: 0.1.0-gui-prototype (No real self-update yet).", checkNow);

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

    auto* openRootBtn = new QPushButton("Open Data Folder", sec);
    connect(openRootBtn, &QPushButton::clicked, this, [this]() {
        QDir().mkpath(m_state->dataPaths().rootDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_state->dataPaths().rootDir()));
    });
    sec->addRow("Inspect Storage", "Open hikoLauncher's isolated data directory in your file manager.", openRootBtn);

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
    lay->addWidget(sec);
    lay->addStretch();
    return w;
}

QWidget* SettingsPage::buildAdvancedPage() {
    auto* w = new QWidget(this);
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 8, 0);
    auto* sec = new SettingsSection("Advanced & Diagnostics (§38)", "Deterministic diagnostics and logging controls (no AI diagnostics).", w);

    auto* lvl = new QComboBox(sec); lvl->addItems({"Debug", "Info", "Warning", "Error"});
    lvl->setCurrentText(m_state->settings().logLevel);
    sec->addRow("Launcher Log Level", "Controls verbosity saved to launcher logs.", lvl);

    auto* diagBtn = new QPushButton("Open Logs && Diagnostics Window...", sec);
    diagBtn->setObjectName("PinkBtn");
    connect(diagBtn, &QPushButton::clicked, this, &SettingsPage::openDiagnosticsRequested);
    sec->addRow("Logs & Diagnostics", "Inspect Launcher, Minecraft, Server, and Downloader logs.", diagBtn);

    auto* mockChk = new QCheckBox("Show 'GUI Prototype / Mock' indicators", sec);
    mockChk->setChecked(m_state->settings().showMockBadges);
    sec->addRow("Prototype Transparency", "Clearly distinguishes simulated Milestone 1 actions from real backend execution.", mockChk);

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
    auto* ver = new QLabel("Version 0.2.0 — Milestone 2.0 (Real Profile Management & Mojang Version Metadata)", hero);
    ver->setObjectName("SecondaryText");
    auto* desc = new QLabel(
        "Lightweight, native, Linux-first Minecraft launcher built with C++20 and Qt 6 Widgets.\n"
        "Combining streamlined launching, deep instance management, unified content browsing, and integrated local dedicated server hosting.",
        hero);
    desc->setWordWrap(true);
    auto* lic = new QLabel(
        "<b>License:</b> GNU General Public License v3.0 (GPL-3.0-only)<br>"
        "<b>Planned Technical Foundation & Attribution:</b> Future Minecraft backend integration references "
        "Prism Launcher (GPL-3.0-only) and MultiMC (Apache-2.0) contributors. "
        "hikoLauncher uses its own independent identity, branding, and UI.<br>"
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
