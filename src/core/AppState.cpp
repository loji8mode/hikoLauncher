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

AppState::AppState(QObject* parent) : QObject(parent) {
    m_systemInfo = MockData::probeSystemReadOnly();
    m_javaRuntimes = MockData::detectJavaRuntimesReadOnly();
    m_accounts = MockData::createAccounts();
    m_targets = MockData::createLaunchTargets();
    m_contentProjects = MockData::createContentProjects();
    m_providers = MockData::createProviders();
    m_templates = MockData::createTemplates();
    m_servers = MockData::createLocalServers();
    m_tasks = MockData::createTasks();
    m_backups = MockData::createBackups();
    m_logs = MockData::createInitialLogs();

    if (!m_javaRuntimes.isEmpty()) {
        for (const auto& j : m_javaRuntimes) {
            if (j.isDefault) { m_settings.defaultJavaPath = j.path; break; }
        }
    }
    m_settings.useGameMode = m_systemInfo.hasGameMode;
    m_settings.zeroTierEnabled = m_systemInfo.hasZeroTier;

    m_activeAccountId = m_accounts.isEmpty() ? "" : m_accounts.first().id;
    m_selectedTargetId = m_targets.isEmpty() ? "" : m_targets.first().id;

    loadSettings();

    m_launchTimer.setInterval(260);
    connect(&m_launchTimer, &QTimer::timeout, this, [this]() {
        if (m_launchPhase != LaunchPhase::Preparing && m_launchPhase != LaunchPhase::Launching) {
            m_launchTimer.stop();
            return;
        }
        m_launchProgress += 20;
        if (m_launchProgress == 20) {
            m_launchStatusText = "Preparing: Checking Java runtime & profile...";
        } else if (m_launchProgress == 40) {
            m_launchStatusText = "Preparing: Verifying libraries & assets (mock)...";
        } else if (m_launchProgress == 60) {
            m_launchStatusText = "Preparing: Loading mod configuration (mock)...";
        } else if (m_launchProgress == 80) {
            m_launchPhase = LaunchPhase::Launching;
            m_launchStatusText = "Launching: Starting simulated Minecraft session...";
        } else if (m_launchProgress >= 100) {
            m_launchTimer.stop();
            m_launchProgress = 100;
            m_launchPhase = LaunchPhase::Running;
            if (auto* t = selectedTarget()) {
                t->running = true;
                t->lastPlayed = "Just now (Mock)";
                m_launchStatusText = QString("Running: %1 (Mock Session)").arg(t->name);
                addLog(LogSeverity::Info, "Minecraft",
                       QString("[MOCK] Simulated game session started for '%1' (%2 %3) as '%4'. Real launch backend not yet wired.")
                           .arg(t->name, t->mcVersion, loaderName(t->loader),
                                activeAccount() ? activeAccount()->username : "None"));
            }
            emit targetsChanged();
        }
        emit launchStateChanged();
    });

    // Seed realistic recent server-only resource usage history (24 samples)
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
    // Strictly isolated dev settings namespace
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

    if (m_settings.rememberSelectedAccount) {
        const QString savedAcc = s.value("state/activeAccountId").toString();
        for (const auto& a : m_accounts) {
            if (a.id == savedAcc) { m_activeAccountId = savedAcc; break; }
        }
    }
    if (m_settings.rememberSelectedTarget) {
        const QString savedTarget = s.value("state/selectedTargetId").toString();
        if (findTarget(savedTarget)) m_selectedTargetId = savedTarget;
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

    s.setValue("state/activeAccountId", m_activeAccountId);
    s.setValue("state/selectedTargetId", m_selectedTargetId);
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
    addLog(LogSeverity::Info, "Launcher",
           offline ? "Switched to Offline Mode (simulated). Installed versions, instances, local accounts, and local servers remain accessible."
                   : "Switched to Online Mode (mock data).");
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
    acc.statusText = "Local offline account (stored locally; offline / compatible servers only)";
    acc.avatarColor = (m_accounts.size() % 2 == 0) ? "#72D6A0" : "#E99ABB";
    acc.lastUsed = "Just created";
    m_accounts.push_back(acc);
    m_activeAccountId = acc.id;
    addLog(LogSeverity::Info, "Launcher", QString("Created local offline profile '%1'.").arg(acc.username));
    saveSettings();
    emit accountsChanged();
}

void AppState::addMockMicrosoftAccount(const QString& username) {
    Account acc;
    acc.id = makeId("acc-ms-mock");
    acc.username = username.trimmed();
    acc.type = AccountType::Microsoft;
    acc.isDefault = false;
    acc.statusText = "Microsoft account (GUI Mock — no real auth token stored)";
    acc.avatarColor = "#7EB6E8";
    acc.lastUsed = "Mock sign-in";
    m_accounts.push_back(acc);
    m_activeAccountId = acc.id;
    addLog(LogSeverity::Info, "Launcher", QString("Added mock Microsoft account '%1' (real MSA OAuth planned).").arg(acc.username));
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
        if (m_accounts[i].id == id) {
            m_accounts.removeAt(i);
            break;
        }
    }
    if (m_activeAccountId == id) {
        m_activeAccountId = m_accounts.isEmpty() ? "" : m_accounts.first().id;
    }
    saveSettings();
    emit accountsChanged();
}

