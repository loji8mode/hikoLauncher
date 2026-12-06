#include "ServerConfigService.h"

#include "ContentArchiveReader.h"
#include "DependencyResolver.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QSaveFile>
#include <QSet>
#include <QTcpServer>

namespace hiko {

// ================= ServerPropertiesDocument =================

void ServerPropertiesDocument::setValue(const QString& key, const QString& val) {
    const QString k = key.trimmed();
    if (k.isEmpty()) return;
    values[k] = val;
    for (auto& line : lines) {
        if (line.isKeyValue && line.key == k) {
            line.value = val;
            line.rawLine = k + "=" + val;
            return;
        }
    }
    ServerPropertiesLine added;
    added.isKeyValue = true;
    added.key = k;
    added.value = val;
    added.rawLine = k + "=" + val;
    lines.push_back(added);
}

static bool parseBoolProp(const QString& v, bool fallback) {
    const QString low = v.trimmed().toLower();
    if (low == "true") return true;
    if (low == "false") return false;
    return fallback;
}

ServerPropertiesConfig ServerPropertiesDocument::toConfig() const {
    ServerPropertiesConfig c;
    c.motd = value("motd", c.motd);
    c.serverPort = qBound(1, value("server-port", QString::number(c.serverPort)).toInt(), 65535);
    c.maxPlayers = qBound(1, value("max-players", QString::number(c.maxPlayers)).toInt(), 1000);
    c.difficulty = value("difficulty", c.difficulty);
    c.gameMode = value("gamemode", c.gameMode);
    c.hardcore = parseBoolProp(value("hardcore"), c.hardcore);
    c.pvp = parseBoolProp(value("pvp"), c.pvp);
    c.spawnProtection = qBound(0, value("spawn-protection", QString::number(c.spawnProtection)).toInt(), 256);
    c.viewDistance = qBound(3, value("view-distance", QString::number(c.viewDistance)).toInt(), 32);
    c.simulationDistance = qBound(3, value("simulation-distance", QString::number(c.simulationDistance)).toInt(), 32);
    c.whiteList = parseBoolProp(value("white-list"), c.whiteList);
    c.onlineMode = parseBoolProp(value("online-mode"), c.onlineMode);
    c.serverIp = hasKey("server-ip") ? value("server-ip") : c.serverIp;
    c.levelName = value("level-name", c.levelName);
    if (c.levelName.trimmed().isEmpty()) c.levelName = "world";
    c.levelSeed = value("level-seed", c.levelSeed);
    c.levelType = value("level-type", c.levelType);
    c.allowFlight = parseBoolProp(value("allow-flight"), c.allowFlight);
    return c;
}

void ServerPropertiesDocument::applyConfig(const ServerPropertiesConfig& c) {
    setValue("motd", c.motd);
    setValue("server-port", QString::number(qBound(1, c.serverPort, 65535)));
    setValue("max-players", QString::number(qBound(1, c.maxPlayers, 1000)));
    setValue("difficulty", c.difficulty.trimmed().isEmpty() ? QStringLiteral("normal") : c.difficulty.trimmed());
    setValue("gamemode", c.gameMode.trimmed().isEmpty() ? QStringLiteral("survival") : c.gameMode.trimmed());
    setValue("hardcore", c.hardcore ? QStringLiteral("true") : QStringLiteral("false"));
    setValue("pvp", c.pvp ? QStringLiteral("true") : QStringLiteral("false"));
    setValue("spawn-protection", QString::number(qBound(0, c.spawnProtection, 256)));
    setValue("view-distance", QString::number(qBound(3, c.viewDistance, 32)));
    setValue("simulation-distance", QString::number(qBound(3, c.simulationDistance, 32)));
    setValue("white-list", c.whiteList ? QStringLiteral("true") : QStringLiteral("false"));
    setValue("online-mode", c.onlineMode ? QStringLiteral("true") : QStringLiteral("false"));
    setValue("server-ip", c.serverIp.trimmed());
    setValue("level-name", c.levelName.trimmed().isEmpty() ? QStringLiteral("world") : c.levelName.trimmed());
    setValue("level-seed", c.levelSeed);
    if (!c.levelType.trimmed().isEmpty()) setValue("level-type", c.levelType.trimmed());
    setValue("allow-flight", c.allowFlight ? QStringLiteral("true") : QStringLiteral("false"));
}

QByteArray ServerPropertiesDocument::serialize() const {
    QString out;
    for (const auto& l : lines) {
        if (l.isKeyValue) {
            out += l.key + "=" + l.value + "\n";
        } else {
            out += l.rawLine + "\n";
        }
    }
    return out.toUtf8();
}

// ================= server.properties I/O =================

ServerPropertiesDocument ServerConfigService::parsePropertiesBytes(const QByteArray& rawBytes) {
    ServerPropertiesDocument doc;
    const QString text = QString::fromUtf8(rawBytes);
    const QStringList rawLines = text.split('\n');
    for (int i = 0; i < rawLines.size(); ++i) {
        QString line = rawLines[i];
        if (line.endsWith('\r')) line.chop(1);
        if (i == rawLines.size() - 1 && line.isEmpty() && !rawBytes.isEmpty()) continue;

        const QString trimmed = line.trimmed();
        ServerPropertiesLine entry;
        entry.rawLine = line;
        if (!trimmed.isEmpty() && !trimmed.startsWith('#') && !trimmed.startsWith('!')) {
            const int eqIdx = line.indexOf('=');
            if (eqIdx > 0) {
                entry.isKeyValue = true;
                entry.key = line.left(eqIdx).trimmed();
                entry.value = line.mid(eqIdx + 1);
                doc.values[entry.key] = entry.value;
            }
        }
        doc.lines.push_back(entry);
    }
    return doc;
}

bool ServerConfigService::loadPropertiesFile(const QString& serverRuntimeDir,
                                             ServerPropertiesDocument* outDoc,
                                             QString* errorOut) {
    if (!outDoc) return false;
    const QString path = QDir::cleanPath(serverRuntimeDir) + "/server.properties";
    QFile f(path);
    if (!f.exists()) {
        *outDoc = ServerPropertiesDocument();
        outDoc->lines.push_back({false, "#Minecraft server properties", {}, {}});
        outDoc->applyConfig(ServerPropertiesConfig());
        return true;
    }
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = "Could not read server.properties: " + f.errorString();
        return false;
    }
    *outDoc = parsePropertiesBytes(f.readAll());
    return true;
}

