#include "MockData.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>

namespace hiko {

SystemProbeInfo MockData::probeSystemReadOnly() {
    SystemProbeInfo info;
    info.cpuCores = qMax(1, QThread::idealThreadCount());

    // Read-only /proc/meminfo inspection (readAll required for procfs size==0 files)
    QFile memFile("/proc/meminfo");
    if (memFile.open(QIODevice::ReadOnly)) {
        const QString content = QString::fromUtf8(memFile.readAll());
        for (const QString& line : content.split('\n')) {
            if (line.startsWith("MemTotal:")) {
                const auto parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (parts.size() >= 2) info.totalRamMb = parts[1].toInt() / 1024;
            } else if (line.startsWith("MemAvailable:")) {
                const auto parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
                if (parts.size() >= 2) info.availableRamMb = parts[1].toInt() / 1024;
            }
        }
    }

    // Read-only /proc/cpuinfo inspection
    QFile cpuFile("/proc/cpuinfo");
    if (cpuFile.open(QIODevice::ReadOnly)) {
        const QString content = QString::fromUtf8(cpuFile.readAll());
        for (const QString& line : content.split('\n')) {
            if (line.startsWith("model name")) {
                const int idx = line.indexOf(':');
                if (idx >= 0) {
                    info.cpuModel = line.mid(idx + 1).trimmed();
                    break;
                }
            }
        }
    }

    info.hasGameMode = !QStandardPaths::findExecutable("gamemoderun").isEmpty();
    info.hasMangoHud = !QStandardPaths::findExecutable("mangohud").isEmpty();
    info.hasZeroTier = !QStandardPaths::findExecutable("zerotier-cli").isEmpty();
    info.localLanIp = "192.168.1.42";
    return info;
}

QVector<JavaRuntime> MockData::detectJavaRuntimesReadOnly() {
    QVector<JavaRuntime> list;
    QDir jvmDir("/usr/lib/jvm");
    if (jvmDir.exists()) {
        const auto entries = jvmDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        int idx = 1;
        for (const auto& entry : entries) {
            if (entry.isSymLink()) continue;
            const QString javaBin = entry.absoluteFilePath() + "/bin/java";
            if (!QFile::exists(javaBin)) continue;

            JavaRuntime rt;
            rt.id = QString("sys-java-%1").arg(idx++);
            const QString dirName = entry.fileName();
            QRegularExpression verRe("(\\d+)");
            auto m = verRe.match(dirName);
            rt.version = m.hasMatch() ? QString("%1.0.x (System)").arg(m.captured(1)) : dirName;
            rt.vendor = dirName.contains("openjdk", Qt::CaseInsensitive) ? "OpenJDK (Arch Linux)" : "System JVM";
            rt.arch = "x86_64";
            rt.path = javaBin;
            rt.isSystemDetected = true;
            rt.isLauncherManaged = false;
            rt.isDefault = dirName.contains("21");
            rt.verified = true;
            list.push_back(rt);
        }
    }

    // Add realistic mock launcher-managed runtimes so Java management UI can be evaluated
    list.push_back({
        "managed-temurin-17",
        "17.0.14 (Temurin)",
        "Eclipse Adoptium",
        "x86_64",
        "~/.local/share/hikoLauncher-dev/runtimes/temurin-17/bin/java",
        false,
        true,
        list.isEmpty(),
        true
    });
    list.push_back({
        "managed-temurin-8",
        "8u432 (Temurin)",
        "Eclipse Adoptium",
        "x86_64",
        "~/.local/share/hikoLauncher-dev/runtimes/temurin-8/bin/java",
        false,
        true,
        false,
        true
    });

    bool anyDefault = false;
    for (const auto& r : list) if (r.isDefault) anyDefault = true;
    if (!anyDefault && !list.isEmpty()) list[0].isDefault = true;
    return list;
}

QVector<Account> MockData::createAccounts() {
    return {
        {
            "acc-local-1",
            "HikoPlayer",
            AccountType::Local,
            true,
            "Local offline account (stored locally; offline / compatible servers only)",
            "#72D6A0",
            "Today, 03:40"
        },
        {
            "acc-local-2",
            "SakuraBuilder",
            AccountType::Local,
            false,
            "Local offline account (creative testing profile)",
            "#E99ABB",
            "2 days ago"
        },
        {
            "acc-ms-mock",
            "NelyvantMC",
            AccountType::Microsoft,
            false,
            "Microsoft account (GUI Mock — authentication not yet implemented)",
            "#7EB6E8",
            "Last week"
        }
    };
}

static QVector<ModItem> sampleFabricMods() {
    return {
        {"m-sodium", "Sodium", "sodium-fabric-0.6.5+mc1.21.4.jar", "0.6.5", "0.6.9", "jellysquid3",
         "Modern rendering engine and client-side optimization mod.", "Modrinth", true, ModSide::Client,
         CompatState::UpdateAvailable, {"fabric-api"}, "", "1.4 MB", "#72D6A0"},
        {"m-iris", "Iris Shaders", "iris-fabric-1.8.5+mc1.21.4.jar", "1.8.5", "1.8.5", "coderbot",
         "Modern shader loader compatible with Sodium.", "Modrinth", true, ModSide::Client,
         CompatState::Compatible, {"sodium", "fabric-api"}, "", "2.1 MB", "#E99ABB"},
        {"m-fapi", "Fabric API", "fabric-api-0.115.0+1.21.4.jar", "0.115.0", "0.115.0", "modmuss50",
         "Essential hooks and interoperability library for Fabric mods.", "Modrinth", true, ModSide::Both,
         CompatState::Compatible, {}, "", "2.3 MB", "#D8C69A"},
        {"m-lithium", "Lithium", "lithium-fabric-0.14.7+mc1.21.4.jar", "0.14.7", "0.14.7", "jellysquid3",
         "General-purpose game logic optimization without changing vanilla behavior.", "Modrinth", true, ModSide::Both,
         CompatState::Compatible, {}, "", "740 KB", "#72D6A0"},
        {"m-modmenu", "Mod Menu", "modmenu-13.0.1.jar", "13.0.1", "13.0.1", "Prospector",
         "Adds a clean mod list screen inside Minecraft.", "Modrinth", true, ModSide::Client,
         CompatState::Compatible, {"fabric-api"}, "", "410 KB", "#7EB6E8"},
        {"m-waystones", "Waystones", "waystones-fabric-1.21.4-21.4.2.jar", "21.4.2", "21.4.2", "BlayTheNinth",
         "Teleportation waystones for survival worlds and multiplayer servers.", "CurseForge", true, ModSide::Both,
         CompatState::MissingDependency, {"balm-fabric"}, "Balm (Fabric) >= 21.4.0", "980 KB", "#B89AE9"},
        {"m-distant", "Distant Horizons", "DistantHorizons-2.2.1-a-1.21.4.jar", "2.2.1-a", "2.2.1-a", "James_Seibel",
         "Level-of-detail terrain renderer for extended view distances.", "Modrinth", false, ModSide::Client,
         CompatState::PotentialIncompatibility, {}, "", "12.4 MB", "#E6B86A"},
        {"m-local-tweak", "KohikoMiniTweaks", "kohiko-mini-tweaks-0.3.jar", "0.3.0", "0.3.0", "Local JAR",
         "Custom local JAR mod without external provider metadata.", "Local JAR", true, ModSide::Unknown,
         CompatState::UnknownCompatibility, {}, "", "118 KB", "#A1A8B0"}
    };
}

static QVector<ModItem> sampleNeoForgeMods() {
    return {
        {"nm-create", "Create", "create-1.21.1-6.0.2.jar", "6.0.2", "6.0.2", "simibubi",
         "Kinetic contraptions, gears, trains, and aesthetic engineering.", "Modrinth", true, ModSide::Both,
         CompatState::Compatible, {"flywheel"}, "", "18.6 MB", "#E6B86A"},
        {"nm-jei", "Just Enough Items (JEI)", "jei-1.21.1-neoforge-19.21.0.jar", "19.21.0", "19.22.1", "mezz",
         "Item and recipe viewer for modded Minecraft.", "CurseForge", true, ModSide::Both,
         CompatState::UpdateAvailable, {}, "", "1.3 MB", "#7EB6E8"},
        {"nm-spark", "spark", "spark-1.10.109-neoforge.jar", "1.10.109", "1.10.109", "lucko",
         "Performance profiler for clients and dedicated servers.", "Modrinth", true, ModSide::Server,
         CompatState::Compatible, {}, "", "3.2 MB", "#72D6A0"}
    };
}

static QVector<WorldItem> sampleWorlds(const QString& ver) {
    return {
        {"w-sakura", "Sakura Valley", "Sakura_Valley", ver, "Today, 02:14", "184.6 MB", "Survival",
         QString("Matches current version %1").arg(ver), "-4829104421883"},
        {"w-redstone", "Redstone Workshop", "Redstone_Workshop", ver, "Yesterday, 19:50", "42.1 MB", "Creative",
         QString("Matches current version %1").arg(ver), "10042026"},
        {"w-old", "Autumn Homestead", "Autumn_Homestead", "1.20.4", "2026-10-14", "312.8 MB", "Survival",
         "Created on 1.20.4 — Minecraft will ask before upgrading", "882716253"}
    };
}

static QVector<PackItem> sampleResourcePacks() {
    return {
        {"rp-1", "Fresh Animations", "1.9.1", "1.9.2", "FreshLX", "ResourcePack", "Modrinth", true, CompatState::UpdateAvailable, "1.8 MB", "Compatible (1.21.x)"},
        {"rp-2", "Faithful 32x", "1.21.4", "1.21.4", "Faithful Team", "ResourcePack", "Modrinth", false, CompatState::Compatible, "16.4 MB", "Compatible (1.21.x)"},
        {"rp-3", "Dark Mode Everywhere", "2.1", "2.1", "HikoPack", "ResourcePack", "Modrinth", true, CompatState::Compatible, "420 KB", "Compatible"}
    };
}

static QVector<PackItem> sampleShaderPacks() {
    return {
        {"sp-1", "Complementary Reimagined", "r5.2.2", "r5.3", "EminGT", "ShaderPack", "Modrinth", true, CompatState::UpdateAvailable, "640 KB", "Iris / OptiFine"},
        {"sp-2", "BSL Shaders", "v8.4.01", "v8.4.01", "Capt Tatsu", "ShaderPack", "Modrinth", false, CompatState::Compatible, "510 KB", "Iris / OptiFine"}
    };
}

static QVector<PackItem> sampleDataPacks() {
    return {
        {"dp-1", "Terralith", "2.5.8", "2.5.8", "Stardust Labs", "DataPack", "Modrinth", true, CompatState::Compatible, "5.2 MB", "1.21.4 Worldgen"},
        {"dp-2", "Vanilla Tweaks — Graves", "1.4", "1.4", "Vanilla Tweaks", "DataPack", "Local", true, CompatState::Compatible, "85 KB", "1.21.x"}
    };
}

static QVector<PackItem> sampleTexturePacks() {
    return {
        {"tp-1", "Programmer Art Legacy", "1.0", "1.0", "Classic Archive", "TexturePack", "Local", false, CompatState::Compatible, "4.1 MB", "Historical / Classic format"}
    };
}

static QVector<MultiplayerServerEntry> sampleMultiplayerServers() {
    return {
        {"Sakura SMP (Local)", "192.168.1.42:25565", "hikoLauncher Local Fabric 1.21.4 Server", true},
        {"Create Lab (ZeroTier)", "10.147.20.14:25566", "Friends Engineering Server", true},
        {"Vanilla Survival Test", "127.0.0.1:25567", "Localhost sandbox", false}
    };
}

QVector<LaunchTarget> MockData::createLaunchTargets() {
    QVector<LaunchTarget> targets;

    // --- Custom Profiles & Installed Modpacks ---
    LaunchTarget inst1;
    inst1.id = "inst-sakura-fabric";
    inst1.name = "Sakura Survival 1.21.4";
    inst1.isInstance = true;
    inst1.origin = ProfileOrigin::CustomProfile;
    inst1.mcVersion = "1.21.4";
    inst1.category = VersionCategory::Modded;
    inst1.loader = LoaderType::Fabric;
    inst1.loaderVersion = "0.16.10";
    inst1.installed = true;
    inst1.groupName = "Survival";
    inst1.iconKey = "sakura";
    inst1.coverKey = "sakura_valley";
    inst1.sourceMetadata = "Custom Profile";
    inst1.description = "Cozy survival Fabric setup with Sodium, Iris Shaders, Lithium, and Waystones.";
    inst1.lastPlayed = "Today, 03:40";
    inst1.sizeText = "612 MB";
    inst1.releaseDate = "2024-12-03";
    inst1.installPath = "~/.local/share/hikoLauncher-dev/instances/sakura-survival-1.21.4";
    inst1.useGlobalJava = true;
    inst1.useGlobalMemory = false;
    inst1.minRamMb = 2048;
    inst1.maxRamMb = 6144;
    inst1.enableGameMode = true;
    inst1.mods = sampleFabricMods();
    inst1.worlds = sampleWorlds("1.21.4");
    inst1.resourcePacks = sampleResourcePacks();
    inst1.shaderPacks = sampleShaderPacks();
    inst1.dataPacks = sampleDataPacks();
    inst1.texturePacks = sampleTexturePacks();
    inst1.multiplayerServers = sampleMultiplayerServers();
    targets.push_back(inst1);

    LaunchTarget inst2;
    inst2.id = "inst-create-neo";
    inst2.name = "Create: Engineering Lab";
    inst2.isInstance = true;
    inst2.origin = ProfileOrigin::Modpack;
    inst2.mcVersion = "1.21.1";
    inst2.category = VersionCategory::Modded;
    inst2.loader = LoaderType::NeoForge;
    inst2.loaderVersion = "21.1.124";
    inst2.installed = true;
    inst2.groupName = "Modpacks";
    inst2.iconKey = "neoforge";
    inst2.coverKey = "create_gears";
    inst2.sourceMetadata = "Modrinth Modpack • v2.4.0";
    inst2.description = "Kinetic engineering modpack built around Create, JEI, and performance tooling.";
    inst2.lastPlayed = "Yesterday";
    inst2.sizeText = "1.24 GB";
    inst2.releaseDate = "2024-08-08";
    inst2.installPath = "~/.local/share/hikoLauncher-dev/instances/create-engineering-lab";
    inst2.maxRamMb = 6144;
    inst2.mods = sampleNeoForgeMods();
    inst2.worlds = sampleWorlds("1.21.1");
    inst2.resourcePacks = sampleResourcePacks();
    inst2.shaderPacks = sampleShaderPacks();
    inst2.dataPacks = sampleDataPacks();
    inst2.multiplayerServers = sampleMultiplayerServers();
    targets.push_back(inst2);

    LaunchTarget inst3;
    inst3.id = "inst-vanilla-plus";
    inst3.name = "Vanilla+ Lightweight";
    inst3.isInstance = true;
    inst3.origin = ProfileOrigin::CustomProfile;
    inst3.mcVersion = "1.20.4";
    inst3.category = VersionCategory::Modded;
    inst3.loader = LoaderType::Fabric;
    inst3.loaderVersion = "0.16.9";
    inst3.installed = true;
    inst3.groupName = "Survival";
    inst3.iconKey = "emerald";
    inst3.coverKey = "emerald_forest";
    inst3.sourceMetadata = "Custom Profile";
    inst3.description = "Fast, clean Fabric setup preserving vanilla gameplay with FPS improvements.";
    inst3.lastPlayed = "3 days ago";
    inst3.sizeText = "380 MB";
    inst3.releaseDate = "2023-12-07";
    inst3.installPath = "~/.local/share/hikoLauncher-dev/instances/vanilla-plus-1.20.4";
    inst3.mods = {sampleFabricMods()[0], sampleFabricMods()[2], sampleFabricMods()[3]};
    inst3.worlds = sampleWorlds("1.20.4");
    inst3.resourcePacks = sampleResourcePacks();
    inst3.multiplayerServers = sampleMultiplayerServers();
    targets.push_back(inst3);

    LaunchTarget inst4;
    inst4.id = "inst-classic-forge";
    inst4.name = "Classic Tech 1.12.2";
    inst4.isInstance = true;
    inst4.origin = ProfileOrigin::Modpack;
    inst4.mcVersion = "1.12.2";
    inst4.category = VersionCategory::Modded;
    inst4.loader = LoaderType::Forge;
    inst4.loaderVersion = "14.23.5.2860";
    inst4.installed = true;
    inst4.groupName = "Modpacks";
    inst4.iconKey = "forge";
    inst4.coverKey = "classic_forge";
    inst4.sourceMetadata = "Imported Modpack (.zip)";
    inst4.description = "Classic 1.12.2 Forge tech pack configured with Java 8.";
    inst4.lastPlayed = "2 weeks ago";
    inst4.sizeText = "920 MB";
    inst4.releaseDate = "2017-09-18";
    inst4.installPath = "~/.local/share/hikoLauncher-dev/instances/classic-tech-1.12.2";
    inst4.useGlobalJava = false;
    inst4.javaPath = "~/.local/share/hikoLauncher-dev/runtimes/temurin-8/bin/java";
    inst4.mods = sampleNeoForgeMods();
    inst4.worlds = sampleWorlds("1.12.2");
    inst4.texturePacks = sampleTexturePacks();
    targets.push_back(inst4);

    LaunchTarget inst5;
    inst5.id = "inst-snapshot-box";
    inst5.name = "Snapshot Sandbox";
    inst5.isInstance = true;
    inst5.origin = ProfileOrigin::CustomProfile;
    inst5.mcVersion = "25w10a";
    inst5.category = VersionCategory::Snapshot;
    inst5.loader = LoaderType::Vanilla;
    inst5.loaderVersion = "";
    inst5.installed = false;
    inst5.groupName = "Testing";
    inst5.iconKey = "cube";
    inst5.coverKey = "snapshot_lab";
    inst5.sourceMetadata = "Custom Profile";
    inst5.description = "Isolated snapshot testing profile for upcoming Minecraft features.";
    inst5.lastPlayed = "Never";
    inst5.sizeText = "Not installed";
    inst5.releaseDate = "2025-03-05";
    inst5.installPath = "~/.local/share/hikoLauncher-dev/instances/snapshot-sandbox";
    targets.push_back(inst5);

    // --- Ordinary Minecraft Versions (Installed & Available) ---
    struct VerSeed {
        QString id; QString name; QString ver; VersionCategory cat; LoaderType loader;
        QString loaderVer; bool installed; QString date; QString size; QString lastPlayed; QString cover;
    };
    const QVector<VerSeed> seeds = {
        {"ver-1.21.4-van", "Minecraft 1.21.4", "1.21.4", VersionCategory::Release, LoaderType::Vanilla, "", true, "2024-12-03", "312 MB", "Yesterday", "vanilla_plains"},
        {"ver-1.21.4-fab", "Fabric 1.21.4", "1.21.4", VersionCategory::Modded, LoaderType::Fabric, "0.16.10", true, "2024-12-03", "338 MB", "4 days ago", "fabric_loom"},
        {"ver-1.21.4-neo", "NeoForge 1.21.4", "1.21.4", VersionCategory::Modded, LoaderType::NeoForge, "21.4.84-beta", false, "2024-12-05", "Available", "Never", "create_gears"},
        {"ver-1.21.3-van", "Minecraft 1.21.3", "1.21.3", VersionCategory::Release, LoaderType::Vanilla, "", false, "2024-10-23", "Available", "Never", "vanilla_plains"},
        {"ver-1.21.1-van", "Minecraft 1.21.1", "1.21.1", VersionCategory::Release, LoaderType::Vanilla, "", true, "2024-08-08", "306 MB", "Last week", "emerald_forest"},
        {"ver-1.21.1-neo", "NeoForge 1.21.1", "1.21.1", VersionCategory::Modded, LoaderType::NeoForge, "21.1.124", true, "2024-08-09", "354 MB", "5 days ago", "create_gears"},
        {"ver-1.20.4-van", "Minecraft 1.20.4", "1.20.4", VersionCategory::Release, LoaderType::Vanilla, "", true, "2023-12-07", "294 MB", "2 weeks ago", "vanilla_plains"},
        {"ver-1.20.1-fge", "Forge 1.20.1", "1.20.1", VersionCategory::Modded, LoaderType::Forge, "47.3.12", true, "2023-06-12", "342 MB", "1 month ago", "classic_forge"},
        {"ver-1.19.4-van", "Minecraft 1.19.4", "1.19.4", VersionCategory::Release, LoaderType::Vanilla, "", false, "2023-03-14", "Available", "Never", "emerald_forest"},
        {"ver-1.18.2-fge", "Forge 1.18.2", "1.18.2", VersionCategory::Modded, LoaderType::Forge, "40.2.21", false, "2022-02-28", "Available", "Never", "classic_forge"},
        {"ver-1.16.5-van", "Minecraft 1.16.5", "1.16.5", VersionCategory::Release, LoaderType::Vanilla, "", true, "2021-01-15", "248 MB", "2 months ago", "nether_bastion"},
        {"ver-1.12.2-van", "Minecraft 1.12.2", "1.12.2", VersionCategory::Release, LoaderType::Vanilla, "", false, "2017-09-18", "Available", "Never", "classic_forge"},
        {"ver-1.8.9-van",  "Minecraft 1.8.9",  "1.8.9",  VersionCategory::Release, LoaderType::Vanilla, "", true, "2015-12-09", "164 MB", "3 months ago", "end_citadel"},
        {"ver-25w10a",     "Snapshot 25w10a",  "25w10a", VersionCategory::Snapshot, LoaderType::Vanilla, "", false, "2025-03-05", "Available", "Never", "snapshot_lab"},
        {"ver-b1.7.3",     "Beta 1.7.3",       "b1.7.3", VersionCategory::Historical, LoaderType::Vanilla, "", true, "2011-07-08", "46 MB", "4 months ago", "vanilla_plains"}
    };

    for (const auto& s : seeds) {
        LaunchTarget t;
        t.id = s.id;
        t.name = s.name;
        t.isInstance = false;
        t.origin = ProfileOrigin::StandardVersion;
        t.mcVersion = s.ver;
        t.category = s.cat;
        t.loader = s.loader;
        t.loaderVersion = s.loaderVer;
        t.installed = s.installed;
        t.releaseDate = s.date;
        t.sizeText = s.size;
        t.lastPlayed = s.lastPlayed;
        t.iconKey = loaderName(s.loader).toLower();
        t.coverKey = s.cover;
        t.sourceMetadata = QString("Standard %1").arg(versionCategoryName(s.cat));
        t.installPath = QString("~/.local/share/hikoLauncher-dev/versions/%1").arg(s.id);
        if (s.installed) {
            t.worlds = sampleWorlds(s.ver);
            t.resourcePacks = sampleResourcePacks();
            t.multiplayerServers = sampleMultiplayerServers();
            if (s.loader != LoaderType::Vanilla) {
                t.mods = {sampleFabricMods()[0], sampleFabricMods()[2]};
            }
        }
        targets.push_back(t);
    }

    return targets;
}

QVector<ContentProject> MockData::createContentProjects() {
    QVector<ContentProject> items;

    items.push_back({
        "canon:sodium", "Sodium", "jellysquid3",
        "Modern rendering engine and client-side optimization mod for Minecraft.",
        "Sodium is a free and open-source optimization mod for Minecraft that greatly improves frame rates and reduces micro-stutter while preserving vanilla visual fidelity. Recognized across multiple providers via repository URL and release hash matching.",
        ContentType::Mod,
        {"Modrinth", "CurseForge", "GitHub"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4", "1.20.1"},
        {"Fabric", "NeoForge"},
        {"Optimization", "Rendering"},
        ModSide::Client,
        "48.2M", "0.6.9", "0.6.5", true, true,
        DataFreshness::Online,
        {"Fabric API"}, {"Iris Shaders", "Reese's Sodium Options"}, "",
        "#72D6A0", "https://modrinth.com/mod/sodium",
        {
            {"0.6.9+mc1.21.4", "1.21.4", "Fabric", "2025-02-28", "1.45 MB", "Modrinth", true},
            {"0.6.9+mc1.21.4", "1.21.4", "Fabric", "2025-02-28", "1.45 MB", "CurseForge", true},
            {"0.6.5+mc1.21.4", "1.21.4", "Fabric", "2025-01-12", "1.40 MB", "Modrinth", true},
            {"0.6.5+mc1.21.1", "1.21.1", "NeoForge", "2025-01-10", "1.42 MB", "Modrinth", false}
        }
    });

    items.push_back({
        "canon:iris", "Iris Shaders", "coderbot",
        "A modern shaders mod intended to be compatible with existing OptiFine shader packs.",
        "Iris brings high-performance shader support to Fabric and NeoForge with full Sodium integration.",
        ContentType::Mod,
        {"Modrinth", "CurseForge", "GitHub"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4"},
        {"Fabric", "NeoForge"},
        {"Shaders", "Rendering"},
        ModSide::Client,
        "32.9M", "1.8.5", "1.8.5", true, true,
        DataFreshness::Online,
        {"Sodium >= 0.6.0"}, {"Complementary Shaders"}, "",
        "#E99ABB", "https://modrinth.com/mod/iris",
        {
            {"1.8.5+mc1.21.4", "1.21.4", "Fabric", "2025-02-14", "2.10 MB", "Modrinth", true},
            {"1.8.1+mc1.21.1", "1.21.1", "NeoForge", "2025-01-20", "2.08 MB", "CurseForge", false}
        }
    });

    items.push_back({
        "canon:balm", "Balm", "BlayTheNinth",
        "Abstraction layer library required by Waystones and companion mods.",
        "Balm provides cross-loader hooks for Fabric, Forge, and NeoForge mods authored by BlayTheNinth.",
        ContentType::Mod,
        {"Modrinth", "CurseForge"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4", "1.20.1"},
        {"Fabric", "NeoForge", "Forge"},
        {"Library"},
        ModSide::Both,
        "24.1M", "21.4.8", "", false, true,
        DataFreshness::Cached,
        {}, {}, "",
        "#B89AE9", "https://modrinth.com/mod/balm",
        {
            {"21.4.8+1.21.4", "1.21.4", "Fabric", "2025-02-22", "612 KB", "Modrinth", true},
            {"21.4.8+1.21.4", "1.21.4", "NeoForge", "2025-02-22", "610 KB", "CurseForge", false}
        }
    });

    items.push_back({
        "canon:create", "Create", "simibubi",
        "Building tools and aesthetic technology powered by rotational kinetics.",
        "Create adds cogwheels, belts, trains, contraptions, and fluid networks designed to blend naturally with vanilla Minecraft.",
        ContentType::Mod,
        {"Modrinth", "CurseForge", "GitHub"},
        "CurseForge",
        false, "",
        {"1.21.1", "1.20.1"},
        {"NeoForge", "Forge"},
        {"Technology", "Decoration"},
        ModSide::Both,
        "96.5M", "6.0.2", "", false, false,
        DataFreshness::Online,
        {"Flywheel"}, {"Just Enough Items (JEI)"},
        "Not compatible with selected target (1.21.4 Fabric). Compatible with Create Engineering Lab (1.21.1 NeoForge).",
        "#E6B86A", "https://modrinth.com/mod/create",
        {
            {"6.0.2-1.21.1", "1.21.1", "NeoForge", "2025-02-18", "18.6 MB", "Modrinth", false},
            {"0.5.1.j-1.20.1", "1.20.1", "Forge", "2024-11-10", "16.9 MB", "CurseForge", false}
        }
    });

    items.push_back({
        "canon:lithium", "Lithium", "jellysquid3",
        "No-compromises game logic and server tick optimization mod.",
        "Lithium improves chunk loading, mob AI, and block ticking across both client and dedicated servers without changing vanilla mechanics.",
        ContentType::Mod,
        {"Modrinth", "CurseForge", "GitHub"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4", "1.20.1"},
        {"Fabric", "NeoForge"},
        {"Optimization", "Server Utility"},
        ModSide::Both,
        "39.6M", "0.14.8", "0.14.7", true, true,
        DataFreshness::Online,
        {}, {}, "",
        "#72D6A0", "https://modrinth.com/mod/lithium",
        {
            {"0.14.8+mc1.21.4", "1.21.4", "Fabric", "2025-03-01", "748 KB", "Modrinth", true},
            {"0.14.7+mc1.21.4", "1.21.4", "Fabric", "2025-01-24", "740 KB", "Modrinth", true},
            {"0.14.7+mc1.21.1", "1.21.1", "NeoForge", "2025-01-24", "744 KB", "Modrinth", false}
        }
    });

    items.push_back({
        "canon:ferritecore", "FerriteCore", "malte0811",
        "Reduces Minecraft memory usage dramatically on clients and servers.",
        "Optimizes block state and model data structures to save hundreds of megabytes of heap RAM on modded setups.",
        ContentType::Mod,
        {"Modrinth", "CurseForge", "GitLab"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4", "1.20.1"},
        {"Fabric", "NeoForge", "Forge"},
        {"Optimization", "Memory"},
        ModSide::Both,
        "44.1M", "7.1.1", "", false, true,
        DataFreshness::Online,
        {}, {}, "",
        "#7EB6E8", "https://modrinth.com/mod/ferrite-core",
        {
            {"7.1.1-fabric", "1.21.4", "Fabric", "2025-02-11", "124 KB", "Modrinth", true},
            {"7.1.1-neoforge", "1.21.1", "NeoForge", "2025-02-11", "126 KB", "Modrinth", false},
            {"6.0.1-forge", "1.20.1", "Forge", "2024-08-19", "118 KB", "CurseForge", false}
        }
    });

    items.push_back({
        "canon:appleskin", "AppleSkin", "squeek502",
        "Displays saturation, exhaustion, and food restoration values on the HUD.",
        "Clean client-side HUD enhancement for survival gameplay.",
        ContentType::Mod,
        {"Modrinth", "CurseForge", "GitHub"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4", "1.20.1"},
        {"Fabric", "NeoForge", "Forge"},
        {"Utility", "HUD"},
        ModSide::Client,
        "58.3M", "3.0.6", "", false, true,
        DataFreshness::Online,
        {"Cloth Config"}, {}, "",
        "#E99ABB", "https://modrinth.com/mod/appleskin",
        {
            {"3.0.6+mc1.21.4", "1.21.4", "Fabric", "2025-02-09", "82 KB", "Modrinth", true},
            {"3.0.5+mc1.21.1", "1.21.1", "NeoForge", "2025-01-04", "80 KB", "Modrinth", false},
            {"2.5.1+mc1.20.1", "1.20.1", "Forge", "2024-06-14", "76 KB", "CurseForge", false}
        }
    });

    items.push_back({
        "canon:fabulously-optimized", "Fabulously Optimized", "robotkoer",
        "Lightweight Fabric modpack focused on performance and vanilla parity graphics.",
        "Includes Sodium, Lithium, Iris, Zoomify, and QoL improvements curated for smooth gameplay on modest hardware.",
        ContentType::Modpack,
        {"Modrinth", "CurseForge"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4"},
        {"Fabric"},
        {"Optimization", "Lightweight"},
        ModSide::Client,
        "14.8M", "6.3.1", "", false, true,
        DataFreshness::Cached,
        {}, {}, "",
        "#72D6A0", "https://modrinth.com/modpack/fabulously-optimized",
        {
            {"6.3.1", "1.21.4", "Fabric", "2025-02-26", "14.2 MB", "Modrinth", true}
        }
    });

    items.push_back({
        "canon:simply-optimized", "Simply Optimized", "hyperdefined",
        "Minimalist high-FPS Fabric modpack without visual or gameplay changes.",
        "Focuses strictly on frame stability, fast chunk loading, and low RAM footprint.",
        ContentType::Modpack,
        {"Modrinth", "GitHub"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1"},
        {"Fabric"},
        {"Optimization", "Lightweight"},
        ModSide::Client,
        "4.2M", "1.21.4-2.1", "", false, true,
        DataFreshness::Online,
        {}, {}, "",
        "#7EB6E8", "https://modrinth.com/modpack/sop",
        {
            {"1.21.4-2.1", "1.21.4", "Fabric", "2025-02-19", "6.8 MB", "Modrinth", true}
        }
    });

    items.push_back({
        "canon:create-astral-next", "Create: Cozy Horizons", "HikoPackers",
        "Exploration and kinetic automation modpack centered on Create and scenic biomes.",
        "Curated NeoForge 1.21.1 modpack with Create, Terralith, and shader-ready lighting.",
        ContentType::Modpack,
        {"Modrinth", "CurseForge"},
        "Modrinth",
        false, "",
        {"1.21.1"},
        {"NeoForge"},
        {"Technology", "Adventure"},
        ModSide::Both,
        "1.9M", "1.4.0", "", false, true,
        DataFreshness::Online,
        {}, {}, "",
        "#E6B86A", "https://modrinth.com/modpack/create-cozy-horizons",
        {
            {"1.4.0", "1.21.1", "NeoForge", "2025-02-15", "42.5 MB", "Modrinth", true}
        }
    });

    items.push_back({
        "canon:complementary", "Complementary Shaders — Reimagined", "EminGT",
        "Balanced vanilla-style shader pack with atmospheric lighting and clouds.",
        "Maintains Minecraft's iconic blocky aesthetic while enhancing water, shadows, and sky rendering.",
        ContentType::ShaderPack,
        {"Modrinth", "CurseForge"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4", "1.20.1"},
        {"Fabric", "NeoForge", "Forge", "Vanilla"},
        {"Vanilla-like", "Atmosphere"},
        ModSide::Client,
        "28.4M", "r5.3", "r5.2.2", true, true,
        DataFreshness::Online,
        {"Iris Shaders"}, {}, "",
        "#E99ABB", "https://modrinth.com/shader/complementary-reimagined",
        {
            {"r5.3", "1.16.5 - 1.21.4", "Iris", "2025-01-05", "640 KB", "Modrinth", true},
            {"r5.2.2", "1.16.5 - 1.21.4", "Iris", "2024-11-12", "632 KB", "Modrinth", true}
        }
    });

    items.push_back({
        "canon:bsl-shaders", "BSL Shaders", "Capt Tatsu",
        "Bright, customizable shader pack with volumetric lighting and smooth reflections.",
        "Well-balanced shader pack suited for both screenshots and everyday survival play.",
        ContentType::ShaderPack,
        {"Modrinth", "CurseForge"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4", "1.20.1"},
        {"Fabric", "NeoForge", "Forge", "Vanilla"},
        {"Atmosphere", "Realistic"},
        ModSide::Client,
        "24.1M", "v8.4.01", "v8.4.01", true, true,
        DataFreshness::Online,
        {"Iris Shaders"}, {}, "",
        "#7EB6E8", "https://modrinth.com/shader/bsl-shaders",
        {
            {"v8.4.01", "1.16.5 - 1.21.4", "Iris", "2025-02-02", "510 KB", "Modrinth", true}
        }
    });

    items.push_back({
        "canon:make-up-ultrafast", "MakeUp — Ultra Fast", "JavierGCG",
        "High-performance shader pack built for smooth FPS on integrated and mid-range GPUs.",
        "Customizable shadow, water, and bloom presets designed to keep frame rates high.",
        ContentType::ShaderPack,
        {"Modrinth", "CurseForge"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4", "1.20.1"},
        {"Fabric", "NeoForge", "Forge", "Vanilla"},
        {"Optimization", "Lightweight"},
        ModSide::Client,
        "13.5M", "9.1a", "", false, true,
        DataFreshness::Online,
        {"Iris Shaders"}, {}, "",
        "#72D6A0", "https://modrinth.com/shader/makeup-ultra-fast-shaders",
        {
            {"9.1a", "1.18.2 - 1.21.4", "Iris", "2025-01-28", "390 KB", "Modrinth", true}
        }
    });

    items.push_back({
        "canon:fresh-animations", "Fresh Animations", "FreshLX",
        "Dynamic entity animations for mobs using CEM.",
        "Gives vanilla mobs expressive, lively motion while keeping original textures intact.",
        ContentType::ResourcePack,
        {"Modrinth", "CurseForge", "Planet Minecraft"},
        "Modrinth",
        true,
        "Possible duplicate entry found on CurseForge & Planet Minecraft with differing author aliases — user confirmation will be requested before merging.",
        {"1.21.4", "1.21.1", "1.20.4"},
        {"Fabric", "NeoForge", "Forge", "Vanilla"},
        {"Animated", "Vanilla-like"},
        ModSide::Client,
        "19.1M", "1.9.2", "1.9.1", true, true,
        DataFreshness::Stale,
        {"Entity Model Features (EMF)", "Entity Texture Features (ETF)"}, {}, "",
        "#7EB6E8", "https://modrinth.com/resourcepack/fresh-animations",
        {
            {"1.9.2", "1.21.4", "Resource Pack", "2025-01-19", "1.8 MB", "Modrinth", true},
            {"1.9.1", "1.21.4", "Resource Pack", "2024-12-10", "1.7 MB", "Modrinth", true}
        }
    });

    items.push_back({
        "canon:stay-true", "Stay True", "haimcyfly",
        "Refines vanilla textures with subtle foliage, connected blocks, and richer palettes.",
        "Enhances the classic Minecraft look while staying true to the original art direction.",
        ContentType::ResourcePack,
        {"Modrinth", "CurseForge"},
        "CurseForge",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4", "1.20.1"},
        {"Fabric", "NeoForge", "Forge", "Vanilla"},
        {"Vanilla-like", "Decoration"},
        ModSide::Client,
        "16.7M", "1.21.4-r2", "", false, true,
        DataFreshness::Online,
        {}, {}, "",
        "#72D6A0", "https://modrinth.com/resourcepack/stay-true",
        {
            {"1.21.4-r2", "1.21.4", "Resource Pack", "2025-02-07", "9.4 MB", "Modrinth", true}
        }
    });

    items.push_back({
        "canon:terralith", "Terralith", "Stardust Labs",
        "Overworld biome and terrain generator with 95+ vanilla-block biomes.",
        "Works purely with vanilla blocks as a Data Pack or Mod on clients and dedicated servers.",
        ContentType::DataPack,
        {"Modrinth", "CurseForge"},
        "Modrinth",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4"},
        {"Vanilla", "Fabric", "NeoForge", "Forge"},
        {"Worldgen"},
        ModSide::Server,
        "21.7M", "2.5.8", "2.5.8", true, true,
        DataFreshness::Cached,
        {}, {}, "",
        "#72D6A0", "https://modrinth.com/datapack/terralith",
        {
            {"2.5.8", "1.21.4", "Data Pack", "2025-02-01", "5.2 MB", "Modrinth", true}
        }
    });

    items.push_back({
        "canon:skyblock-classic", "Skyblock Archipelago", "MapCrafter",
        "Handcrafted survival island world map with progression monuments.",
        "Ready-to-import Minecraft world archive compatible with 1.21.x singleplayer and local servers.",
        ContentType::WorldMap,
        {"Local Folders", "Direct URLs"},
        "Local Folders",
        false, "",
        {"1.21.4", "1.21.1"},
        {"Vanilla", "Fabric"},
        {"Adventure", "Survival"},
        ModSide::Server,
        "412K", "2.1.0", "", false, true,
        DataFreshness::Cached,
        {}, {}, "",
        "#D8C69A", "",
        {
            {"2.1.0", "1.21.4", "World Save", "2025-01-29", "24.8 MB", "Direct URLs", true}
        }
    });

    items.push_back({
        "canon:classic-programmer-tex", "Legacy 1.5 Texture Pack", "RetroArchive",
        "Classic pre-1.6 texture pack format for historical Minecraft versions.",
        "Preserved texture pack archive for Beta 1.7.3 and Release 1.5.2.",
        ContentType::TexturePack,
        {"Local Folders"},
        "Local Folders",
        false, "",
        {"b1.7.3", "1.5.2"},
        {"Vanilla"},
        {"Historical"},
        ModSide::Client,
        "18K", "1.0", "", false, false,
        DataFreshness::Cached,
        {}, {}, "Target uses modern Resource Packs; Texture Packs apply to historical versions.",
        "#A1A8B0", "",
        {
            {"1.0", "b1.7.3", "Texture Pack", "2012-04-02", "4.1 MB", "Local Folders", false}
        }
    });

    items.push_back({
        "canon:luckperms", "LuckPerms", "Luck",
        "Permissions management plugin for dedicated servers.",
        "Fine-grained role and permission management for Paper, Purpur, and Fabric servers.",
        ContentType::ServerPlugin,
        {"Hangar", "Modrinth", "GitHub"},
        "Hangar",
        false, "",
        {"1.21.4", "1.21.1", "1.20.4"},
        {"Fabric", "NeoForge", "Vanilla"},
        {"Server Utility", "Administration"},
        ModSide::Server,
        "11.4M", "5.4.145", "", false, true,
        DataFreshness::Online,
        {}, {}, "",
        "#72D6A0", "https://hangar.papermc.io/Luck/LuckPerms",
        {
            {"5.4.145", "1.21.4", "Server Plugin / Fabric", "2025-02-20", "1.9 MB", "Hangar", true}
        }
    });

    return items;
}

QVector<ProviderConfig> MockData::createProviders() {
    return {
        {"modrinth", "Modrinth", ProviderState::Enabled, 1,
         "Mods, Modpacks, Resource Packs, Shaders, Data Packs, Plugins",
         "Mock Ready (No live requests in GUI milestone)", false, "",
         "Primary open-API content provider with strong hash & version metadata."},
        {"curseforge", "CurseForge", ProviderState::RequiresConfig, 2,
         "Mods, Modpacks, Resource Packs, Shaders, Worlds",
         "Requires user API key (hikoLauncher does not reuse Prism credentials)", true, "Enter personal CurseForge API key...",
         "Enabled once valid API credentials are configured."},
        {"github", "GitHub Releases", ProviderState::Enabled, 3,
         "Mods, Shaders, Server Plugins",
         "Mock Ready (Optional token for higher rate limits)", true, "Optional personal access token",
         "Useful for open-source mods and canonical repository matching."},
        {"gitlab", "GitLab Releases", ProviderState::Enabled, 4,
         "Mods, Shaders, Data Packs",
         "Mock Ready", false, "",
         "Supports release artifact verification via project URLs."},
        {"hangar", "Hangar (PaperMC)", ProviderState::Enabled, 5,
         "Server Plugins",
         "Mock Ready", false, "",
         "Dedicated server plugin source for Local Servers."},
        {"local", "Local Folders", ProviderState::Enabled, 6,
         "All local archives & JARs",
         "Always available offline", false, "",
         "Imports local JARs, ZIP packs, and world folders safely."},
        {"direct", "Direct Download URLs", ProviderState::Enabled, 7,
         "Direct verified archive/JAR links",
         "Ready (manual URL entry)", false, "",
         "Requires explicit user URL and checksum confirmation when available."},
        {"pmc", "Planet Minecraft", ProviderState::NotImplemented, 8,
         "Resource Packs, Data Packs, Worlds",
         "Not implemented — no official public API", false, "",
         "Represented honestly; hikoLauncher will not use unsupported scraping."},
        {"mcinside", "Minecraft Inside", ProviderState::NotImplemented, 9,
         "Mods, Maps, Resource Packs",
         "Not implemented — awaiting supported integration", false, "",
         "Will only be enabled if a clean, supported integration is available."},
        {"9minecraft", "9Minecraft", ProviderState::Unavailable, 10,
         "Unsupported third-party repost source",
         "Unavailable / Disabled by default for safety", false, "",
         "Unsupported repost sites are never scraped or trusted automatically."}
    };
}

QVector<TemplateItem> MockData::createTemplates() {
    return {
        {
            "tpl-fps-shaders",
            "Fabric Performance + Shaders Core",
            "Essential client-side FPS optimizations, Iris shaders, and clean UI tweaks for 1.21.4 Fabric instances.",
            "emerald",
            "1.21.4",
            LoaderType::Fabric,
            {"Fabric API 0.115.0", "Sodium 0.6.9", "Lithium 0.14.7", "Iris Shaders 1.8.5", "Mod Menu 13.0.1"},
            {"Dark Mode Everywhere 2.1"},
            {"Complementary Reimagined r5.3"},
            {},
            {"config/sodium-options.json", "config/iris.properties"},
            "Compatible with Fabric 1.21.x",
            "2026-11-24"
        },
        {
            "tpl-coop-explore",
            "Co-op Survival Exploration",
            "Balanced survival additions designed to stay server-friendly when generating a local dedicated server.",
            "sakura",
            "1.21.4",
            LoaderType::Fabric,
            {"Fabric API 0.115.0", "Balm 21.4.8", "Waystones 21.4.2", "Lithium 0.14.7"},
            {"Fresh Animations 1.9.2"},
            {},
            {"Terralith 2.5.8", "Vanilla Tweaks — Graves"},
            {"config/waystones-common.toml"},
            "Compatible with Fabric 1.21.4 (Client & Dedicated Server)",
            "2026-11-20"
        },
        {
            "tpl-create-base",
            "Create Engineering Starter",
            "NeoForge 1.21.1 starter kit with Create, JEI, and server profiler tools.",
            "neoforge",
            "1.21.1",
            LoaderType::NeoForge,
            {"Create 6.0.2", "Just Enough Items 19.22.1", "spark 1.10.109"},
            {"Faithful 32x"},
            {},
            {},
            {"config/create-client.toml"},
            "Compatible with NeoForge 1.21.1",
            "2026-11-12"
        }
    };
}

QVector<LocalServer> MockData::createLocalServers() {
    LocalServer s1;
    s1.id = "srv-sakura-smp";
    s1.name = "Sakura SMP Local";
    s1.mcVersion = "1.21.4";
    s1.loader = LoaderType::Fabric;
    s1.loaderVersion = "0.16.10";
    s1.status = ServerStatus::Running;
    s1.onlinePlayers = 2;
    s1.maxPlayers = 8;
    s1.cpuPercent = 18.4;
    s1.ramUsedMb = 2140;
    s1.ramAllocatedMb = 4096;
    s1.address = "192.168.1.42";
    s1.port = 25565;
    s1.networkMode = NetworkMode::LAN;
    s1.associatedInstanceName = "Sakura Survival 1.21.4";
    s1.worldName = "Sakura Valley (Server Copy)";
    s1.serverPath = "~/.local/share/hikoLauncher-dev/servers/sakura-smp-local";
    s1.javaPath = "/usr/lib/jvm/java-21-openjdk/bin/java";
    s1.motd = "Sakura SMP — Hosted with hikoLauncher";
    s1.players = {
        {"HikoPlayer", true, true, true, false, "4 ms", "Online"},
        {"MinaCraft", true, false, true, false, "19 ms", "Online"},
        {"KuroBuilder", false, false, true, false, "—", "Yesterday"}
    };
    s1.serverMods = {
        sampleFabricMods()[2],
        sampleFabricMods()[3],
        sampleFabricMods()[5]
    };
    s1.consoleLines = {
        "[03:10:02] [Server thread/INFO]: Starting minecraft server version 1.21.4 (Fabric 0.16.10) [MOCK CONSOLE]",
        "[03:10:03] [Server thread/INFO]: Loading 3 server-compatible mods (excluded 4 client-only mods safely)",
        "[03:10:04] [Server thread/INFO]: Preparing level \"Sakura_Valley_Server\"",
        "[03:10:06] [Server thread/INFO]: Done (3.421s)! Listening on 192.168.1.42:25565 (LAN)",
        "[03:12:41] [Server thread/INFO]: HikoPlayer joined the game",
        "[03:15:18] [Server thread/INFO]: MinaCraft joined the game"
    };

    LocalServer s2;
    s2.id = "srv-create-lab";
    s2.name = "Create Lab Dedicated";
    s2.mcVersion = "1.21.1";
    s2.loader = LoaderType::NeoForge;
    s2.loaderVersion = "21.1.124";
    s2.status = ServerStatus::Stopped;
    s2.onlinePlayers = 0;
    s2.maxPlayers = 6;
    s2.cpuPercent = 0.0;
    s2.ramUsedMb = 0;
    s2.ramAllocatedMb = 5120;
    s2.address = "10.147.20.14";
    s2.port = 25566;
    s2.networkMode = NetworkMode::ZeroTier;
    s2.zeroTierNetworkId = "8056c2e21c000001";
    s2.associatedInstanceName = "Create Engineering Lab";
    s2.worldName = "Factory Valley";
    s2.serverPath = "~/.local/share/hikoLauncher-dev/servers/create-lab-dedicated";
    s2.javaPath = "/usr/lib/jvm/java-21-openjdk/bin/java";
    s2.motd = "Create 6.0 Engineering — ZeroTier Private";
    s2.players = {
        {"HikoPlayer", false, true, true, false, "—", "2 days ago"},
        {"TaroEng", false, false, true, false, "—", "3 days ago"}
    };
    s2.serverMods = sampleNeoForgeMods();
    s2.consoleLines = {
        "[21:44:12] [Server thread/INFO]: Server stopped cleanly (exit code 0) [MOCK LOG]"
    };

    LocalServer s3;
    s3.id = "srv-vanilla-quick";
    s3.name = "Quick Vanilla 1.21.4";
    s3.mcVersion = "1.21.4";
    s3.loader = LoaderType::Vanilla;
    s3.status = ServerStatus::Stopped;
    s3.onlinePlayers = 0;
    s3.maxPlayers = 4;
    s3.ramAllocatedMb = 2048;
    s3.address = "127.0.0.1";
    s3.port = 25567;
    s3.networkMode = NetworkMode::Localhost;
    s3.associatedInstanceName = "Minecraft 1.21.4";
    s3.worldName = "Redstone Workshop (Copy)";
    s3.serverPath = "~/.local/share/hikoLauncher-dev/servers/quick-vanilla-1.21.4";
    s3.javaPath = "/usr/lib/jvm/java-21-openjdk/bin/java";
    s3.motd = "Localhost Redstone Testing";
    s3.consoleLines = {
        "[18:02:00] [Server thread/INFO]: Ready to start (mock server record)."
    };

    return {s1, s2, s3};
}

QVector<ServerModAnalysisItem> MockData::createSampleModAnalysis(const QString& /*instanceName*/) {
    return {
        {"Fabric API", "fabric-api-0.115.0+1.21.4.jar", "0.115.0", ModSide::Both,
         ServerModDecision::RequiredDependency, true,
         "Required library for server-side Fabric mods.", "Modrinth + fabric.mod.json"},
        {"Lithium", "lithium-fabric-0.14.7+mc1.21.4.jar", "0.14.7", ModSide::Both,
         ServerModDecision::Include, true,
         "Server-safe physics & tick optimization.", "Modrinth metadata"},
        {"Waystones", "waystones-fabric-1.21.4-21.4.2.jar", "21.4.2", ModSide::Both,
         ServerModDecision::Include, true,
         "Required on both server and client for teleportation blocks.", "CurseForge + fabric.mod.json"},
        {"Balm (Missing Dep)", "balm-fabric-1.21.4-21.4.8.jar", "21.4.8", ModSide::Both,
         ServerModDecision::RequiredDependency, true,
         "Required dependency of Waystones — will be added to server mod set.", "Dependency resolver (mock)"},
        {"Sodium", "sodium-fabric-0.6.5+mc1.21.4.jar", "0.6.5", ModSide::Client,
         ServerModDecision::ExcludeClientOnly, false,
         "Client-only OpenGL renderer. Excluded from dedicated server; original client instance untouched.",
         "fabric.mod.json (environment: client)"},
        {"Iris Shaders", "iris-fabric-1.8.5+mc1.21.4.jar", "1.8.5", ModSide::Client,
         ServerModDecision::ExcludeClientOnly, false,
         "Client-only shader pipeline.", "Modrinth + fabric.mod.json"},
        {"Mod Menu", "modmenu-13.0.1.jar", "13.0.1", ModSide::Client,
         ServerModDecision::ExcludeClientOnly, false,
         "Client-only GUI screen.", "fabric.mod.json (environment: client)"},
        {"KohikoMiniTweaks", "kohiko-mini-tweaks-0.3.jar", "0.3.0", ModSide::Unknown,
         ServerModDecision::UnknownNeedsReview, false,
         "No provider metadata & environment set to '*'. Review before enabling on server.",
         "Local JAR inspection (mock)"},
        {"Distant Horizons", "DistantHorizons-2.2.1-a-1.21.4.jar", "2.2.1-a", ModSide::Client,
         ServerModDecision::PotentialConflict, false,
         "Disabled in client instance and flagged for potential dedicated server mismatch.",
         "Instance state + metadata"}
    };
}

QVector<TaskItem> MockData::createTasks() {
    return {
        {"t-1", "Download Sodium 0.6.9 (Mock)", "Sakura Survival 1.21.4", "Download",
         TaskState::Active, 68, "8.4 MB/s", "0.98 MB", "1.45 MB", "00:01", ""},
        {"t-2", "Verify Minecraft 1.21.4 Asset Index (Mock)", "Minecraft 1.21.4", "Verify",
         TaskState::Pending, 0, "—", "0 MB", "42.0 MB", "Queued", ""},
        {"t-3", "Create World Backup — Sakura Valley (Mock)", "Sakura Survival 1.21.4", "Backup",
         TaskState::Paused, 41, "Paused", "75.6 MB", "184.6 MB", "Paused", ""},
        {"t-4", "Index Local Java Runtimes", "System JVM Scan", "Install",
         TaskState::Completed, 100, "—", "3 runtimes", "3 runtimes", "Done", ""},
        {"t-5", "Fetch CurseForge Project Metadata (Mock)", "Create Engineering Lab", "Download",
         TaskState::Failed, 12, "0 B/s", "0 KB", "128 KB", "Failed",
         "CurseForge API key is not configured (HTTP 403 simulated). Configure your personal API key in Settings -> Content Sources, or switch source to Modrinth."}
    };
}

QVector<BackupItem> MockData::createBackups() {
    return {
        {"bk-1", "Sakura_Valley_PreUpdate_2026-11-28.zip", "World", "Sakura Valley (Sakura Survival 1.21.4)",
         "2026-11-28 02:15", "168.4 MB", "~/.local/share/hikoLauncher-dev/backups/Sakura_Valley_PreUpdate.zip",
         "Automatic pre-mod-update world snapshot.", true},
        {"bk-2", "Sakura_Survival_Full_2026-11-25.tar.zst", "Instance", "Sakura Survival 1.21.4",
         "2026-11-25 19:30", "540.2 MB", "~/.local/share/hikoLauncher-dev/backups/Sakura_Survival_Full.tar.zst",
         "Full instance backup including mods, configs, and worlds.", false},
        {"bk-3", "Sakura_SMP_Server_2026-11-27.tar.zst", "Local Server", "Sakura SMP Local",
         "2026-11-27 23:00", "212.9 MB", "~/.local/share/hikoLauncher-dev/backups/Sakura_SMP_Server.tar.zst",
         "Scheduled local server backup before player session.", true},
        {"bk-4", "hikoLauncher_Config_2026-11-20.zip", "Launcher Config", "Global Settings & Metadata",
         "2026-11-20 14:12", "1.4 MB", "~/.local/share/hikoLauncher-dev/backups/hikoLauncher_Config.zip",
         "Launcher preferences, templates, and provider priorities.", false}
    };
}

QVector<LogEntry> MockData::createInitialLogs() {
    return {
        {"04:10:01", LogSeverity::Info, "Launcher", "hikoLauncher 0.1.0-gui-prototype initialized (Qt 6 native Widgets)."},
        {"04:10:01", LogSeverity::Info, "Launcher", "Using isolated development data directory: ~/.local/share/hikoLauncher-dev"},
        {"04:10:01", LogSeverity::Debug, "Diagnostics", "Read-only system probe completed (RAM, CPU, /usr/lib/jvm, GameMode, MangoHud, ZeroTier)."},
        {"04:10:02", LogSeverity::Info, "Launcher", "Loaded mock datasets for Versions, Instances, Content Browser, Templates, Local Servers, Tasks, and Backups."},
        {"04:10:04", LogSeverity::Warning, "Downloader", "CurseForge provider requires an API key — mock metadata fallback active."},
        {"04:10:08", LogSeverity::Info, "Server", "Local server 'Sakura SMP Local' shown in mock Running state (no real server process started)."},
        {"04:10:12", LogSeverity::Error, "Diagnostics", "[Sample Error] Waystones 21.4.2 requires Balm >= 21.4.0 in 'Sakura Survival 1.21.4' (deterministic dependency check)."}
    };
}

} // namespace hiko