void AppState::setDefaultAccount(const QString& id) {
    for (auto& a : m_accounts) {
        a.isDefault = (a.id == id);
    }
    m_activeAccountId = id;
    saveSettings();
    emit accountsChanged();
}

LaunchTarget* AppState::selectedTarget() {
    return findTarget(m_selectedTargetId);
}

const LaunchTarget* AppState::selectedTarget() const {
    for (const auto& t : m_targets) {
        if (t.id == m_selectedTargetId) return &t;
    }
    return m_targets.isEmpty() ? nullptr : &m_targets.first();
}

LaunchTarget* AppState::findTarget(const QString& id) {
    for (auto& t : m_targets) {
        if (t.id == id) return &t;
    }
    return nullptr;
}

void AppState::setSelectedTarget(const QString& id) {
    if (!findTarget(id)) return;
    m_selectedTargetId = id;
    if (m_launchPhase == LaunchPhase::Error) {
        m_launchPhase = LaunchPhase::Idle;
        m_launchErrorText.clear();
        m_launchStatusText = "Ready (GUI Prototype)";
        emit launchStateChanged();
    }
    saveSettings();
    emit selectionChanged(id);
}

QString AppState::addInstance(const LaunchTarget& inst) {
    LaunchTarget copy = inst;
    copy.isInstance = true;
    if (copy.origin == ProfileOrigin::StandardVersion) {
        copy.origin = ProfileOrigin::CustomProfile;
    }
    return addProfile(copy);
}

QString AppState::addProfile(const LaunchTarget& profile) {
    LaunchTarget copy = profile;
    if (copy.id.isEmpty()) {
        const QString pfx = (copy.origin == ProfileOrigin::Modpack)
                                ? "pack"
                                : (copy.origin == ProfileOrigin::StandardVersion ? "ver" : "inst");
        copy.id = makeId(pfx);
    }
    if (copy.coverKey.isEmpty()) {
        if (copy.loader == LoaderType::Fabric) copy.coverKey = "fabric_loom";
        else if (copy.loader == LoaderType::Forge) copy.coverKey = "classic_forge";
        else if (copy.loader == LoaderType::NeoForge) copy.coverKey = "create_gears";
        else copy.coverKey = "vanilla_plains";
    }
    if (copy.sourceMetadata.isEmpty()) {
        copy.sourceMetadata = profileOriginName(copy.origin);
    }
    m_targets.prepend(copy);
    m_selectedTargetId = copy.id;
    addLog(LogSeverity::Info, "Launcher",
           QString("[MOCK] Created profile '%1' (%2 %3, %4).")
               .arg(copy.name, copy.mcVersion, loaderName(copy.loader), profileOriginName(copy.origin)));
    saveSettings();
    emit targetsChanged();
    emit selectionChanged(copy.id);
    return copy.id;
}

void AppState::updateTarget(const LaunchTarget& updated) {
    for (auto& t : m_targets) {
        if (t.id == updated.id) {
            t = updated;
            emit targetsChanged();
            if (t.id == m_selectedTargetId) emit selectionChanged(t.id);
            return;
        }
    }
}

void AppState::renameTarget(const QString& id, const QString& newName) {
    const QString trimmed = newName.trimmed();
    if (trimmed.isEmpty()) return;
    if (auto* t = findTarget(id)) {
        t->name = trimmed;
        addLog(LogSeverity::Info, "Launcher", QString("[MOCK] Renamed profile to '%1'.").arg(trimmed));
        emit targetsChanged();
        if (id == m_selectedTargetId) emit selectionChanged(id);
    }
}

void AppState::setTargetIcon(const QString& id, const QString& iconKey) {
    if (auto* t = findTarget(id)) {
        t->iconKey = iconKey;
        emit targetsChanged();
        if (id == m_selectedTargetId) emit selectionChanged(id);
    }
}

void AppState::setTargetCover(const QString& id, const QString& coverKey, const QString& coverPath) {
    if (auto* t = findTarget(id)) {
        if (!coverKey.isEmpty()) t->coverKey = coverKey;
        t->coverImagePath = coverPath;
        addLog(LogSeverity::Info, "Launcher", QString("[MOCK] Updated cover for '%1'.").arg(t->name));
        emit targetsChanged();
        if (id == m_selectedTargetId) emit selectionChanged(id);
    }
}