bool ServerConfigService::savePropertiesFile(const QString& serverRuntimeDir,
                                             const ServerPropertiesDocument& doc,
                                             QString* errorOut) {
    if (serverRuntimeDir.trimmed().isEmpty()) {
        if (errorOut) *errorOut = "Server directory is empty.";
        return false;
    }
    QDir().mkpath(serverRuntimeDir);
    const QString path = QDir::cleanPath(serverRuntimeDir) + "/server.properties";
    QSaveFile sf(path);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = "Could not open server.properties for writing: " + sf.errorString();
        return false;
    }
    sf.write(doc.serialize());
    if (!sf.commit()) {
        if (errorOut) *errorOut = "Could not commit server.properties: " + sf.errorString();
        return false;
    }
    return true;
}

bool ServerConfigService::ensureInitialProperties(const QString& serverRuntimeDir,
                                                  const ServerPropertiesConfig& initialCfg,
                                                  bool overwriteExisting,
                                                  QString* errorOut) {
    const QString path = QDir::cleanPath(serverRuntimeDir) + "/server.properties";
    if (!overwriteExisting && QFileInfo::exists(path)) {
        return true;
    }
    ServerPropertiesDocument doc;
    doc.lines.push_back({false, "#Minecraft server properties (managed by hikoLauncher)", {}, {}});
    doc.lines.push_back({false, "#" + QDateTime::currentDateTimeUtc().toString(Qt::ISODate), {}, {}});
    doc.applyConfig(initialCfg);
    return savePropertiesFile(serverRuntimeDir, doc, errorOut);
}

// ================= Explicit Minecraft EULA (§14) =================

QString ServerConfigService::eulaFilePath(const QString& serverRuntimeDir) {
    return QDir::cleanPath(serverRuntimeDir) + "/eula.txt";
}

