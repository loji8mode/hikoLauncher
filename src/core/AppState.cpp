#include "AppState.h"
#include "MockData.h"

#include <QDateTime>
#include <QSettings>
#include <QUuid>
#include <cmath>

namespace hiko {

static QString nowTimeStr() {
    return QDateTime::currentDateTime().toString("HH:mm:ss");
}

static QString makeId(const QString& prefix) {
    return prefix + "-" + QUuid::createUuid().toString(QUuid::Id128).left(8);
}

AppState::AppState(const QString& customDataRoot, bool autoFetchMetadata, QObject* parent)
    : QObject(parent),
      m_paths(customDataRoot),
      m_profileRepo(&m_database, &m_paths, this),
      m_versionService(&m_database, &m_paths, this) {
    m_systemInfo = MockData::probeSystemReadOnly();
    m_javaRuntimes = MockData::detectJavaRuntimesReadOnly();

    // Remaining Milestone 1.1 mock subsystems (clearly separated from real profiles & version metadata)
    m_accounts = MockData::createAccounts();
    m_contentProjects = MockData::createContentProjects();
    m_providers = MockData::createProviders();
    m_templates = MockData::createTemplates();
    m_servers = MockData::createLocalServers();
    m_tasks = MockData::createTasks();
    m_backups = MockData::createBackups();
    m_logs = MockData::createInitialLogs();

    // Populate real resolved XDG storage paths
    m_settings.dataDir = m_paths.rootDir();
    m_settings.instancesDir = m_paths.profilesDir();
    m_settings.serversDir = m_paths.serversDir();
    m_settings.backupDir = m_paths.backupsDir();
    m_settings.downloadDir = m_paths.cacheDir();

    if (!m_javaRuntimes.isEmpty()) {
        for (const auto& j : m_javaRuntimes) {
            if (j.isDefault) { m_settings.defaultJavaPath = j.path; break; }
        }
    }
    m_settings.useGameMode = m_systemInfo.hasGameMode;
    m_settings.zeroTierEnabled = m_systemInfo.hasZeroTier;
    m_activeAccountId = m_accounts.isEmpty() ? "" : m_accounts.first().id;

    // Forward logs from real services
    connect(&m_profileRepo, &ProfileRepository::logMessage, this, &AppState::addLog);
    connect(&m_versionService, &MinecraftVersionService::logMessage, this, &AppState::addLog);
    connect(&m_profileRepo, &ProfileRepository::profilesChanged, this, &AppState::targetsChanged);

    // 1. Load UI preferences from QSettings
    loadSettings();

    // 2. Open authoritative SQLite database (never silently deletes corrupt files!)
    if (!m_database.open(m_paths.databaseFilePath(), &m_databaseError)) {
        addLog(LogSeverity::Error, "Database", m_databaseError);
    } else {
        addLog(LogSeverity::Info, "Database",
               QString("Opened SQLite database '%1' (schema v%2).")
                   .arg(m_database.databasePath()).arg(m_database.schemaVersion()));

        // Load real persistent profiles (empty on clean first startup — never seeds fake profiles!)
        QString loadErr;
        if (!m_profileRepo.loadAll(&loadErr)) {
            addLog(LogSeverity::Error, "Profiles", loadErr);
        } else {
            addLog(LogSeverity::Info, "Profiles",
                   QString("Loaded %1 persistent profile(s) from SQLite.").arg(m_profileRepo.profiles().size()));
        }

        // Restore persisted independent profile selections from SQLite app_relations
        const QString savedLaunch = m_database.getRelationValue("selected_launch_profile_id");
        if (!savedLaunch.isEmpty() && m_profileRepo.findById(savedLaunch)) {
            m_selectedTargetId = savedLaunch;
        } else if (!m_profileRepo.profiles().isEmpty()) {
            m_selectedTargetId = m_profileRepo.profiles().first().id;
        }

        const QString savedBrowse = m_database.getRelationValue("selected_browse_profile_id");
        if (!savedBrowse.isEmpty() && m_profileRepo.findById(savedBrowse)) {
            m_browseTargetId = savedBrowse;
        } else {
            m_browseTargetId = m_selectedTargetId;
        }
    }

    // 3. Load cached Minecraft version metadata immediately, then refresh asynchronously if online
    m_versionService.loadFromCache();
    if (autoFetchMetadata) {
        m_versionService.refresh(m_offlineMode, false);
    }

    // 4. Seed mock Local Server resource usage history (still mock in Milestone 2.0)
    for (int i = 0; i < 24; ++i) {
        const double wave = std::sin(i * 0.45) * 3.4 + std::cos(i * 0.9) * 1.6;
        const int running = runningServerCount();
        ServerResourceSample smp;
        smp.runningServers = running;
        smp.ramAllocatedMb = totalAllocatedRunningServerRamMb();
        if (running > 0) {
            smp.cpuPercent = qBound(4.0, totalRunningServerCpuPercent() + wave, 95.0);
            smp.ramUsedMb = qBound(256, totalRunningServerRamUsedMb() + static_cast<int>(wave * 24), qMax(512, smp.ramAllocatedMb));
        }
        m_serverHistory.push_back(smp);
    }

    m_serverMetricsTimer.setInterval(1500);
    connect(&m_serverMetricsTimer, &QTimer::timeout, this, [this]() {
        recordServerResourceSample(true);
    });
    m_serverMetricsTimer.start();
}

void AppState::loadSettings() {
    QSettings s("hikoLauncher-dev", "hikoLauncher-gui");
    m_settings.language = s.value("general/language", m_settings.language).toString();
    m_settings.checkUpdatesOnStartup = s.value("general/checkUpdatesOnStartup", m_settings.checkUpdatesOnStartup).toBool();
    m_settings.rememberSelectedAccount = s.value("general/rememberAccount", m_settings.rememberSelectedAccount).toBool();
    m_settings.rememberSelectedTarget = s.value("general/rememberTarget", m_settings.rememberSelectedTarget).toBool();
    m_settings.closeBehavior = static_cast<CloseBehavior>(
        s.value("general/closeBehavior", static_cast<int>(m_settings.closeBehavior)).toInt());
    m_settings.backgroundModeEnabled = s.value("general/backgroundMode", m_settings.backgroundModeEnabled).toBool();

    m_settings.themeMode = static_cast<ThemeMode>(
        s.value("appearance/themeMode", static_cast<int>(ThemeMode::Dark)).toInt());
    m_settings.accentPreset = static_cast<AccentPreset>(
        s.value("appearance/accentPreset", static_cast<int>(AccentPreset::BalancedMintSakura)).toInt());
    m_settings.uiScalePercent = s.value("appearance/uiScale", 100).toInt();
    m_settings.iconSizePx = s.value("appearance/iconSize", 40).toInt();
    m_settings.compactLayout = s.value("appearance/compactLayout", false).toBool();

    m_settings.globalMinRamMb = s.value("perf/minRamMb", m_settings.globalMinRamMb).toInt();
    m_settings.globalMaxRamMb = s.value("perf/maxRamMb", m_settings.globalMaxRamMb).toInt();
    m_settings.autoRamAllocation = s.value("perf/autoRam", m_settings.autoRamAllocation).toBool();
    m_settings.globalJvmArgs = s.value("mc/jvmArgs", m_settings.globalJvmArgs).toString();

    m_settings.serverResourcePolicy = static_cast<ResourcePolicy>(
        s.value("servers/resourcePolicy", static_cast<int>(ResourcePolicy::Automatic)).toInt());
    m_settings.maxConcurrentDownloads = s.value("downloads/maxConcurrent", 4).toInt();
    m_settings.backupRetentionCount = s.value("backups/retention", 10).toInt();
    m_settings.showMockBadges = s.value("advanced/showMockBadges", true).toBool();
    m_offlineMode = s.value("network/offlineMode", false).toBool();

    if (m_settings.rememberSelectedAccount) {
        const QString savedAcc = s.value("state/activeAccountId").toString();
        for (const auto& a : m_accounts) {
            if (a.id == savedAcc) { m_activeAccountId = savedAcc; break; }
        }
    }
}

void AppState::saveSettings() {
    QSettings s("hikoLauncher-dev", "hikoLauncher-gui");
    s.setValue("general/language", m_settings.language);
    s.setValue("general/checkUpdatesOnStartup", m_settings.checkUpdatesOnStartup);
    s.setValue("general/rememberAccount", m_settings.rememberSelectedAccount);
    s.setValue("general/rememberTarget", m_settings.rememberSelectedTarget);
    s.setValue("general/closeBehavior", static_cast<int>(m_settings.closeBehavior));
    s.setValue("general/backgroundMode", m_settings.backgroundModeEnabled);

    s.setValue("appearance/themeMode", static_cast<int>(m_settings.themeMode));
    s.setValue("appearance/accentPreset", static_cast<int>(m_settings.accentPreset));
    s.setValue("appearance/uiScale", m_settings.uiScalePercent);
    s.setValue("appearance/iconSize", m_settings.iconSizePx);
    s.setValue("appearance/compactLayout", m_settings.compactLayout);

    s.setValue("perf/minRamMb", m_settings.globalMinRamMb);
    s.setValue("perf/maxRamMb", m_settings.globalMaxRamMb);
    s.setValue("perf/autoRam", m_settings.autoRamAllocation);
    s.setValue("mc/jvmArgs", m_settings.globalJvmArgs);

    s.setValue("servers/resourcePolicy", static_cast<int>(m_settings.serverResourcePolicy));
    s.setValue("downloads/maxConcurrent", m_settings.maxConcurrentDownloads);
    s.setValue("backups/retention", m_settings.backupRetentionCount);
    s.setValue("advanced/showMockBadges", m_settings.showMockBadges);
    s.setValue("network/offlineMode", m_offlineMode);
    s.setValue("state/activeAccountId", m_activeAccountId);
    s.sync();
}

void AppState::rescanJava() {
    m_javaRuntimes = MockData::detectJavaRuntimesReadOnly();
    addLog(LogSeverity::Info, "Launcher",
           QString("Scanned system Java installations: %1 runtimes available.").arg(m_javaRuntimes.size()));
    emit settingsChanged();
}

void AppState::setOfflineMode(bool offline) {
    if (m_offlineMode == offline) return;
    m_offlineMode = offline;
    m_versionService.setOfflineState(offline);
    saveSettings();
    addLog(LogSeverity::Info, "Network",
           offline ? "Offline mode enabled. Version metadata will use local SQLite/file cache."
                   : "Offline mode disabled.");
    emit offlineModeChanged(offline);
}

void AppState::notifySettingsChanged() {
    saveSettings();
    emit settingsChanged();
}

const Account* AppState::activeAccount() const {
    for (const auto& a : m_accounts) {
        if (a.id == m_activeAccountId) return &a;
    }
    return m_accounts.isEmpty() ? nullptr : &m_accounts.first();
}

void AppState::setActiveAccount(const QString& id) {
    if (m_activeAccountId == id) return;
    m_activeAccountId = id;
    saveSettings();
    emit accountsChanged();
}

void AppState::addLocalAccount(const QString& username) {
    Account acc;
    acc.id = makeId("acc-local");
    acc.username = username.trimmed();
    acc.type = AccountType::Local;
    acc.isDefault = m_accounts.isEmpty();
    acc.statusText = "Local offline account (stored locally; mock)";
    acc.avatarColor = (m_accounts.size() % 2 == 0) ? "#72D6A0" : "#E99ABB";
    acc.lastUsed = "Just created";
    m_accounts.push_back(acc);
    m_activeAccountId = acc.id;
    saveSettings();
    emit accountsChanged();
}

void AppState::addMockMicrosoftAccount(const QString& username) {
    Account acc;
    acc.id = makeId("acc-ms-mock");
    acc.username = username.trimmed();
    acc.type = AccountType::Microsoft;
    acc.isDefault = false;
    acc.statusText = "Microsoft account (Mock — real OAuth not yet implemented)";
    acc.avatarColor = "#7EB6E8";
    acc.lastUsed = "Mock sign-in";
    m_accounts.push_back(acc);
    m_activeAccountId = acc.id;
    saveSettings();
    emit accountsChanged();
}

void AppState::renameAccount(const QString& id, const QString& newName) {
    for (auto& a : m_accounts) {
        if (a.id == id && a.type == AccountType::Local) {
            a.username = newName.trimmed();
            emit accountsChanged();
            return;
        }
    }
}

void AppState::removeAccount(const QString& id) {
    for (int i = 0; i < m_accounts.size(); ++i) {
        if (m_accounts[i].id == id) { m_accounts.removeAt(i); break; }
    }
    if (m_activeAccountId == id) {
        m_activeAccountId = m_accounts.isEmpty() ? "" : m_accounts.first().id;
    }
    saveSettings();
    emit accountsChanged();
}

void AppState::setDefaultAccount(const QString& id) {
    for (auto& a : m_accounts) a.isDefault = (a.id == id);
    m_activeAccountId = id;
    saveSettings();
    emit accountsChanged();
}

// ================= Real Persistent Profile Management =================

LaunchTarget* AppState::findTarget(const QString& id) {
    return m_profileRepo.findById(id);
}

const LaunchTarget* AppState::findTarget(const QString& id) const {
    return m_profileRepo.findById(id);
}

LaunchTarget* AppState::selectedTarget() {
    return m_profileRepo.findById(m_selectedTargetId);
}

const LaunchTarget* AppState::selectedTarget() const {
    return m_profileRepo.findById(m_selectedTargetId);
}

void AppState::setSelectedTarget(const QString& id) {
    if (!id.isEmpty() && !m_profileRepo.findById(id)) return;
    if (m_selectedTargetId == id) return;
    m_selectedTargetId = id;
    if (m_database.isOpen() && m_settings.rememberSelectedTarget) {
        m_database.setRelationValue("selected_launch_profile_id", id);
    }
    emit selectionChanged(id);
}

LaunchTarget* AppState::browseTargetProfile() {
    return m_profileRepo.findById(m_browseTargetId);
}

const LaunchTarget* AppState::browseTargetProfile() const {
    return m_profileRepo.findById(m_browseTargetId);
}

void AppState::setBrowseTargetProfileId(const QString& id) {
    if (!id.isEmpty() && !m_profileRepo.findById(id)) return;
    if (m_browseTargetId == id) return;
    m_browseTargetId = id;
    if (m_database.isOpen()) {
        m_database.setRelationValue("selected_browse_profile_id", id);
    }
    emit browseTargetChanged(id);
}

QString AppState::addInstance(const LaunchTarget& inst, QString* errorOut) {
    LaunchTarget copy = inst;
    if (copy.origin == ProfileOrigin::StandardVersion) {
        copy.origin = ProfileOrigin::CustomProfile;
    }
    return addProfile(copy, true, errorOut);
}

QString AppState::addProfile(const LaunchTarget& profile, bool selectAsLaunchTarget, QString* errorOut) {
    const QString newId = m_profileRepo.createProfile(profile, errorOut);
    if (newId.isEmpty()) return {};

    if (selectAsLaunchTarget || m_selectedTargetId.isEmpty()) {
        setSelectedTarget(newId);
    }
    if (m_browseTargetId.isEmpty()) {
        setBrowseTargetProfileId(newId);
    }
    return newId;
}

bool AppState::updateTarget(const LaunchTarget& updated, QString* errorOut) {
    const bool ok = m_profileRepo.updateProfile(updated, errorOut);
    if (ok) {
        if (updated.id == m_selectedTargetId) emit selectionChanged(updated.id);
        if (updated.id == m_browseTargetId) emit browseTargetChanged(updated.id);
    }
    return ok;
}

bool AppState::renameTarget(const QString& id, const QString& newName, QString* errorOut) {
    const bool ok = m_profileRepo.renameProfile(id, newName, errorOut);
    if (ok) {
        if (id == m_selectedTargetId) emit selectionChanged(id);
        if (id == m_browseTargetId) emit browseTargetChanged(id);
    }
    return ok;
}

bool AppState::setTargetIcon(const QString& id, const QString& iconKey, const QString& managedIconPath, QString* errorOut) {
    const bool ok = m_profileRepo.setProfileIcon(id, iconKey, managedIconPath, errorOut);
    if (ok) {
        if (id == m_selectedTargetId) emit selectionChanged(id);
        if (id == m_browseTargetId) emit browseTargetChanged(id);
    }
    return ok;
}

bool AppState::setTargetCover(const QString& id, const QString& coverKey, const QString& managedCoverPath, QString* errorOut) {
    const bool ok = m_profileRepo.setProfileCover(id, coverKey, managedCoverPath, errorOut);
    if (ok) {
        if (id == m_selectedTargetId) emit selectionChanged(id);
    }
    return ok;
}

QString AppState::duplicateInstance(const QString& id, const QString& newName, QString* errorOut) {
    return m_profileRepo.duplicateProfile(id, newName, errorOut);
}

bool AppState::removeTarget(const QString& id, bool deleteLocalFiles, QString* errorOut) {
    const bool ok = m_profileRepo.deleteProfile(id, deleteLocalFiles, errorOut);
    if (ok) {
        reconcileSelectionsAfterProfileRemoval(id);
    }
    return ok;
}

void AppState::reconcileSelectionsAfterProfileRemoval(const QString& removedId) {
    const QString fallbackId = m_profileRepo.profiles().isEmpty() ? QString() : m_profileRepo.profiles().first().id;
    if (m_selectedTargetId == removedId || (!m_selectedTargetId.isEmpty() && !m_profileRepo.findById(m_selectedTargetId))) {
        m_selectedTargetId = fallbackId;
        if (m_database.isOpen()) m_database.setRelationValue("selected_launch_profile_id", m_selectedTargetId);
        emit selectionChanged(m_selectedTargetId);
    }
    if (m_browseTargetId == removedId || (!m_browseTargetId.isEmpty() && !m_profileRepo.findById(m_browseTargetId))) {
        m_browseTargetId = fallbackId;
        if (m_database.isOpen()) m_database.setRelationValue("selected_browse_profile_id", m_browseTargetId);
        emit browseTargetChanged(m_browseTargetId);
    }
}

void AppState::cancelMockLaunch() {
    m_launchPhase = LaunchPhase::Idle;
    m_launchProgress = 0;
    m_launchStatusText = "Ready";
    emit launchStateChanged();
}

void AppState::stopMockRunningGame() {
    m_launchPhase = LaunchPhase::Idle;
    m_launchProgress = 0;
    m_launchStatusText = "Ready";
    emit launchStateChanged();
}

// ================= Browse Helpers (Remaining Mock Catalog) =================

bool AppState::isProjectCompatibleWithProfile(const LaunchTarget* profile, const ContentProject& project) const {
    if (!profile) return true;
    if (project.type == ContentType::Modpack) return true;
    const bool verOk = project.supportedMcVersions.isEmpty() || project.supportedMcVersions.contains(profile->mcVersion);
    if (project.type == ContentType::ResourcePack || project.type == ContentType::ShaderPack ||
        project.type == ContentType::DataPack || project.type == ContentType::WorldMap ||
        project.type == ContentType::TexturePack) {
        return verOk;
    }
    const bool loaderOk = project.supportedLoaders.isEmpty() || project.supportedLoaders.contains(loaderName(profile->loader));
    return verOk && loaderOk;
}

bool AppState::isProjectInstalledInProfile(const QString& profileId, const ContentProject& project, QString* installedVerOut) const {
    const auto* profile = m_profileRepo.findById(profileId);
    if (!profile) return false;

    if (project.type == ContentType::Mod) {
        for (const auto& m : profile->mods) {
            if (m.name.contains(project.name, Qt::CaseInsensitive)) {
                if (installedVerOut) *installedVerOut = m.version;
                return true;
            }
        }
    } else if (project.type == ContentType::ShaderPack) {
        for (const auto& p : profile->shaderPacks) {
            if (p.name.contains(project.name.left(12), Qt::CaseInsensitive)) {
                if (installedVerOut) *installedVerOut = p.version;
                return true;
            }
        }
    } else if (project.type == ContentType::ResourcePack) {
        for (const auto& p : profile->resourcePacks) {
            if (p.name.contains(project.name, Qt::CaseInsensitive)) {
                if (installedVerOut) *installedVerOut = p.version;
                return true;
            }
        }
    }
    return false;
}

void AppState::notifyProvidersChanged() { emit providersChanged(); }
void AppState::resetProvidersToDefault() {
    m_providers = MockData::createProviders();
    emit providersChanged();
}

void AppState::addTemplate(const TemplateItem& tpl) {
    TemplateItem copy = tpl;
    if (copy.id.isEmpty()) copy.id = makeId("tpl");
    copy.updatedAt = QDateTime::currentDateTime().toString("yyyy-MM-dd");
    m_templates.prepend(copy);
    emit templatesChanged();
}

void AppState::updateTemplate(const TemplateItem& tpl) {
    for (auto& x : m_templates) {
        if (x.id == tpl.id) {
            x = tpl;
            x.updatedAt = QDateTime::currentDateTime().toString("yyyy-MM-dd");
            emit templatesChanged();
            return;
        }
    }
}

void AppState::removeTemplate(const QString& id) {
    for (int i = 0; i < m_templates.size(); ++i) {
        if (m_templates[i].id == id) { m_templates.removeAt(i); emit templatesChanged(); return; }
    }
}

void AppState::duplicateTemplate(const QString& id) {
    for (const auto& x : m_templates) {
        if (x.id == id) {
            TemplateItem copy = x;
            copy.id = makeId("tpl");
            copy.name = x.name + " (Copy)";
            m_templates.prepend(copy);
            emit templatesChanged();
            return;
        }
    }
}

QString AppState::createPresetFromProfile(const QString& profileId, const QString& presetName, const QStringList& selectedModIds) {
    const auto* p = findTarget(profileId);
    if (!p) return {};
    TemplateItem tpl;
    tpl.id = makeId("tpl");
    tpl.name = presetName.trimmed().isEmpty() ? (p->name + " Preset") : presetName.trimmed();
    tpl.description = QString("Captured from profile '%1' (%2 %3).").arg(p->name, p->mcVersion, loaderName(p->loader));
    tpl.iconKey = p->iconKey;
    tpl.targetMcVersion = p->mcVersion;
    tpl.loader = p->loader;
    for (const auto& m : p->mods) {
        if (selectedModIds.isEmpty() || selectedModIds.contains(m.id)) tpl.includedMods << m.name;
    }
    for (const auto& rp : p->resourcePacks) tpl.resourcePacks << rp.name;
    for (const auto& sp : p->shaderPacks) tpl.shaderPacks << sp.name;
    for (const auto& dp : p->dataPacks) tpl.dataPacks << dp.name;
    tpl.compatibilitySummary = QString("Targets %1 %2").arg(loaderName(p->loader), p->mcVersion);
    addTemplate(tpl);
    return tpl.id;
}

// ================= Local Servers (Remaining Mock) =================

LocalServer* AppState::findServer(const QString& id) {
    for (auto& s : m_servers) if (s.id == id) return &s;
    return nullptr;
}

int AppState::runningServerCount() const {
    int count = 0;
    for (const auto& s : m_servers) {
        if (s.status == ServerStatus::Running || s.status == ServerStatus::Starting) ++count;
    }
    return count;
}

int AppState::totalAllocatedRunningServerRamMb() const {
    int total = 0;
    for (const auto& s : m_servers) {
        if (s.status == ServerStatus::Running || s.status == ServerStatus::Starting) total += s.ramAllocatedMb;
    }
    return total;
}

int AppState::totalRunningServerRamUsedMb() const {
    int total = 0;
    for (const auto& s : m_servers) {
        if (s.status == ServerStatus::Running || s.status == ServerStatus::Starting) total += s.ramUsedMb;
    }
    return total;
}

double AppState::totalRunningServerCpuPercent() const {
    double total = 0.0;
    for (const auto& s : m_servers) {
        if (s.status == ServerStatus::Running || s.status == ServerStatus::Starting) total += s.cpuPercent;
    }
    return qBound(0.0, total, 100.0);
}

void AppState::recordServerResourceSample(bool jitter) {
    static int tick = 0;
    ++tick;
    const int running = runningServerCount();
    ServerResourceSample smp;
    smp.runningServers = running;
    smp.ramAllocatedMb = totalAllocatedRunningServerRamMb();

    if (running > 0) {
        if (jitter) {
            for (auto& s : m_servers) {
                if (s.status == ServerStatus::Running) {
                    const double delta = std::sin(tick * 0.7 + s.port) * 2.2;
                    s.cpuPercent = qBound(4.0, 15.5 + delta + (s.onlinePlayers * 2.1), 85.0);
                    const int baseRam = qMin(s.ramAllocatedMb - 256, 1750 + s.onlinePlayers * 180);
                    s.ramUsedMb = qBound(512, baseRam + static_cast<int>(std::cos(tick * 0.5 + s.port) * 65), s.ramAllocatedMb);
                }
            }
        }
        smp.cpuPercent = totalRunningServerCpuPercent();
        smp.ramUsedMb = totalRunningServerRamUsedMb();
    }

    m_serverHistory.push_back(smp);
    while (m_serverHistory.size() > 36) m_serverHistory.removeFirst();
    emit serverMetricsUpdated();
}

bool AppState::canStartAnotherServer(const SystemProbeInfo& sys,
                                     int runningCount,
                                     ResourcePolicy policy,
                                     QString* reasonOut) const {
    if (policy == ResourcePolicy::MaxOneServer && runningCount >= 1) {
        if (reasonOut) *reasonOut = "Resource Policy is set to 'Maximum one server'.";
        return false;
    }
    if (policy == ResourcePolicy::MaxTwoServers && runningCount >= 2) {
        if (reasonOut) *reasonOut = "Resource Policy is set to 'Maximum two servers'.";
        return false;
    }
    if (policy == ResourcePolicy::Automatic) {
        const int usedByRunning = totalAllocatedRunningServerRamMb();
        if (runningCount >= 2 || (sys.availableRamMb - usedByRunning) < 2048) {
            if (reasonOut) {
                *reasonOut = QString("Automatic Resource Protection refused to start another server: %1 running (%2 MB allocated).")
                                 .arg(runningCount).arg(usedByRunning);
            }
            return false;
        }
    }
    return true;
}

QString AppState::addServer(const LocalServer& srv) {
    LocalServer copy = srv;
    if (copy.id.isEmpty()) copy.id = makeId("srv");
    if (copy.consoleLines.isEmpty()) {
        copy.consoleLines << QString("[%1] [Server thread/INFO]: Mock server '%2' created.").arg(nowTimeStr(), copy.name);
    }
    m_servers.prepend(copy);
    emit serversChanged();
    return copy.id;
}

void AppState::updateServer(const LocalServer& srv) {
    for (auto& s : m_servers) {
        if (s.id == srv.id) { s = srv; emit serversChanged(); return; }
    }
}

void AppState::duplicateServer(const QString& id) {
    auto* orig = findServer(id);
    if (!orig) return;
    LocalServer copy = *orig;
    copy.id = makeId("srv");
    copy.name = orig->name + " (Copy)";
    copy.status = ServerStatus::Stopped;
    copy.onlinePlayers = 0;
    copy.cpuPercent = 0.0;
    copy.ramUsedMb = 0;
    copy.port = orig->port + 1;
    m_servers.prepend(copy);
    emit serversChanged();
}

void AppState::removeServer(const QString& id) {
    for (int i = 0; i < m_servers.size(); ++i) {
        if (m_servers[i].id == id) { m_servers.removeAt(i); emit serversChanged(); return; }
    }
}

bool AppState::startServerMock(const QString& id, QString* refusalReason) {
    auto* s = findServer(id);
    if (!s || s->status == ServerStatus::Running) return true;
    QString reason;
    if (!canStartAnotherServer(m_systemInfo, runningServerCount(), m_settings.serverResourcePolicy, &reason)) {
        if (refusalReason) *refusalReason = reason;
        return false;
    }
    s->status = ServerStatus::Running;
    s->cpuPercent = 14.2;
    s->ramUsedMb = qMin(s->ramAllocatedMb, 1850);
    s->consoleLines << QString("[%1] [Server thread/INFO]: [MOCK] Server '%2' started.").arg(nowTimeStr(), s->name);
    recordServerResourceSample(false);
    emit serversChanged();
    return true;
}

void AppState::stopServerMock(const QString& id) {
    auto* s = findServer(id);
    if (!s) return;
    s->status = ServerStatus::Stopped;
    s->onlinePlayers = 0;
    s->cpuPercent = 0.0;
    s->ramUsedMb = 0;
    s->consoleLines << QString("[%1] [Server thread/INFO]: [MOCK] Server '%2' stopped.").arg(nowTimeStr(), s->name);
    recordServerResourceSample(false);
    emit serversChanged();
}

void AppState::restartServerMock(const QString& id) {
    stopServerMock(id);
    startServerMock(id);
}

void AppState::stopAllServersMock() {
    for (auto& s : m_servers) {
        if (s.status == ServerStatus::Running || s.status == ServerStatus::Starting) {
            s.status = ServerStatus::Stopped;
            s.onlinePlayers = 0;
            s.cpuPercent = 0.0;
            s.ramUsedMb = 0;
        }
    }
    recordServerResourceSample(false);
    emit serversChanged();
}

void AppState::appendServerConsoleCommand(const QString& id, const QString& cmd) {
    auto* s = findServer(id);
    if (!s || cmd.trimmed().isEmpty()) return;
    s->consoleLines << QString("[%1] [Console/CMD]: > %2").arg(nowTimeStr(), cmd.trimmed());
    s->consoleLines << QString("[%1] [Server thread/INFO]: [MOCK] Simulated response for '%2'.").arg(nowTimeStr(), cmd.trimmed());
    emit serversChanged();
}

// ================= Tasks, Backups, Logs =================

void AppState::addTask(const TaskItem& task) { m_tasks.prepend(task); emit tasksChanged(); }

void AppState::pauseOrResumeTask(const QString& id) {
    for (auto& t : m_tasks) {
        if (t.id == id) {
            if (t.state == TaskState::Active) { t.state = TaskState::Paused; t.speedText = "Paused"; t.etaText = "Paused"; }
            else if (t.state == TaskState::Paused || t.state == TaskState::Pending) { t.state = TaskState::Active; t.speedText = "9.6 MB/s"; t.etaText = "00:04"; }
            emit tasksChanged();
            return;
        }
    }
}

void AppState::cancelTask(const QString& id) {
    for (auto& t : m_tasks) {
        if (t.id == id) { t.state = TaskState::Cancelled; t.speedText = "—"; t.etaText = "Cancelled"; emit tasksChanged(); return; }
    }
}

void AppState::retryTask(const QString& id) {
    for (auto& t : m_tasks) {
        if (t.id == id) { t.state = TaskState::Active; t.progress = 25; t.speedText = "6.2 MB/s"; t.etaText = "00:05"; t.errorDetails.clear(); emit tasksChanged(); return; }
    }
}

void AppState::clearCompletedTasks() {
    QVector<TaskItem> remaining;
    for (const auto& t : m_tasks) {
        if (t.state != TaskState::Completed && t.state != TaskState::Cancelled) remaining.push_back(t);
    }
    m_tasks = remaining;
    emit tasksChanged();
}

int AppState::activeTaskCount() const {
    int c = 0;
    for (const auto& t : m_tasks) if (t.state == TaskState::Active || t.state == TaskState::Pending) ++c;
    return c;
}

void AppState::addBackup(const BackupItem& b) {
    BackupItem copy = b;
    if (copy.id.isEmpty()) copy.id = makeId("bk");
    if (copy.createdAt.isEmpty()) copy.createdAt = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm");
    m_backups.prepend(copy);
    emit backupsChanged();
}

void AppState::removeBackup(const QString& id) {
    for (int i = 0; i < m_backups.size(); ++i) {
        if (m_backups[i].id == id) { m_backups.removeAt(i); emit backupsChanged(); return; }
    }
}

void AppState::addLog(LogSeverity sev, const QString& source, const QString& message) {
    m_logs.push_back({nowTimeStr(), sev, source, message});
    emit logsChanged();
}

void AppState::clearLogs() {
    m_logs.clear();
    emit logsChanged();
}

} // namespace hiko