void AppState::duplicateInstance(const QString& id) {
    auto* orig = findTarget(id);
    if (!orig) return;
    LaunchTarget copy = *orig;
    copy.id = makeId("inst");
    copy.name = orig->name + " (Copy)";
    copy.isInstance = true;
    if (copy.origin == ProfileOrigin::StandardVersion) {
        copy.origin = ProfileOrigin::CustomProfile;
    }
    copy.running = false;
    copy.lastPlayed = "Never";
    m_targets.prepend(copy);
    addLog(LogSeverity::Info, "Launcher", QString("[MOCK] Duplicated profile '%1' -> '%2'.").arg(orig->name, copy.name));
    emit targetsChanged();
}

void AppState::removeTarget(const QString& id) {
    for (int i = 0; i < m_targets.size(); ++i) {
        if (m_targets[i].id == id) {
            if (m_targets[i].isInstance || m_targets[i].origin != ProfileOrigin::StandardVersion) {
                addLog(LogSeverity::Info, "Launcher", QString("[MOCK] Removed profile '%1'.").arg(m_targets[i].name));
                m_targets.removeAt(i);
            } else {
                // Ordinary version: uninstall rather than deleting from version catalog
                m_targets[i].installed = false;
                m_targets[i].sizeText = "Available";
                addLog(LogSeverity::Info, "Launcher", QString("[MOCK] Uninstalled version '%1'.").arg(m_targets[i].name));
            }
            break;
        }
    }
    if (!findTarget(m_selectedTargetId) && !m_targets.isEmpty()) {
        m_selectedTargetId = m_targets.first().id;
        emit selectionChanged(m_selectedTargetId);
    }
    saveSettings();
    emit targetsChanged();
}

void AppState::installTargetMock(const QString& id) {
    auto* t = findTarget(id);
    if (!t) return;
    t->installed = true;
    if (t->sizeText == "Available" || t->sizeText == "Not installed") {
        t->sizeText = "320 MB (Mock)";
    }
    addTask({makeId("task"), QString("Install %1 (Mock)").arg(t->name), t->name, "Install",
             TaskState::Completed, 100, "—", "320 MB", "320 MB", "Done", ""});
    addLog(LogSeverity::Info, "Launcher",
           QString("[MOCK] Marked '%1' as installed in prototype data (no real files downloaded).").arg(t->name));
    emit targetsChanged();
    if (t->id == m_selectedTargetId) emit selectionChanged(t->id);
}

bool AppState::isProjectCompatibleWithProfile(const LaunchTarget* profile, const ContentProject& project) const {
    if (!profile) return true;
    if (project.type == ContentType::Modpack) return true; // Modpacks create their own independent profile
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
    const LaunchTarget* profile = nullptr;
    for (const auto& t : m_targets) {
        if (t.id == profileId) { profile = &t; break; }
    }
    if (!profile) return false;

    if (project.type == ContentType::Mod) {
        for (const auto& m : profile->mods) {
            if (m.name.compare(project.name, Qt::CaseInsensitive) == 0 || m.id == project.canonicalId) {
                if (installedVerOut) *installedVerOut = m.version;
                return true;
            }
        }
    } else if (project.type == ContentType::ShaderPack) {
        for (const auto& p : profile->shaderPacks) {
            if (p.name.contains(project.name.left(12), Qt::CaseInsensitive) || project.name.contains(p.name, Qt::CaseInsensitive)) {
                if (installedVerOut) *installedVerOut = p.version;
                return true;
            }
        }
    } else if (project.type == ContentType::ResourcePack) {
        for (const auto& p : profile->resourcePacks) {
            if (p.name.compare(project.name, Qt::CaseInsensitive) == 0) {
                if (installedVerOut) *installedVerOut = p.version;
                return true;
            }
        }
    } else if (project.type == ContentType::DataPack) {
        for (const auto& p : profile->dataPacks) {
            if (p.name.compare(project.name, Qt::CaseInsensitive) == 0) {
                if (installedVerOut) *installedVerOut = p.version;
                return true;
            }
        }
    } else if (project.type == ContentType::TexturePack) {
        for (const auto& p : profile->texturePacks) {
            if (p.name.compare(project.name, Qt::CaseInsensitive) == 0) {
                if (installedVerOut) *installedVerOut = p.version;
                return true;
            }
        }
    } else if (project.type == ContentType::WorldMap) {
        for (const auto& w : profile->worlds) {
            if (w.name.compare(project.name, Qt::CaseInsensitive) == 0) {
                if (installedVerOut) *installedVerOut = w.mcVersion;
                return true;
            }
        }
    }
    return false;
}

