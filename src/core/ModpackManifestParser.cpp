#include "ModpackManifestParser.h"
#include "ContentArchiveReader.h"
#include "ContentMetadataParser.h"
#include "DataPaths.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUrl>

namespace hiko {

namespace {

ModpackEnvRequirement parseModrinthEnv(const QString& val) {
    const QString lower = val.trimmed().toLower();
    if (lower == "unsupported") return ModpackEnvRequirement::Unsupported;
    if (lower == "optional") return ModpackEnvRequirement::Optional;
    return ModpackEnvRequirement::Required;
}

bool isValidHttpsUrl(const QString& raw) {
    const QUrl u(raw.trimmed());
    if (!u.isValid()) return false;
    if (u.scheme().compare("https", Qt::CaseInsensitive) != 0) return false;
    if (u.host().trimmed().isEmpty()) return false;
    if (!u.userInfo().isEmpty()) return false;
    return true;
}

QString sha256Hex(const QByteArray& data) {
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

// Reject unsafe filenames/paths that could escape profile gameDir or overwrite sensitive files.
bool isForbiddenOverrideTarget(const QString& normRelPath) {
    const QString lower = normRelPath.toLower();
    if (lower.contains("provider_secrets.ini")
        || lower.endsWith("hiko.sqlite")
        || lower.endsWith(".sqlite-wal")
        || lower.endsWith(".sqlite-shm")) {
        return true;
    }
    return false;
}

} // namespace

bool ModpackManifestParser::isSafeModpackRelativePath(const QString& rawPath, QString* normalizedOut) {
    QString s = rawPath.trimmed();
    if (s.isEmpty() || s.size() > 512) return false;
    if (s.contains('\0') || s.contains('\\')) return false;
    if (s.startsWith('/') || (s.size() >= 2 && s[1] == ':')) return false;

    const QStringList parts = s.split('/', Qt::KeepEmptyParts);
    QStringList clean;
    for (const QString& p : parts) {
        if (p.isEmpty() || p == ".") return false;
        if (p == "..") return false;
        for (const QChar c : p) {
            if (c.unicode() < 32) return false;
        }
        clean.push_back(p);
    }
    if (clean.isEmpty()) return false;
    const QString joined = clean.join('/');
    if (isForbiddenOverrideTarget(joined)) return false;
    if (normalizedOut) *normalizedOut = joined;
    return true;
}

bool ModpackManifestParser::parseCurseForgeLoaderId(const QString& rawId,
                                                    LoaderType* loaderOut,
                                                    QString* loaderVersionOut) {
    const QString s = rawId.trimmed();
    if (s.isEmpty()) return false;
    const int dash = s.indexOf('-');
    if (dash <= 0 || dash + 1 >= s.size()) return false;
    const QString family = s.left(dash).toLower();
    const QString ver = s.mid(dash + 1).trimmed();
    if (!DataPaths::isValidLoaderVersion(ver)) return false;

    if (family == "forge") {
        if (loaderOut) *loaderOut = LoaderType::Forge;
        if (loaderVersionOut) *loaderVersionOut = ver;
        return true;
    }
    if (family == "fabric") {
        if (loaderOut) *loaderOut = LoaderType::Fabric;
        if (loaderVersionOut) *loaderVersionOut = ver;
        return true;
    }
    if (family == "neoforge") {
        if (loaderOut) *loaderOut = LoaderType::NeoForge;
        if (loaderVersionOut) *loaderVersionOut = ver;
        return true;
    }
    return false;
}

int ModpackManifestParser::recommendedJavaMajorForMc(const QString& mcVersion) {
    if (mcVersion.trimmed().isEmpty()) return 21;
    if (ContentMetadataParser::compareVersions(mcVersion, "1.20.5") >= 0) return 21;
    if (ContentMetadataParser::compareVersions(mcVersion, "1.17") >= 0) return 17;
    return 8;
}

ModpackManifest ModpackManifestParser::parseModrinthIndexJson(const QByteArray& jsonBytes,
                                                                const QVector<ModpackOverrideEntry>& overrides,
                                                                int excludedServerOverrides) {
    ModpackManifest m;
    m.format = ModpackFormat::ModrinthMrpack;
    m.providerId = ProviderId::Modrinth;
    m.rawManifestJson = QString::fromUtf8(jsonBytes);
    m.manifestSha256 = sha256Hex(jsonBytes);
    m.overrides = overrides;
    m.excludedServerOverrideCount = excludedServerOverrides;

    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        m.errorMessage = "Malformed modrinth.index.json: " + pe.errorString();
        return m;
    }