bool ServerConfigService::isEulaAcceptedOnDisk(const QString& serverRuntimeDir) {
    QFile f(eulaFilePath(serverRuntimeDir));
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QString text = QString::fromUtf8(f.readAll());
    for (const QString& raw : text.split('\n')) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;
        const int eq = line.indexOf('=');
        if (eq > 0 && line.left(eq).trimmed().compare("eula", Qt::CaseInsensitive) == 0) {
            return line.mid(eq + 1).trimmed().compare("true", Qt::CaseInsensitive) == 0;
        }
    }
    return false;
}

bool ServerConfigService::writeEulaFile(const QString& serverRuntimeDir,
                                        bool accepted,
                                        QString* errorOut) {
    if (serverRuntimeDir.trimmed().isEmpty()) {
        if (errorOut) *errorOut = "Server directory is empty.";
        return false;
    }
    QDir().mkpath(serverRuntimeDir);
    QSaveFile sf(eulaFilePath(serverRuntimeDir));
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = "Could not write eula.txt: " + sf.errorString();
        return false;
    }
    const QString body = QString(
        "#By changing the setting below to TRUE you are indicating your agreement to our EULA (%1).\n"
        "#%2\n"
        "eula=%3\n")
        .arg(QString::fromLatin1(kMinecraftEulaUrl),
             QDateTime::currentDateTimeUtc().toString(Qt::ISODate),
             accepted ? QStringLiteral("true") : QStringLiteral("false"));
    sf.write(body.toUtf8());
    if (!sf.commit()) {
        if (errorOut) *errorOut = "Could not commit eula.txt: " + sf.errorString();
        return false;
    }
    return true;
}

// ================= Port Availability Check (§19) =================

bool ServerConfigService::checkPortAvailable(const QString& bindAddress,
                                             int port,
                                             QString* reasonOut) {
    if (port < 1 || port > 65535) {
        if (reasonOut) *reasonOut = QString("Invalid server port %1 (must be 1–65535).").arg(port);
        return false;
    }
    QHostAddress addr(QHostAddress::LocalHost);
    const QString trimmed = bindAddress.trimmed();
    if (trimmed.isEmpty() || trimmed == "0.0.0.0") {
        addr = QHostAddress::AnyIPv4;
    } else if (trimmed == "::") {
        addr = QHostAddress::AnyIPv6;
    } else if (!addr.setAddress(trimmed)) {
        if (reasonOut) *reasonOut = QString("Invalid bind IP address '%1'.").arg(trimmed);
        return false;
    }

    QTcpServer probe;
    if (!probe.listen(addr, static_cast<quint16>(port))) {
        if (reasonOut) {
            *reasonOut = QString("Port %1 on %2 is already in use or unavailable (%3). "
                                 "Stop the conflicting service or choose another port in Server Settings.")
                             .arg(port)
                             .arg(trimmed.isEmpty() ? QStringLiteral("0.0.0.0") : trimmed,
                                  probe.errorString());
        }
        return false;
    }
    probe.close();
    return true;
}

// ================= World Inspection, Compatibility & Copy (§11C, §22, §23) =================

static QString gameTypeLabel(int gt, bool hc) {
    if (hc) return "Hardcore";
    switch (gt) {
        case 0: return "Survival";
        case 1: return "Creative";
        case 2: return "Adventure";
        case 3: return "Spectator";
        default: return "Unknown";
    }
}