QString AppState::installContentToProfile(const QString& profileId,
                                          const ContentProject& project,
                                          const QString& source,
                                          const QString& version) {
    const QString useSource = source.isEmpty() ? project.primarySource : source;
    const QString useVer = version.isEmpty() ? project.latestVersion : version;

    // Ready-made modpacks always create a new independent profile in Home / Play
    if (project.type == ContentType::Modpack) {
        LaunchTarget pack;
        pack.name = project.name;
        pack.isInstance = true;
        pack.origin = ProfileOrigin::Modpack;
        pack.mcVersion = project.supportedMcVersions.isEmpty() ? "1.21.4" : project.supportedMcVersions.first();
        pack.category = VersionCategory::Modded;
        const QString ldrStr = project.supportedLoaders.isEmpty() ? "Fabric" : project.supportedLoaders.first();
        if (ldrStr == "Forge") { pack.loader = LoaderType::Forge; pack.loaderVersion = "47.3.12"; pack.iconKey = "forge"; pack.coverKey = "classic_forge"; }
        else if (ldrStr == "NeoForge") { pack.loader = LoaderType::NeoForge; pack.loaderVersion = "21.1.124"; pack.iconKey = "neoforge"; pack.coverKey = "create_gears"; }
        else { pack.loader = LoaderType::Fabric; pack.loaderVersion = "0.16.10"; pack.iconKey = "emerald"; pack.coverKey = "emerald_forest"; }
        pack.installed = true;
        pack.groupName = "Modpacks";
        pack.sourceMetadata = QString("%1 Modpack • v%2").arg(useSource, useVer);
        pack.description = project.summary;
        pack.lastPlayed = "Never";
        pack.sizeText = "480 MB (Mock)";
        pack.installPath = "~/.local/share/hikoLauncher-dev/instances/" + pack.name.toLower().replace(' ', '-');
        pack.mods.push_back({makeId("m"), "Sodium", "sodium-pack.jar", "0.6.9", "0.6.9", "jellysquid3",
                             "Bundled optimization mod", useSource, true, ModSide::Client, CompatState::Compatible, {}, "", "1.4 MB", "#72D6A0"});
        pack.mods.push_back({makeId("m"), "Lithium", "lithium-pack.jar", "0.14.8", "0.14.8", "jellysquid3",
                             "Bundled performance mod", useSource, true, ModSide::Both, CompatState::Compatible, {}, "", "748 KB", "#72D6A0"});
        const QString newId = addProfile(pack);
        addTask({makeId("task"), QString("Install Modpack %1 (Mock)").arg(project.name), pack.name, "Install",
                 TaskState::Completed, 100, "—", "14.2 MB", "14.2 MB", "Done", ""});
        return newId;
    }

    auto* profile = findTarget(profileId);
    if (!profile) return {};

    if (project.type == ContentType::Mod) {
        bool updatedExisting = false;
        for (auto& m : profile->mods) {
            if (m.name.compare(project.name, Qt::CaseInsensitive) == 0) {
                m.version = useVer;
                m.latestVersion = project.latestVersion;
                m.compat = CompatState::Compatible;
                updatedExisting = true;
                break;
            }
        }
        if (!updatedExisting) {
            ModItem item;
            item.id = makeId("m");
            item.name = project.name;
            item.fileName = project.name.toLower().replace(' ', '-') + "-" + useVer + ".jar";
            item.version = useVer;
            item.latestVersion = project.latestVersion;
            item.author = project.author;
            item.description = project.summary;
            item.source = useSource;
            item.enabled = true;
            item.side = project.side;
            item.compat = CompatState::Compatible;
            item.dependencies = project.requiredDependencies;
            item.sizeText = "1.2 MB";
            item.iconColor = project.iconColor;
            profile->mods.prepend(item);
        }
    } else if (project.type == ContentType::ShaderPack) {
        bool found = false;
        for (auto& p : profile->shaderPacks) {
            if (p.name.contains(project.name.left(12), Qt::CaseInsensitive) || project.name.contains(p.name, Qt::CaseInsensitive)) {
                p.version = useVer; p.latestVersion = project.latestVersion; p.compat = CompatState::Compatible; found = true; break;
            }
        }
        if (!found) {
            profile->shaderPacks.prepend({makeId("sp"), project.name, useVer, project.latestVersion, project.author,
                                          "ShaderPack", useSource, true, CompatState::Compatible, "620 KB", "Iris / OptiFine"});
        }
    } else if (project.type == ContentType::ResourcePack) {
        bool found = false;
        for (auto& p : profile->resourcePacks) {
            if (p.name.compare(project.name, Qt::CaseInsensitive) == 0) {
                p.version = useVer; p.latestVersion = project.latestVersion; p.compat = CompatState::Compatible; found = true; break;
            }
        }
        if (!found) {
            profile->resourcePacks.prepend({makeId("rp"), project.name, useVer, project.latestVersion, project.author,
                                            "ResourcePack", useSource, true, CompatState::Compatible, "2.4 MB",
                                            QString("Compatible (%1)").arg(profile->mcVersion)});
        }
    } else if (project.type == ContentType::DataPack) {
        profile->dataPacks.prepend({makeId("dp"), project.name, useVer, project.latestVersion, project.author,
                                    "DataPack", useSource, true, CompatState::Compatible, "1.8 MB", profile->mcVersion});
    } else if (project.type == ContentType::TexturePack) {
        profile->texturePacks.prepend({makeId("tp"), project.name, useVer, project.latestVersion, project.author,
                                       "TexturePack", useSource, true, CompatState::Compatible, "4.1 MB", "Classic Format"});
    } else if (project.type == ContentType::WorldMap) {
        profile->worlds.prepend({makeId("w"), project.name, project.name.toLower().replace(' ', '_'), profile->mcVersion,
                                 "Just installed", "24.8 MB", "Survival", QString("Matches %1").arg(profile->mcVersion), "0"});
    }

    addTask({makeId("task"), QString("Install %1 (%2) [Mock]").arg(project.name, useVer), profile->name, "Download",
             TaskState::Completed, 100, "—", "1.4 MB", "1.4 MB", "Done", ""});
    addLog(LogSeverity::Info, "Launcher",
           QString("[MOCK] Installed '%1' (%2 from %3) into '%4' (%5 %6 preserved).")
               .arg(project.name, useVer, useSource, profile->name, profile->mcVersion, loaderName(profile->loader)));
    emit targetsChanged();
    return profile->id;
}