    const QJsonObject root = doc.object();
    m.formatVersion = root.value("formatVersion").toInt(-1);
    if (m.formatVersion != 1) {
        m.errorMessage = QString("Unsupported Modrinth modpack formatVersion (%1). Only formatVersion 1 is supported.")
                             .arg(m.formatVersion);
        return m;
    }

    const QString game = root.value("game").toString().trimmed().toLower();
    if (game != "minecraft") {
        m.errorMessage = QString("Unsupported Modrinth pack game '%1' (expected 'minecraft').").arg(game);
        return m;
    }

    m.name = root.value("name").toString().trimmed();
    m.version = root.value("versionId").toString().trimmed();
    m.description = root.value("summary").toString().trimmed();
    if (m.name.isEmpty()) m.name = "Modrinth Modpack";

    // Parse exact dependencies (minecraft + loader)
    const QJsonObject deps = root.value("dependencies").toObject();
    m.mcVersion = deps.value("minecraft").toString().trimmed();
    if (m.mcVersion.isEmpty() || !DataPaths::isValidVersionId(m.mcVersion)) {
        m.errorMessage = "Modrinth modpack manifest is missing a valid Minecraft version dependency.";
        return m;
    }
    m.recommendedJavaMajor = recommendedJavaMajorForMc(m.mcVersion);

    int loaderCount = 0;
    if (deps.contains("fabric-loader")) {
        m.loader = LoaderType::Fabric;
        m.loaderVersion = deps.value("fabric-loader").toString().trimmed();
        ++loaderCount;
    }
    if (deps.contains("forge")) {
        m.loader = LoaderType::Forge;
        m.loaderVersion = deps.value("forge").toString().trimmed();
        ++loaderCount;
    }
    if (deps.contains("neoforge")) {
        m.loader = LoaderType::NeoForge;
        m.loaderVersion = deps.value("neoforge").toString().trimmed();
        ++loaderCount;
    }
    if (deps.contains("quilt-loader")) {
        m.rawLoaderIdentifier = "quilt-loader " + deps.value("quilt-loader").toString().trimmed();
        m.errorMessage = QString("This modpack requires Quilt Loader (%1), which is not supported in hikoLauncher v0.3.2.")
                             .arg(deps.value("quilt-loader").toString().trimmed());
        return m;
    }
    if (loaderCount > 1) {
        m.errorMessage = "Malformed Modrinth modpack manifest: declares multiple competing mod loaders.";
        return m;
    }
    if (loaderCount == 1 && !DataPaths::isValidLoaderVersion(m.loaderVersion)) {
        m.errorMessage = QString("Invalid loader version '%1' in Modrinth modpack manifest.").arg(m.loaderVersion);
        return m;
    }

    // Parse files[]
    if (!root.value("files").isArray()) {
        m.errorMessage = "Malformed modrinth.index.json: missing 'files' array.";
        return m;
    }