static qint64 computeDirectorySizeBytes(const QString& dirPath) {
    qint64 total = 0;
    QDirIterator it(dirPath, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

static QVector<int> parseVersionTuple(const QString& ver) {
    QVector<int> nums;
    QString cur;
    for (const QChar c : ver) {
        if (c.isDigit()) {
            cur.append(c);
        } else if (!cur.isEmpty()) {
            nums.push_back(cur.toInt());
            cur.clear();
            if (nums.size() >= 3) break;
        }
    }
    if (!cur.isEmpty() && nums.size() < 3) nums.push_back(cur.toInt());
    while (nums.size() < 3) nums.push_back(0);
    return nums;
}

static int compareSimpleMcVersions(const QString& a, const QString& b) {
    const auto va = parseVersionTuple(a);
    const auto vb = parseVersionTuple(b);
    for (int i = 0; i < 3; ++i) {
        if (va[i] < vb[i]) return -1;
        if (va[i] > vb[i]) return 1;
    }
    return 0;
}

ServerWorldInspection ServerConfigService::inspectWorldSource(const QString& sourcePath,
                                                              const QString& targetMcVersion) {
    ServerWorldInspection out;
    out.sourcePath = QDir::cleanPath(sourcePath);
    const QFileInfo fi(out.sourcePath);
    if (!fi.exists()) {
        out.errorMessage = "World path does not exist: " + out.sourcePath;
        return out;
    }

    WorldLevelDatInfo lvl;
    if (fi.isDir()) {
        out.isArchive = false;
        const QString lvlPath = out.sourcePath + "/level.dat";
        if (!QFileInfo::exists(lvlPath)) {
            out.errorMessage = "Selected directory does not contain a valid Minecraft level.dat file.";
            return out;
        }
        lvl = ContentArchiveReader::parseLevelDatFile(lvlPath);
        if (!lvl.valid) {
            out.errorMessage = "Failed parsing world level.dat: " + lvl.error;
            return out;
        }
        out.hasOverworld = QDir(out.sourcePath + "/region").exists() || QFileInfo::exists(lvlPath);
        out.hasNether = QDir(out.sourcePath + "/DIM-1").exists();
        out.hasEnd = QDir(out.sourcePath + "/DIM1").exists();
        const QDir dimsDir(out.sourcePath + "/dimensions");
        if (dimsDir.exists()) {
            for (const QString& ns : dimsDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
                out.customDimensions << ns;
            }
        }
        out.totalSizeBytes = computeDirectorySizeBytes(out.sourcePath);
    } else if (fi.isFile() && out.sourcePath.endsWith(".zip", Qt::CaseInsensitive)) {
        out.isArchive = true;
        QVector<ZipEntryInfo> entries;
        QString zErr;
        if (!ContentArchiveReader::inspectZipEntries(out.sourcePath, &entries,
                                                     ContentArchiveReader::kDefaultMaxExtractFiles,
                                                     ContentArchiveReader::kDefaultMaxExtractBytes, &zErr)) {
            out.errorMessage = "Invalid or unsafe world ZIP archive: " + zErr;
            return out;
        }
        QString levelDatEntry;
        QString prefix;
        for (const auto& e : entries) {
            if (!e.isSafePath || e.isSymlink) {
                out.errorMessage = "World archive contains unsafe path or symlink: " + e.rawPath;
                return out;
            }
            out.totalSizeBytes += e.uncompressedSize;
            if (e.normalizedPath == "level.dat" || e.normalizedPath.endsWith("/level.dat")) {
                if (levelDatEntry.isEmpty() || e.normalizedPath.size() < levelDatEntry.size()) {
                    levelDatEntry = e.normalizedPath;
                }
            }
        }
        if (levelDatEntry.isEmpty()) {
            out.errorMessage = "World ZIP archive does not contain a level.dat file.";
            return out;
        }
        const int slash = levelDatEntry.lastIndexOf('/');
        prefix = (slash >= 0) ? levelDatEntry.left(slash + 1) : QString();
        const auto rd = ContentArchiveReader::readZipEntry(out.sourcePath, levelDatEntry,
                                                           ContentArchiveReader::kDefaultMaxLevelDatBytes);
        if (!rd.ok) {
            out.errorMessage = "Could not read level.dat from world archive: " + rd.error;
            return out;
        }
        lvl = ContentArchiveReader::parseLevelDatBytes(rd.data);
        if (!lvl.valid) {
            out.errorMessage = "Failed parsing level.dat inside archive: " + lvl.error;
            return out;
        }
        out.hasOverworld = true;
        for (const auto& e : entries) {
            if (!prefix.isEmpty() && !e.normalizedPath.startsWith(prefix)) continue;
            const QString rel = e.normalizedPath.mid(prefix.size());
            if (rel.startsWith("DIM-1/")) out.hasNether = true;
            else if (rel.startsWith("DIM1/")) out.hasEnd = true;
            else if (rel.startsWith("dimensions/")) {
                const QStringList p = rel.split('/', Qt::SkipEmptyParts);
                if (p.size() >= 2 && !out.customDimensions.contains(p[1])) out.customDimensions << p[1];
            }
        }
    } else {
        out.errorMessage = "Unsupported world source (select a Minecraft world folder or .zip archive).";
        return out;
    }

    out.valid = true;
    out.levelName = lvl.levelName.isEmpty() ? fi.completeBaseName() : lvl.levelName;
    out.mcVersionName = lvl.versionName;
    out.dataVersion = lvl.dataVersion;
    out.gameMode = gameTypeLabel(lvl.gameType, lvl.hardcore);
    out.seedText = lvl.hasSeed ? QString::number(lvl.seed) : QString();

    if (!out.hasNether) {
        out.warnings << "Nether dimension (DIM-1) has not been generated yet (will generate normally on first portal entry).";
    }
    if (!out.hasEnd) {
        out.warnings << "End dimension (DIM1) has not been generated yet (will generate normally on first portal entry).";
    }
    if (!out.customDimensions.isEmpty()) {
        out.warnings << QString("World contains custom/modded dimensions (%1) — ensure matching mods/datapacks are installed on the server.")
                            .arg(out.customDimensions.join(", "));
    }

    if (!targetMcVersion.trimmed().isEmpty() && !out.mcVersionName.trimmed().isEmpty()) {
        const int cmp = compareSimpleMcVersions(out.mcVersionName, targetMcVersion);
        if (cmp > 0) {
            out.isUnsafeDowngrade = true;
            out.warnings << QString("UNSAFE DOWNGRADE: World was last saved on Minecraft %1, which is NEWER than target server %2. "
                                    "Downgrading a Minecraft world can corrupt chunks and entities.")
                                .arg(out.mcVersionName, targetMcVersion);
        } else if (cmp < 0) {
            out.warnings << QString("Version mismatch: World was saved on Minecraft %1 and will be upgraded when loaded on %2. "
                                    "Your original client world remains untouched.")
                                .arg(out.mcVersionName, targetMcVersion);
        }
    }
    return out;
}

bool ServerConfigService::copyWorldToServer(const QString& sourcePath,
                                            const QString& serverRuntimeDir,
                                            const QString& levelName,
                                            bool overwriteExisting,
                                            QString* errorOut) {
    const QString safeLevel = levelName.trimmed().isEmpty() ? QStringLiteral("world") : levelName.trimmed();
    if (!DataPaths::isSafeSingleFileName(safeLevel)) {
        if (errorOut) *errorOut = "Invalid server level-name: " + safeLevel;
        return false;
    }
    const auto insp = inspectWorldSource(sourcePath);
    if (!insp.valid) {
        if (errorOut) *errorOut = insp.errorMessage;
        return false;
    }

    const QString destDir = QDir::cleanPath(serverRuntimeDir) + "/" + safeLevel;
    if (QDir(destDir).exists()) {
        if (!overwriteExisting) {
            if (errorOut) *errorOut = QString("Server world directory '%1' already exists.").arg(safeLevel);
            return false;
        }
        if (!DataPaths::safeRemoveDirectoryInside(serverRuntimeDir, destDir, errorOut)) {
            return false;
        }
    }

    if (!insp.isArchive) {
        // Deep copy with ZERO symlinks / ZERO hardlinks so client world is 100% isolated (§11C, §23).
        return DataPaths::safeCopyDirectoryNoSymlinks(sourcePath, destDir, errorOut);
    }

    // Archive extraction: determine level.dat prefix and extract safely with zero symlinks
    QVector<ZipEntryInfo> entries;
    if (!ContentArchiveReader::inspectZipEntries(sourcePath, &entries,
                                                 ContentArchiveReader::kDefaultMaxExtractFiles,
                                                 ContentArchiveReader::kDefaultMaxExtractBytes, errorOut)) {
        return false;
    }
    QString levelDatEntry;
    for (const auto& e : entries) {
        if (e.normalizedPath == "level.dat" || e.normalizedPath.endsWith("/level.dat")) {
            if (levelDatEntry.isEmpty() || e.normalizedPath.size() < levelDatEntry.size()) {
                levelDatEntry = e.normalizedPath;
            }
        }
    }
    const int slash = levelDatEntry.lastIndexOf('/');
    const QString prefix = (slash >= 0) ? levelDatEntry.left(slash + 1) : QString();
    return ContentArchiveReader::extractZipSafely(sourcePath, destDir, prefix,
                                                  ContentArchiveReader::kDefaultMaxExtractFiles,
                                                  ContentArchiveReader::kDefaultMaxExtractBytes,
                                                  errorOut);
}

bool ServerConfigService::exportServerWorldToZip(const QString& serverRuntimeDir,
                                                 const QString& levelName,
                                                 const QString& destZipPath,
                                                 QString* errorOut) {
    const QString safeLevel = levelName.trimmed().isEmpty() ? QStringLiteral("world") : levelName.trimmed();
    if (!DataPaths::isSafeSingleFileName(safeLevel)) {
        if (errorOut) *errorOut = "Invalid world name.";
        return false;
    }
    const QString worldDir = QDir::cleanPath(serverRuntimeDir) + "/" + safeLevel;
    if (!QFileInfo::exists(worldDir + "/level.dat")) {
        if (errorOut) *errorOut = "Server world has not been generated yet (no level.dat found).";
        return false;
    }
    return ContentArchiveReader::createZipFromDirectory(worldDir, destZipPath, safeLevel, errorOut);
}

QVector<ServerWorldInspection> ServerConfigService::listServerWorlds(const QString& serverRuntimeDir,
                                                                     const QString& targetMcVersion) {
    QVector<ServerWorldInspection> out;
    const QDir dir(serverRuntimeDir);
    if (!dir.exists()) return out;
    for (const QString& sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (sub == "mods" || sub == "config" || sub == "logs" || sub == "libraries" || sub == "versions" || sub == "crash-reports") {
            continue;
        }
        const QString cand = dir.filePath(sub);
        if (QFileInfo::exists(cand + "/level.dat")) {
            auto info = inspectWorldSource(cand, targetMcVersion);
            if (info.valid) {
                info.levelName = sub; // Preserve exact folder name used in server.properties level-name
                out.push_back(info);
            }
        }
    }
    return out;
}

// ================= Conservative Profile-to-Server Copy (§11B, §21, §23) =================

QVector<ProfileModCopyCandidate> ServerConfigService::analyzeProfileModsForServerCopy(
    const QVector<InstalledContentItem>& installedMods) {
    // Conservative, metadata-backed client-only identification (full automatic filtering is Milestone 4.1).
    static const QSet<QString> kKnownClientOnlyModIds = {
        "sodium", "iris", "reeses-sodium-options", "sodium-extra", "indium",
        "entityculling", "immediatelyfast", "lambdynamiclights", "modmenu",
        "customskinloader", "continuity", "zoomify", "appleskin", "xaerominimap",
        "xaeroworldmap", "journeymap", "oculus", "embeddium", "rubidium",
        "sound_physics_remastered", "presencefootsteps", "visuality", "eatinganimationid",
        "chat_heads", "blur", "dynamic_fps", "controlify", "freecam", "litematica"
    };

    QVector<ProfileModCopyCandidate> out;
    out.reserve(installedMods.size());
    for (const auto& mod : installedMods) {
        if (mod.type != LocalContentType::Mod) continue;
        ProfileModCopyCandidate c;
        c.relativePath = mod.relativePath;
        c.absolutePath = mod.absolutePath;
        c.displayName = mod.displayName.isEmpty() ? mod.fileName : mod.displayName;
        c.modId = mod.modId;
        c.version = mod.version;
        c.enabled = mod.enabled;

        const QString lowId = mod.modId.trimmed().toLower();
        if (kKnownClientOnlyModIds.contains(lowId)) {
            c.hint = ProfileModServerSideHint::LikelyClientOnly;
            c.reason = "Known client-side rendering/UI mod — unchecked by default (dedicated servers do not render graphics).";
            c.selectedByDefault = false;
        } else if (!mod.enabled) {
            c.hint = ProfileModServerSideHint::UnknownReview;
            c.reason = "Disabled in source client profile — unchecked by default.";
            c.selectedByDefault = false;
        } else {
            c.hint = ProfileModServerSideHint::UnknownReview;
            c.reason = "Review server compatibility before starting (conservative copy; full automatic server filtering is scheduled for Milestone 4.1).";
            c.selectedByDefault = true;
        }
        out.push_back(c);
    }
    return out;
}

QStringList ServerConfigService::listCopyableProfileConfigs(const QString& profileGameDir) {
    QStringList out;
    const QString cfgRoot = QDir::cleanPath(profileGameDir) + "/config";
    if (!QDir(cfgRoot).exists()) return out;

    // Never copy client-only rendering/skin configs automatically
    static const QStringList kSkipPrefixes = {
        "iris", "sodium", "reeses-sodium", "entityculling", "modmenu", "customskinloader", "xaero"
    };

    QDirIterator it(cfgRoot, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    const QDir base(profileGameDir);
    while (it.hasNext()) {
        it.next();
        const QString rel = base.relativeFilePath(it.filePath());
        const QString fname = it.fileName().toLower();
        bool skip = false;
        for (const QString& p : kSkipPrefixes) {
            if (fname.startsWith(p)) { skip = true; break; }
        }
        if (!skip && DataPaths::isSafeRelativePath(rel)) {
            out << rel;
        }
    }
    out.sort(Qt::CaseInsensitive);
    return out;
}

bool ServerConfigService::copySelectedProfileContentToServer(const QString& profileGameDir,
                                                             const QString& serverRuntimeDir,
                                                             const QStringList& selectedModRelPaths,
                                                             const QStringList& selectedConfigRelPaths,
                                                             int* copiedFilesOut,
                                                             QString* errorOut) {
    int copied = 0;
    const QString normSrc = QDir::cleanPath(profileGameDir);
    const QString normDst = QDir::cleanPath(serverRuntimeDir);

    auto copyRel = [&](const QString& rel, const QString& allowedTopDir) -> bool {
        if (!DataPaths::isSafeRelativePath(rel) || !rel.startsWith(allowedTopDir + "/")) {
            if (errorOut) *errorOut = "Unsafe or disallowed relative path for server copy: " + rel;
            return false;
        }
        const QString srcFile = QDir::cleanPath(normSrc + "/" + rel);
        const QFileInfo sfi(srcFile);
        if (!sfi.exists() || !sfi.isFile() || sfi.isSymLink()) {
            return true; // Skip missing or symlinks safely
        }
        const QString dstFile = QDir::cleanPath(normDst + "/" + rel);
        if (!DataPaths::isPathStrictlyInside(normDst, dstFile)) {
            if (errorOut) *errorOut = "Destination path escaped server directory: " + rel;
            return false;
        }
        QDir().mkpath(QFileInfo(dstFile).absolutePath());
        QFile::remove(dstFile);
        if (!QFile::copy(srcFile, dstFile)) {
            if (errorOut) *errorOut = "Failed copying file into server directory: " + rel;
            return false;
        }
        ++copied;
        return true;
    };

    for (const QString& rel : selectedModRelPaths) {
        if (!copyRel(rel, "mods")) return false;
    }
    for (const QString& rel : selectedConfigRelPaths) {
        if (!copyRel(rel, "config")) return false;
    }

    if (copiedFilesOut) *copiedFilesOut = copied;
    return true;
}

// ================= Independent Server Mod Management (§21) =================

GameProfile ServerConfigService::makeSyntheticServerProfile(const DedicatedServerRecord& server) {
    GameProfile p;
    p.id = "server:" + server.id;
    p.name = server.name;
    p.mcVersion = server.mcVersion;
    p.loader = server.loader;
    p.loaderVersion = server.loaderVersion;
    p.installPath = server.rootDir;
    p.gameDir = server.runtimeDir;
    p.installed = (server.installState == ServerInstallState::Installed);
    return p;
}

QVector<InstalledContentItem> ServerConfigService::scanServerMods(const DedicatedServerRecord& server) {
    QVector<InstalledContentItem> items;
    const QDir modsDir(server.runtimeDir + "/mods");
    if (!modsDir.exists()) return items;

    const GameProfile synth = makeSyntheticServerProfile(server);
    const QFileInfoList files = modsDir.entryInfoList(QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase);
    for (const auto& fi : files) {
        const QString fname = fi.fileName();
        const bool isJar = fname.endsWith(".jar", Qt::CaseInsensitive);
        const bool isDisabledJar = fname.endsWith(".jar.disabled", Qt::CaseInsensitive);
        if (!isJar && !isDisabledJar) continue;
        InstalledContentItem item = ContentMetadataParser::parseModFile(
            synth.id,
            server.runtimeDir,
            fi.absoluteFilePath());
        item.enabled = isJar;
        items.push_back(item);
    }

    ContentMetadataParser::analyzeModsCompatibility(synth, items);
    return items;
}

bool ServerConfigService::addLocalServerMod(const DedicatedServerRecord& server,
                                            const QString& sourceJarPath,
                                            QString* installedPathOut,
                                            QString* errorOut) {
    const QFileInfo fi(sourceJarPath);
    if (!fi.exists() || !fi.isFile() || !fi.fileName().endsWith(".jar", Qt::CaseInsensitive)) {
        if (errorOut) *errorOut = "Please select a valid .jar mod file.";
        return false;
    }
    QString zErr;
    if (!ContentArchiveReader::isValidZipFile(sourceJarPath, &zErr)) {
        if (errorOut) *errorOut = "Selected file is not a valid JAR archive: " + zErr;
        return false;
    }
    if (!DataPaths::isSafeSingleFileName(fi.fileName())) {
        if (errorOut) *errorOut = "Unsafe mod filename.";
        return false;
    }
    const QString modsDir = server.runtimeDir + "/mods";
    QDir().mkpath(modsDir);
    const QString dest = modsDir + "/" + fi.fileName();
    if (QFileInfo::exists(dest)) {
        if (errorOut) *errorOut = QString("Mod '%1' already exists in this server's mods folder.").arg(fi.fileName());
        return false;
    }
    if (!QFile::copy(sourceJarPath, dest)) {
        if (errorOut) *errorOut = "Failed copying mod JAR into server mods directory.";
        return false;
    }
    if (installedPathOut) *installedPathOut = dest;
    return true;
}

bool ServerConfigService::setServerModEnabled(const DedicatedServerRecord& server,
                                              const QString& relativePath,
                                              bool enabled,
                                              QString* newRelativePathOut,
                                              QString* errorOut) {
    if (!DataPaths::isSafeRelativePath(relativePath) || !relativePath.startsWith("mods/")) {
        if (errorOut) *errorOut = "Invalid server mod path.";
        return false;
    }
    const QString curAbs = QDir::cleanPath(server.runtimeDir + "/" + relativePath);
    if (!QFileInfo::exists(curAbs)) {
        if (errorOut) *errorOut = "Mod file no longer exists on disk.";
        return false;
    }

    QString targetRel = relativePath;
    if (enabled && relativePath.endsWith(".disabled", Qt::CaseInsensitive)) {
        targetRel.chop(9);
    } else if (!enabled && !relativePath.endsWith(".disabled", Qt::CaseInsensitive)) {
        targetRel += ".disabled";
    } else {
        if (newRelativePathOut) *newRelativePathOut = relativePath;
        return true;
    }

    const QString targetAbs = QDir::cleanPath(server.runtimeDir + "/" + targetRel);
    if (!DataPaths::isPathStrictlyInside(server.runtimeDir + "/mods", targetAbs)) {
        if (errorOut) *errorOut = "Target mod path escaped server mods directory.";
        return false;
    }
    if (QFileInfo::exists(targetAbs)) {
        if (errorOut) *errorOut = "A mod file with the target name already exists.";
        return false;
    }
    if (!QFile::rename(curAbs, targetAbs)) {
        if (errorOut) *errorOut = "Failed toggling mod file state on disk.";
        return false;
    }
    if (newRelativePathOut) *newRelativePathOut = targetRel;
    return true;
}

bool ServerConfigService::removeServerMod(const DedicatedServerRecord& server,
                                          const QString& relativePath,
                                          QString* errorOut) {
    if (!DataPaths::isSafeRelativePath(relativePath) || !relativePath.startsWith("mods/")) {
        if (errorOut) *errorOut = "Invalid server mod path.";
        return false;
    }
    const QString abs = QDir::cleanPath(server.runtimeDir + "/" + relativePath);
    if (!DataPaths::isPathStrictlyInside(server.runtimeDir + "/mods", abs)) {
        if (errorOut) *errorOut = "Mod path escaped server mods directory.";
        return false;
    }
    if (!QFileInfo::exists(abs)) return true;
    if (!QFile::remove(abs)) {
        if (errorOut) *errorOut = "Failed deleting server mod file.";
        return false;
    }
    return true;
}

} // namespace hiko