void AppState::toggleInstalledContent(const QString& profileId, ContentType type, const QString& itemId) {
    auto* p = findTarget(profileId);
    if (!p) return;
    if (type == ContentType::Mod) {
        for (auto& m : p->mods) if (m.id == itemId) { m.enabled = !m.enabled; break; }
    } else {
        auto* list = (type == ContentType::ShaderPack) ? &p->shaderPacks
                   : (type == ContentType::ResourcePack) ? &p->resourcePacks
                   : (type == ContentType::DataPack) ? &p->dataPacks
                   : &p->texturePacks;
        for (auto& it : *list) if (it.id == itemId) { it.enabled = !it.enabled; break; }
    }
    emit targetsChanged();
}

void AppState::removeInstalledContent(const QString& profileId, ContentType type, const QString& itemId) {
    auto* p = findTarget(profileId);
    if (!p) return;
    if (type == ContentType::Mod) {
        for (int i = 0; i < p->mods.size(); ++i) if (p->mods[i].id == itemId) { p->mods.removeAt(i); break; }
    } else if (type == ContentType::WorldMap) {
        for (int i = 0; i < p->worlds.size(); ++i) if (p->worlds[i].id == itemId) { p->worlds.removeAt(i); break; }
    } else {
        auto* list = (type == ContentType::ShaderPack) ? &p->shaderPacks
                   : (type == ContentType::ResourcePack) ? &p->resourcePacks
                   : (type == ContentType::DataPack) ? &p->dataPacks
                   : &p->texturePacks;
        for (int i = 0; i < list->size(); ++i) if ((*list)[i].id == itemId) { list->removeAt(i); break; }
    }
    emit targetsChanged();
}

bool AppState::updateInstalledContentMock(const QString& profileId, ContentType type, const QString& itemId) {
    auto* p = findTarget(profileId);
    if (!p) return false;
    if (type == ContentType::Mod) {
        for (auto& m : p->mods) {
            if (m.id == itemId && (m.compat == CompatState::UpdateAvailable || m.version != m.latestVersion)) {
                const QString oldV = m.version;
                m.version = m.latestVersion;
                m.compat = CompatState::Compatible;
                addLog(LogSeverity::Info, "Launcher",
                       QString("[MOCK] Updated mod '%1' (%2 -> %3) for '%4' (strictly preserved %5 %6).")
                           .arg(m.name, oldV, m.version, p->name, p->mcVersion, loaderName(p->loader)));
                addTask({makeId("task"), QString("Update %1 -> %2 (Mock)").arg(m.name, m.version), p->name, "Install",
                         TaskState::Completed, 100, "—", m.sizeText, m.sizeText, "Done", ""});
                emit targetsChanged();
                return true;
            }
        }
    } else {
        auto* list = (type == ContentType::ShaderPack) ? &p->shaderPacks
                   : (type == ContentType::ResourcePack) ? &p->resourcePacks
                   : (type == ContentType::DataPack) ? &p->dataPacks
                   : &p->texturePacks;
        for (auto& it : *list) {
            if (it.id == itemId && (it.compat == CompatState::UpdateAvailable || (!it.latestVersion.isEmpty() && it.version != it.latestVersion))) {
                const QString oldV = it.version;
                it.version = it.latestVersion;
                it.compat = CompatState::Compatible;
                addLog(LogSeverity::Info, "Launcher",
                       QString("[MOCK] Updated '%1' (%2 -> %3) for '%4' (%5 %6 preserved).")
                           .arg(it.name, oldV, it.version, p->name, p->mcVersion, loaderName(p->loader)));
                emit targetsChanged();
                return true;
            }
        }
    }
    return false;
}