    QSet<QString> seenPaths;
    const QJsonArray filesArr = root.value("files").toArray();
    for (const QJsonValue& fv : filesArr) {
        if (!fv.isObject()) {
            m.errorMessage = "Malformed entry in modrinth.index.json files array.";
            return m;
        }
        const QJsonObject fo = fv.toObject();
        QString normPath;
        if (!isSafeModpackRelativePath(fo.value("path").toString(), &normPath)) {
            m.errorMessage = QString("Refused unsafe file path in modpack manifest: '%1'.").arg(fo.value("path").toString());
            return m;
        }
        if (seenPaths.contains(normPath)) {
            m.errorMessage = QString("Duplicate destination file path in modpack manifest: '%1'.").arg(normPath);
            return m;
        }
        seenPaths.insert(normPath);

        ModpackFileEntry entry;
        entry.relativePath = normPath;
        entry.displayName = QFileInfo(normPath).fileName();
        entry.fileSizeBytes = fo.contains("fileSize") ? fo.value("fileSize").toInteger(-1) : -1;

        const QJsonObject hashes = fo.value("hashes").toObject();
        entry.sha1 = hashes.value("sha1").toString().trimmed().toLower();
        entry.sha512 = hashes.value("sha512").toString().trimmed().toLower();

        if (fo.contains("env") && fo.value("env").isObject()) {
            const QJsonObject env = fo.value("env").toObject();
            entry.clientEnv = parseModrinthEnv(env.value("client").toString("required"));
            entry.serverEnv = parseModrinthEnv(env.value("server").toString("required"));
        }

        if (entry.isExcludedForClient()) {
            ++m.excludedServerOnlyFileCount;
            continue;
        }

        const QJsonArray dls = fo.value("downloads").toArray();
        for (const QJsonValue& uv : dls) {
            const QString u = uv.toString().trimmed();
            if (isValidHttpsUrl(u)) {
                entry.downloadUrls.push_back(u);
                if (entry.sourceUrl.isEmpty()) entry.sourceUrl = u;
            } else if (!u.isEmpty()) {
                m.warnings << QString("Ignored non-HTTPS download URL for '%1'.").arg(normPath);
            }
        }

        if (entry.downloadUrls.isEmpty()) {
            entry.allowsDirectDownload = false;
            entry.restrictionReason = "No valid HTTPS download URL listed in modrinth.index.json.";
        }

        // Check if URL originates from official Modrinth CDN for clean attribution hint
        if (!entry.downloadUrls.isEmpty()) {
            const QUrl firstUrl(entry.downloadUrls.first());
            if (firstUrl.host().endsWith("modrinth.com", Qt::CaseInsensitive)) {
                entry.providerId = ProviderId::Modrinth;
                // Extract /data/<projectId>/versions/<versionId>/<filename> if present
                const QStringList segs = firstUrl.path().split('/', Qt::SkipEmptyParts);
                if (segs.size() >= 4 && segs[0] == "data" && segs[2] == "versions") {
                    entry.hasProviderIdentity = true;
                    entry.projectId = segs[1];
                    entry.versionId = segs[3];
                }
            } else {
                entry.providerId = ProviderId::DirectUrl;
                m.warnings << QString("'%1' downloads from external host %2.").arg(normPath, firstUrl.host());
            }
        }

        m.files.push_back(std::move(entry));
    }

    m.valid = true;
    return m;
}

ModpackManifest ModpackManifestParser::parseCurseForgeManifestJson(const QByteArray& jsonBytes,
                                                                   const QVector<ModpackOverrideEntry>& overrides) {
    ModpackManifest m;
    m.format = ModpackFormat::CurseForgeZip;
    m.providerId = ProviderId::CurseForge;
    m.rawManifestJson = QString::fromUtf8(jsonBytes);
    m.manifestSha256 = sha256Hex(jsonBytes);
    m.overrides = overrides;

    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        m.errorMessage = "Malformed CurseForge manifest.json: " + pe.errorString();
        return m;
    }

    const QJsonObject root = doc.object();
    const QString mType = root.value("manifestType").toString().trimmed();
    if (mType != "minecraftModpack") {
        m.errorMessage = QString("Unsupported CurseForge manifestType '%1' (expected 'minecraftModpack').").arg(mType);
        return m;
    }

    m.formatVersion = root.value("manifestVersion").toInt(-1);
    if (m.formatVersion != 1) {
        m.errorMessage = QString("Unsupported CurseForge manifestVersion (%1). Only version 1 is supported.")
                             .arg(m.formatVersion);
        return m;
    }

    m.name = root.value("name").toString().trimmed();
    m.version = root.value("version").toString().trimmed();
    m.author = root.value("author").toString().trimmed();
    if (m.name.isEmpty()) m.name = "CurseForge Modpack";