int AppState::updateAllCompatibleContentMock(const QString& profileId, ContentType type) {
    auto* p = findTarget(profileId);
    if (!p) return 0;
    int count = 0;
    if (type == ContentType::Mod) {
        for (auto& m : p->mods) {
            if (m.compat == CompatState::UpdateAvailable) {
                m.version = m.latestVersion;
                m.compat = CompatState::Compatible;
                ++count;
            }
        }
    } else {
        auto* list = (type == ContentType::ShaderPack) ? &p->shaderPacks
                   : (type == ContentType::ResourcePack) ? &p->resourcePacks
                   : (type == ContentType::DataPack) ? &p->dataPacks
                   : &p->texturePacks;
        for (auto& it : *list) {
            if (it.compat == CompatState::UpdateAvailable && !it.latestVersion.isEmpty()) {
                it.version = it.latestVersion;
                it.compat = CompatState::Compatible;
                ++count;
            }
        }
    }
    if (count > 0) {
        addLog(LogSeverity::Info, "Launcher",
               QString("[MOCK] Bulk-updated %1 compatible item(s) in '%2' (Minecraft %3 %4 preserved).")
                   .arg(count).arg(p->name, p->mcVersion, loaderName(p->loader)));
        emit targetsChanged();
    }
    return count;
}

void AppState::changeInstalledContentVersionMock(const QString& profileId, ContentType type, const QString& itemId, const QString& newVersion) {
    auto* p = findTarget(profileId);
    if (!p || newVersion.trimmed().isEmpty()) return;
    if (type == ContentType::Mod) {
        for (auto& m : p->mods) {
            if (m.id == itemId) {
                m.version = newVersion;
                m.compat = (m.version == m.latestVersion) ? CompatState::Compatible : CompatState::UpdateAvailable;
                addLog(LogSeverity::Info, "Launcher",
                       QString("[MOCK] Switched '%1' to version %2 in '%3' (%4 %5 preserved).")
                           .arg(m.name, newVersion, p->name, p->mcVersion, loaderName(p->loader)));
                emit targetsChanged();
                return;
            }
        }
    } else {
        auto* list = (type == ContentType::ShaderPack) ? &p->shaderPacks
                   : (type == ContentType::ResourcePack) ? &p->resourcePacks
                   : (type == ContentType::DataPack) ? &p->dataPacks
                   : &p->texturePacks;
        for (auto& it : *list) {
            if (it.id == itemId) {
                it.version = newVersion;
                it.compat = (it.version == it.latestVersion) ? CompatState::Compatible : CompatState::UpdateAvailable;
                emit targetsChanged();
                return;
            }
        }
    }
}

int AppState::applyPresetToProfileMock(const QString& presetId, const QString& profileId) {
    auto* p = findTarget(profileId);
    if (!p) return 0;
    const TemplateItem* tpl = nullptr;
    for (const auto& t : m_templates) {
        if (t.id == presetId) { tpl = &t; break; }
    }
    if (!tpl) return 0;

    int added = 0;
    for (const auto& mName : tpl->includedMods) {
        bool exists = false;
        for (const auto& existing : p->mods) {
            if (mName.startsWith(existing.name, Qt::CaseInsensitive)) { exists = true; break; }
        }
        if (!exists) {
            p->mods.prepend({makeId("m-pre"), mName, mName.toLower().replace(' ', '-') + ".jar",
                             "Preset", "Preset", "Preset", "Added from preset '" + tpl->name + "'",
                             "Preset", true, ModSide::Both, CompatState::Compatible, {}, "", "1.1 MB", "#72D6A0"});
            ++added;
        }
    }
    for (const auto& rp : tpl->resourcePacks) {
        bool exists = false;
        for (const auto& existing : p->resourcePacks) if (rp.startsWith(existing.name, Qt::CaseInsensitive)) exists = true;
        if (!exists) {
            p->resourcePacks.prepend({makeId("rp-pre"), rp, "Preset", "Preset", "Preset", "ResourcePack", "Preset", true, CompatState::Compatible, "1.5 MB", p->mcVersion});
            ++added;
        }
    }
    for (const auto& sp : tpl->shaderPacks) {
        bool exists = false;
        for (const auto& existing : p->shaderPacks) if (sp.startsWith(existing.name, Qt::CaseInsensitive)) exists = true;
        if (!exists) {
            p->shaderPacks.prepend({makeId("sp-pre"), sp, "Preset", "Preset", "Preset", "ShaderPack", "Preset", true, CompatState::Compatible, "600 KB", "Iris"});
            ++added;
        }
    }
    addLog(LogSeverity::Info, "Launcher",
           QString("[MOCK] Applied preset '%1' to '%2' (+%3 items, MC %4 %5 preserved).")
               .arg(tpl->name, p->name).arg(added).arg(p->mcVersion, loaderName(p->loader)));
    emit targetsChanged();
    return added;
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
        if (selectedModIds.isEmpty() || selectedModIds.contains(m.id)) {
            tpl.includedMods << QString("%1 %2").arg(m.name, m.version);
        }
    }
    for (const auto& rp : p->resourcePacks) tpl.resourcePacks << QString("%1 %2").arg(rp.name, rp.version);
    for (const auto& sp : p->shaderPacks) tpl.shaderPacks << QString("%1 %2").arg(sp.name, sp.version);
    for (const auto& dp : p->dataPacks) tpl.dataPacks << QString("%1 %2").arg(dp.name, dp.version);
    tpl.compatibilitySummary = QString("Compatible with %1 %2").arg(loaderName(p->loader), p->mcVersion);
    addTemplate(tpl);
    return tpl.id;
}