    const QJsonObject mc = root.value("minecraft").toObject();
    m.mcVersion = mc.value("version").toString().trimmed();
    if (m.mcVersion.isEmpty() || !DataPaths::isValidVersionId(m.mcVersion)) {
        m.errorMessage = "CurseForge manifest.json is missing a valid Minecraft version.";
        return m;
    }
    m.recommendedJavaMajor = recommendedJavaMajorForMc(m.mcVersion);
    m.recommendedRamMb = mc.value("recommendedRam").toInt(0);

    // Select primary modLoader (or first listed)
    const QJsonArray loaders = mc.value("modLoaders").toArray();
    QString chosenLoaderId;
    for (const QJsonValue& lv : loaders) {
        const QJsonObject lo = lv.toObject();
        const QString lid = lo.value("id").toString().trimmed();
        if (lid.isEmpty()) continue;
        if (lo.value("primary").toBool(false) || chosenLoaderId.isEmpty()) {
            chosenLoaderId = lid;
            if (lo.value("primary").toBool(false)) break;
        }
    }
    if (!chosenLoaderId.isEmpty()) {
        m.rawLoaderIdentifier = chosenLoaderId;
        if (!parseCurseForgeLoaderId(chosenLoaderId, &m.loader, &m.loaderVersion)) {
            m.errorMessage = QString("Unsupported CurseForge mod loader '%1'.").arg(chosenLoaderId);
            return m;
        }
    }

    // Parse files[] (projectID + fileID; requires CurseForge API resolution for download URLs & hashes)
    const QJsonArray filesArr = root.value("files").toArray();
    QSet<QString> seenIds;
    for (const QJsonValue& fv : filesArr) {
        if (!fv.isObject()) {
            m.errorMessage = "Malformed file entry in CurseForge manifest.json.";
            return m;
        }
        const QJsonObject fo = fv.toObject();
        const qint64 projectId = fo.value("projectID").toInteger(0);
        const qint64 fileId = fo.value("fileID").toInteger(0);
        if (projectId <= 0 || fileId <= 0) {
            m.errorMessage = "Invalid CurseForge projectID or fileID in manifest.json.";
            return m;
        }
        const QString pairKey = QString("%1:%2").arg(projectId).arg(fileId);
        if (seenIds.contains(pairKey)) continue;
        seenIds.insert(pairKey);

        ModpackFileEntry entry;
        entry.providerId = ProviderId::CurseForge;
        entry.hasProviderIdentity = true;
        entry.projectId = QString::number(projectId);
        entry.fileId = QString::number(fileId);
        entry.versionId = entry.fileId;
        entry.displayName = QString("CurseForge Project %1 (File %2)").arg(projectId).arg(fileId);
        entry.relativePath = QString("mods/cf-%1-%2.jar").arg(projectId).arg(fileId); // Replaced by real filename after API lookup
        entry.clientEnv = fo.value("required").toBool(true)
                              ? ModpackEnvRequirement::Required
                              : ModpackEnvRequirement::Optional;
        entry.needsMetadataResolution = true;
        entry.officialPageUrl = QString("https://www.curseforge.com/projects/%1/files/%2").arg(projectId).arg(fileId);
        m.files.push_back(std::move(entry));
    }

    m.valid = true;
    return m;
}