void AppState::startMockLaunch() {
    auto* t = selectedTarget();
    if (!t) return;
    if (!t->installed) {
        installTargetMock(t->id);
        return;
    }
    if (m_launchPhase == LaunchPhase::Preparing) return;
    m_launchPhase = LaunchPhase::Preparing;
    m_launchProgress = 5;
    m_launchErrorText.clear();
    m_launchStatusText = QString("Mock Launch: Preparing %1...").arg(t->name);
    emit launchStateChanged();
    m_launchTimer.start();
}

void AppState::cancelMockLaunch() {
    m_launchTimer.stop();
    m_launchPhase = LaunchPhase::Idle;
    m_launchProgress = 0;
    m_launchStatusText = "Launch preparation cancelled by user.";
    addLog(LogSeverity::Warning, "Minecraft", "Mock launch preparation cancelled.");
    emit launchStateChanged();
}

void AppState::stopMockRunningGame() {
    m_launchTimer.stop();
    if (auto* t = selectedTarget()) {
        t->running = false;
    }
    m_launchPhase = LaunchPhase::Idle;
    m_launchProgress = 0;
    m_launchStatusText = "Simulated session stopped. Ready.";
    addLog(LogSeverity::Info, "Minecraft", "[MOCK] Simulated Minecraft session stopped cleanly.");
    emit targetsChanged();
    emit launchStateChanged();
}

void AppState::triggerMockLaunchError() {
    m_launchTimer.stop();
    m_launchPhase = LaunchPhase::Error;
    m_launchProgress = 0;
    m_launchErrorText = "Simulated Launch Error: Missing required dependency 'Balm >= 21.4.0' for mod 'Waystones 21.4.2'. Open Edit -> Mods or View Logs for deterministic diagnostics.";
    m_launchStatusText = "Launch failed (Simulated error preview)";
    addLog(LogSeverity::Error, "Minecraft", m_launchErrorText);
    emit launchStateChanged();
}

void AppState::notifyProvidersChanged() {
    emit providersChanged();
}

void AppState::resetProvidersToDefault() {
    m_providers = MockData::createProviders();
    addLog(LogSeverity::Info, "Launcher", "Reset content source providers to defaults.");
    emit providersChanged();
}