ModpackManifest ModpackManifestParser::parseHikoProfileJson(const QByteArray& jsonBytes,
                                                            const QVector<ModpackOverrideEntry>& overrides) {
    ModpackManifest m;
    m.format = ModpackFormat::HikoProfile;
    m.providerId = ProviderId::LocalFiles;
    m.rawManifestJson = QString::fromUtf8(jsonBytes);
    m.manifestSha256 = sha256Hex(jsonBytes);
    m.overrides = overrides;

    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        m.errorMessage = "Malformed hikoprofile.json: " + pe.errorString();
        return m;
    }

    const QJsonObject root = doc.object();
    if (root.value("format").toString() != "hikoLauncher.profile") {
        m.errorMessage = "Unsupported native profile format identifier.";
        return m;
    }
    m.formatVersion = root.value("formatVersion").toInt(-1);
    if (m.formatVersion != 1) {
        m.errorMessage = QString("Unsupported hikoLauncher profile formatVersion (%1).").arg(m.formatVersion);
        return m;
    }

    const QJsonObject prof = root.value("profile").toObject();
    m.name = prof.value("name").toString().trimmed();
    m.description = prof.value("description").toString().trimmed();
    m.version = prof.value("version").toString("1.0.0").trimmed();
    m.iconKey = prof.value("iconKey").toString().trimmed();
    m.coverKey = prof.value("coverKey").toString().trimmed();
    m.iconArchiveEntry = prof.value("iconArchiveEntry").toString().trimmed();
    m.coverArchiveEntry = prof.value("coverArchiveEntry").toString().trimmed();
    if (m.name.isEmpty()) m.name = "Imported Profile";

    m.mcVersion = prof.value("mcVersion").toString().trimmed();
    if (m.mcVersion.isEmpty() || !DataPaths::isValidVersionId(m.mcVersion)) {
        m.errorMessage = "Native profile archive is missing a valid Minecraft version.";
        return m;
    }
    m.recommendedJavaMajor = recommendedJavaMajorForMc(m.mcVersion);

    const QString loaderStr = prof.value("loader").toString("Vanilla").trimmed().toLower();
    if (loaderStr == "vanilla") m.loader = LoaderType::Vanilla;
    else if (loaderStr == "fabric") m.loader = LoaderType::Fabric;
    else if (loaderStr == "forge") m.loader = LoaderType::Forge;
    else if (loaderStr == "neoforge") m.loader = LoaderType::NeoForge;
    else {
        m.errorMessage = QString("Unsupported loader '%1' in native profile archive.").arg(loaderStr);
        return m;
    }
    m.loaderVersion = prof.value("loaderVersion").toString().trimmed();
    if (m.loader != LoaderType::Vanilla && !m.loaderVersion.isEmpty() && !DataPaths::isValidLoaderVersion(m.loaderVersion)) {
        m.errorMessage = QString("Invalid loader version '%1' in native profile archive.").arg(m.loaderVersion);
        return m;
    }

    const QJsonArray worlds = root.value("includedWorlds").toArray();
    for (const QJsonValue& wv : worlds) {
        const QString wf = wv.toString().trimmed();
        if (!wf.isEmpty() && DataPaths::isSafeSingleFileName(wf)) {
            m.includedWorldFolders << wf;
        }
    }
    m.hasWorldsIncluded = !m.includedWorldFolders.isEmpty();

    // Parse recorded file attributions (embedded or referenced)
    const QJsonArray filesArr = root.value("files").toArray();
    for (const QJsonValue& fv : filesArr) {
        if (!fv.isObject()) continue;
        const QJsonObject fo = fv.toObject();
        QString normPath;
        if (!isSafeModpackRelativePath(fo.value("relativePath").toString(), &normPath)) {
            m.errorMessage = QString("Refused unsafe path in native profile manifest: '%1'.").arg(fo.value("relativePath").toString());
            return m;
        }
        ModpackFileEntry e;
        e.relativePath = normPath;
        e.displayName = fo.value("displayName").toString(QFileInfo(normPath).fileName());
        e.sha1 = fo.value("sha1").toString().trimmed().toLower();
        e.sha512 = fo.value("sha512").toString().trimmed().toLower();
        e.fileSizeBytes = fo.value("fileSize").toInteger(-1);
        e.embeddedInArchive = fo.value("embedded").toBool(true);
        e.archiveEntryPath = fo.value("archiveEntryPath").toString().trimmed();
        const QString pidStr = fo.value("providerId").toString().trimmed();
        ProviderId pid = ProviderId::LocalFiles;
        if (!pidStr.isEmpty() && providerIdFromKey(pidStr, &pid)) {
            e.providerId = pid;
            e.hasProviderIdentity = !fo.value("projectId").toString().trimmed().isEmpty();
            e.projectId = fo.value("projectId").toString().trimmed();
            e.versionId = fo.value("versionId").toString().trimmed();
            e.sourceUrl = fo.value("sourceUrl").toString().trimmed();
        }
        if (!e.embeddedInArchive) {
            const QString dl = fo.value("downloadUrl").toString().trimmed();
            if (isValidHttpsUrl(dl)) e.downloadUrls << dl;
        }
        m.files.push_back(std::move(e));
    }

    m.valid = true;
    return m;
}