void AppState::addTemplate(const TemplateItem& tpl) {
    TemplateItem copy = tpl;
    if (copy.id.isEmpty()) copy.id = makeId("tpl");
    copy.updatedAt = QDateTime::currentDateTime().toString("yyyy-MM-dd");
    m_templates.prepend(copy);
    addLog(LogSeverity::Info, "Launcher", QString("[MOCK] Created template '%1'.").arg(copy.name));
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
        if (m_templates[i].id == id) {
            m_templates.removeAt(i);
            emit templatesChanged();
            return;
        }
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

LocalServer* AppState::findServer(const QString& id) {
    for (auto& s : m_servers) {
        if (s.id == id) return &s;
    }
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
    } else {
        smp.cpuPercent = 0.0;
        smp.ramUsedMb = 0;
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
        if (reasonOut) *reasonOut = "Resource Policy is set to 'Maximum one server'. Stop an active server or adjust the policy in Settings -> Local Servers.";
        return false;
    }
    if (policy == ResourcePolicy::MaxTwoServers && runningCount >= 2) {
        if (reasonOut) *reasonOut = "Resource Policy is set to 'Maximum two servers'.";
        return false;
    }
    if (policy == ResourcePolicy::Automatic) {
        const int usedByRunning = totalAllocatedRunningServerRamMb();
        // Keep at least 3 GB headroom for OS + Minecraft client on 16 GB machine
        if (runningCount >= 2 || (sys.availableRamMb - usedByRunning) < 2048) {
            if (reasonOut) {
                *reasonOut = QString("Automatic Resource Protection refused to start another server: %1 server(s) already running (%2 MB allocated), leaving limited memory headroom on this system (%3 MB total RAM, %4 cores).")
                                 .arg(runningCount)
                                 .arg(usedByRunning)
                                 .arg(sys.totalRamMb)
                                 .arg(sys.cpuCores);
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
        copy.consoleLines << QString("[%1] [Server thread/INFO]: Mock server '%2' created (not started).").arg(nowTimeStr(), copy.name);
    }
    m_servers.prepend(copy);
    addLog(LogSeverity::Info, "Server", QString("[MOCK] Created local server '%1' (%2 %3).").arg(copy.name, copy.mcVersion, loaderName(copy.loader)));
    emit serversChanged();
    return copy.id;
}

void AppState::updateServer(const LocalServer& srv) {
    for (auto& s : m_servers) {
        if (s.id == srv.id) {
            s = srv;
            emit serversChanged();
            return;
        }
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
        if (m_servers[i].id == id) {
            m_servers.removeAt(i);
            emit serversChanged();
            return;
        }
    }
}

bool AppState::startServerMock(const QString& id, QString* refusalReason) {
    auto* s = findServer(id);
    if (!s || s->status == ServerStatus::Running) return true;
    QString reason;
    if (!canStartAnotherServer(m_systemInfo, runningServerCount(), m_settings.serverResourcePolicy, &reason)) {
        if (refusalReason) *refusalReason = reason;
        addLog(LogSeverity::Warning, "Server", QString("Start refused for '%1': %2").arg(s->name, reason));
        return false;
    }
    s->status = ServerStatus::Running;
    s->cpuPercent = 14.2;
    s->ramUsedMb = qMin(s->ramAllocatedMb, 1850);
    s->consoleLines << QString("[%1] [Server thread/INFO]: [MOCK] Server '%2' started on %3:%4 (%5).")
                           .arg(nowTimeStr(), s->name, s->address).arg(s->port).arg(networkModeName(s->networkMode));
    addLog(LogSeverity::Info, "Server", QString("[MOCK] Started local server '%1' (no real Java server process started).").arg(s->name));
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
    s->consoleLines << QString("[%1] [Server thread/INFO]: [MOCK] Server '%2' stopped gracefully.").arg(nowTimeStr(), s->name);
    addLog(LogSeverity::Info, "Server", QString("[MOCK] Stopped local server '%1'.").arg(s->name));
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
            s.consoleLines << QString("[%1] [Server thread/INFO]: [MOCK] Stopped via Stop All Servers.").arg(nowTimeStr());
        }
    }
    addLog(LogSeverity::Info, "Server", "[MOCK] All running local servers stopped.");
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

void AppState::addTask(const TaskItem& task) {
    m_tasks.prepend(task);
    emit tasksChanged();
}

void AppState::pauseOrResumeTask(const QString& id) {
    for (auto& t : m_tasks) {
        if (t.id == id) {
            if (t.state == TaskState::Active) {
                t.state = TaskState::Paused;
                t.speedText = "Paused";
                t.etaText = "Paused";
            } else if (t.state == TaskState::Paused || t.state == TaskState::Pending) {
                t.state = TaskState::Active;
                t.speedText = "9.6 MB/s";
                t.etaText = "00:04";
            }
            emit tasksChanged();
            return;
        }
    }
}

void AppState::cancelTask(const QString& id) {
    for (auto& t : m_tasks) {
        if (t.id == id) {
            t.state = TaskState::Cancelled;
            t.speedText = "—";
            t.etaText = "Cancelled";
            emit tasksChanged();
            return;
        }
    }
}

void AppState::retryTask(const QString& id) {
    for (auto& t : m_tasks) {
        if (t.id == id) {
            t.state = TaskState::Active;
            t.progress = 25;
            t.speedText = "6.2 MB/s";
            t.etaText = "00:05";
            t.errorDetails.clear();
            emit tasksChanged();
            return;
        }
    }
}

void AppState::clearCompletedTasks() {
    QVector<TaskItem> remaining;
    for (const auto& t : m_tasks) {
        if (t.state != TaskState::Completed && t.state != TaskState::Cancelled) {
            remaining.push_back(t);
        }
    }
    m_tasks = remaining;
    emit tasksChanged();
}

int AppState::activeTaskCount() const {
    int c = 0;
    for (const auto& t : m_tasks) {
        if (t.state == TaskState::Active || t.state == TaskState::Pending) ++c;
    }
    return c;
}

void AppState::addBackup(const BackupItem& b) {
    BackupItem copy = b;
    if (copy.id.isEmpty()) copy.id = makeId("bk");
    if (copy.createdAt.isEmpty()) copy.createdAt = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm");
    m_backups.prepend(copy);
    addLog(LogSeverity::Info, "Launcher", QString("[MOCK] Created backup '%1' for %2.").arg(copy.name, copy.targetName));
    emit backupsChanged();
}

void AppState::removeBackup(const QString& id) {
    for (int i = 0; i < m_backups.size(); ++i) {
        if (m_backups[i].id == id) {
            m_backups.removeAt(i);
            emit backupsChanged();
            return;
        }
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