ModpackManifest ModpackManifestParser::inspectArchive(const QString& archivePath) {
    ModpackManifest m;
    m.archivePath = archivePath;

    const QFileInfo fi(archivePath);
    if (!fi.exists() || !fi.isFile() || fi.isSymLink()) {
        m.errorMessage = "Modpack archive does not exist or is not a regular file.";
        return m;
    }

    QVector<ZipEntryInfo> entries;
    QString zipErr;
    if (!ContentArchiveReader::inspectZipEntries(archivePath, &entries, kMaxArchiveEntries, kMaxArchiveExtractBytes, &zipErr)) {
        m.errorMessage = "Invalid or unsafe archive: " + zipErr;
        return m;
    }
    if (entries.isEmpty()) {
        m.errorMessage = "Archive is empty and does not contain a modpack manifest.";
        return m;
    }

    // Security check: reject ANY symlink or unsafe path entry anywhere in the archive!
    QSet<QString> entrySet;
    for (const auto& e : entries) {
        if (e.isSymlink) {
            m.errorMessage = QString("Refused archive containing symbolic link entry: '%1'.").arg(e.rawPath);
            return m;
        }
        if (!e.isSafePath) {
            m.errorMessage = QString("Refused archive containing unsafe path entry: '%1'.").arg(e.rawPath);
            return m;
        }
        entrySet.insert(e.normalizedPath);
    }

    // Helper: collect ordered override entries for a given prefix (e.g., "overrides/")
    auto collectOverrides = [&](const QString& prefix, bool isClientSpecific,
                                QVector<ModpackOverrideEntry>& dst, QString* errOut) -> bool {
        QString p = prefix;
        while (p.startsWith('/')) p.remove(0, 1);
        if (!p.isEmpty() && !p.endsWith('/')) p += '/';
        for (const auto& e : entries) {
            if (e.isDirectory) continue;
            if (!e.normalizedPath.startsWith(p)) continue;
            const QString rel = e.normalizedPath.mid(p.size());
            if (rel.isEmpty()) continue;
            QString safeRel;
            if (!isSafeModpackRelativePath(rel, &safeRel)) {
                if (errOut) *errOut = QString("Refused unsafe override path '%1' in archive.").arg(e.rawPath);
                return false;
            }
            ModpackOverrideEntry ov;
            ov.archiveEntryPath = e.normalizedPath;
            ov.targetRelativePath = safeRel;
            ov.isClientSpecific = isClientSpecific;
            ov.uncompressedBytes = e.uncompressedSize;
            dst.push_back(std::move(ov));
        }
        return true;
    };

    // 1. Modrinth .mrpack (modrinth.index.json)
    if (entrySet.contains("modrinth.index.json")) {
        const auto idx = ContentArchiveReader::readZipEntry(archivePath, "modrinth.index.json", kMaxManifestBytes);
        if (!idx.ok) {
            m.format = ModpackFormat::ModrinthMrpack;
            m.errorMessage = "Unable to read modrinth.index.json: " + idx.error;
            return m;
        }
        QVector<ModpackOverrideEntry> ovs;
        QString ovErr;
        // Order matters (§9): general overrides/ FIRST, then client-overrides/ SECOND!
        if (!collectOverrides("overrides/", false, ovs, &ovErr)
            || !collectOverrides("client-overrides/", true, ovs, &ovErr)) {
            m.format = ModpackFormat::ModrinthMrpack;
            m.errorMessage = ovErr;
            return m;
        }
        int serverOvCount = 0;
        for (const auto& e : entries) {
            if (!e.isDirectory && e.normalizedPath.startsWith("server-overrides/")) ++serverOvCount;
        }
        auto parsed = parseModrinthIndexJson(idx.data, ovs, serverOvCount);
        parsed.archivePath = archivePath;
        return parsed;
    }

    // 2. hikoLauncher Native Profile Export (hikoprofile.json)
    if (entrySet.contains("hikoprofile.json")) {
        const auto idx = ContentArchiveReader::readZipEntry(archivePath, "hikoprofile.json", kMaxManifestBytes);
        if (!idx.ok) {
            m.format = ModpackFormat::HikoProfile;
            m.errorMessage = "Unable to read hikoprofile.json: " + idx.error;
            return m;
        }
        QVector<ModpackOverrideEntry> ovs;
        QString ovErr;
        if (!collectOverrides("game/", false, ovs, &ovErr)) {
            m.format = ModpackFormat::HikoProfile;
            m.errorMessage = ovErr;
            return m;
        }
        auto parsed = parseHikoProfileJson(idx.data, ovs);
        parsed.archivePath = archivePath;
        return parsed;
    }

    // 3. CurseForge Modpack (manifest.json)
    if (entrySet.contains("manifest.json")) {
        const auto idx = ContentArchiveReader::readZipEntry(archivePath, "manifest.json", kMaxManifestBytes);
        if (!idx.ok) {
            m.format = ModpackFormat::CurseForgeZip;
            m.errorMessage = "Unable to read CurseForge manifest.json: " + idx.error;
            return m;
        }
        // Read configured overrides folder name from manifest.json (defaults to "overrides")
        QString overridesDir = "overrides";
        const auto doc = QJsonDocument::fromJson(idx.data);
        if (doc.isObject()) {
            const QString customOv = doc.object().value("overrides").toString().trimmed();
            if (!customOv.isEmpty()) {
                QString safeOv;
                if (!isSafeModpackRelativePath(customOv, &safeOv)) {
                    m.format = ModpackFormat::CurseForgeZip;
                    m.errorMessage = QString("Refused unsafe CurseForge overrides directory '%1'.").arg(customOv);
                    return m;
                }
                overridesDir = safeOv;
            }
        }
        QVector<ModpackOverrideEntry> ovs;
        QString ovErr;
        if (!collectOverrides(overridesDir + "/", false, ovs, &ovErr)) {
            m.format = ModpackFormat::CurseForgeZip;
            m.errorMessage = ovErr;
            return m;
        }
        auto parsed = parseCurseForgeManifestJson(idx.data, ovs);
        parsed.archivePath = archivePath;
        return parsed;
    }

    // 4. Explicitly identify unsupported third-party formats (§7)
    if (entrySet.contains("mmc-pack.json") || entrySet.contains("instance.cfg")) {
        m.format = ModpackFormat::UnsupportedPrismMultiMC;
        m.errorMessage = "Detected Prism Launcher / MultiMC instance archive (mmc-pack.json / instance.cfg). "
                         "This format is planned for a future milestone and is not supported in v0.3.2.";
        return m;
    }
    if (entrySet.contains("pack.toml")) {
        m.format = ModpackFormat::UnsupportedPackwiz;
        m.errorMessage = "Detected packwiz modpack (pack.toml). packwiz import is planned for a future milestone and is not supported in v0.3.2.";
        return m;
    }
    if (entrySet.contains("bin/modpack.jar")) {
        m.format = ModpackFormat::UnsupportedTechnic;
        m.errorMessage = "Detected Technic modpack archive (bin/modpack.jar). Technic import is planned for a future milestone and is not supported in v0.3.2.";
        return m;
    }
    if (entrySet.contains("instance.json")) {
        m.format = ModpackFormat::UnsupportedATLauncher;
        m.errorMessage = "Detected ATLauncher instance archive (instance.json). ATLauncher import is planned for a future milestone and is not supported in v0.3.2.";
        return m;
    }
    for (const QString& ep : entrySet) {
        if (ep.endsWith("/mmc-pack.json") || ep.endsWith("/instance.cfg")) {
            m.format = ModpackFormat::UnsupportedPrismMultiMC;
            m.errorMessage = "Detected Prism Launcher / MultiMC instance archive. Planned for a future milestone; not supported in v0.3.2.";
            return m;
        }
        if (ep == "ftb.json" || ep.endsWith("/ftb.json")) {
            m.format = ModpackFormat::UnsupportedFTB;
            m.errorMessage = "Detected FTB modpack archive. FTB import is planned for a future milestone and is not supported in v0.3.2.";
            return m;
        }
    }

    m.format = ModpackFormat::Unknown;
    m.errorMessage = "Unsupported archive: no modrinth.index.json, CurseForge manifest.json, or hikoprofile.json found.";
    return m;
}

} // namespace hiko
