#include "PresetService.h"
#include "ContentArchiveReader.h"
#include "ModpackManifestParser.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSqlQuery>
#include <QUuid>

namespace hiko {

namespace {

QString nonNullP(const QString& s) {
    return s.isNull() ? QStringLiteral("") : s;
}

bool isValidPresetId(const QString& id) {
    return DataPaths::isValidProfileId(id);
}

LocalContentType presetEntryLocalType(ContentType ct) {
    switch (ct) {
        case ContentType::Mod:          return LocalContentType::Mod;
        case ContentType::ResourcePack: return LocalContentType::ResourcePack;
        case ContentType::ShaderPack:   return LocalContentType::ShaderPack;
        case ContentType::DataPack:     return LocalContentType::DataPack;
        case ContentType::TexturePack:  return LocalContentType::TexturePack;
        default:                        return LocalContentType::Mod;
    }
}

ContentType localToBrowseType(LocalContentType t) {
    switch (t) {
        case LocalContentType::Mod:          return ContentType::Mod;
        case LocalContentType::ResourcePack: return ContentType::ResourcePack;
        case LocalContentType::ShaderPack:   return ContentType::ShaderPack;
        case LocalContentType::DataPack:     return ContentType::DataPack;
        case LocalContentType::TexturePack:  return ContentType::TexturePack;
        case LocalContentType::World:        return ContentType::WorldMap;
    }
    return ContentType::Mod;
}

} // namespace

PresetService::PresetService(Database* db,
                             const DataPaths* paths,
                             ProfileRepository* profileRepo,
                             InstalledContentService* contentService,
                             ContentUpdateService* updateService,
                             ContentBrowserManager* browserManager,
                             QObject* parent)
    : QObject(parent),
      m_db(db),
      m_paths(paths),
      m_profileRepo(profileRepo),
      m_contentService(contentService),
      m_updateService(updateService),
      m_browser(browserManager) {
    reloadFromDb();
}

bool PresetService::isSafePresetConfigPath(const QString& relPath, QString* normOut) {
    QString norm;
    if (!ModpackManifestParser::isSafeModpackRelativePath(relPath, &norm)) return false;
    const QString lower = norm.toLower();
    // Never allow worlds, player data, credentials, or sqlite files inside presets (§18 & §22)
    if (lower.startsWith("saves/")
        || lower.contains("provider_secrets")
        || lower.endsWith(".sqlite")
        || lower.startsWith("logs/")
        || lower == "launcher_accounts.json") {
        return false;
    }
    if (normOut) *normOut = norm;
    return true;
}

void PresetService::reloadFromDb() {
    m_presets.clear();
    if (!m_db || !m_db->isOpen()) return;

    QSqlQuery q(m_db->connection());
    if (!q.exec(R"(
        SELECT id, name, description, icon_key, restricted_mc_version, restricted_loader,
               default_policy, default_channels, created_at, updated_at
        FROM presets
        ORDER BY updated_at DESC, name COLLATE NOCASE ASC
    )")) {
        return;
    }

    while (q.next()) {
        ContentPreset p;
        p.id = q.value(0).toString();
        p.name = q.value(1).toString();
        p.description = q.value(2).toString();
        p.iconKey = q.value(3).toString();
        p.restrictedMcVersion = q.value(4).toString();
        p.restrictedLoader = q.value(5).toInt();
        p.defaultPolicy = static_cast<PresetVersionPolicy>(q.value(6).toInt());
        const int chInt = q.value(7).toInt();
        p.defaultChannels = chInt > 0 ? ReleaseChannelMask::fromInt(chInt) : ReleaseChannelMask(ReleaseChannelFlag::Release);
        p.createdAt = q.value(8).toString();
        p.updatedAt = q.value(9).toString();

        QSqlQuery qe(m_db->connection());
        qe.prepare(R"(
            SELECT id, sort_order, content_type, display_name, provider_id, project_id,
                   preferred_version_id, preferred_version_number, file_name, sha1, sha512,
                   managed_local_path, version_policy, required, allowed_channels, config_relative_path
            FROM preset_entries
            WHERE preset_id = ?
            ORDER BY sort_order ASC, display_name COLLATE NOCASE ASC
        )");
        qe.addBindValue(p.id);
        if (qe.exec()) {
            while (qe.next()) {
                PresetEntry e;
                e.id = qe.value(0).toString();
                e.sortOrder = qe.value(1).toInt();
                e.contentType = static_cast<ContentType>(qe.value(2).toInt());
                e.displayName = qe.value(3).toString();
                const QString pidKey = qe.value(4).toString();
                ProviderId pid = ProviderId::LocalFiles;
                if (!pidKey.isEmpty() && providerIdFromKey(pidKey, &pid)) {
                    e.providerId = pid;
                }
                e.projectId = qe.value(5).toString();
                e.hasProviderIdentity = !pidKey.isEmpty() && !e.projectId.isEmpty()
                                        && (e.providerId == ProviderId::Modrinth || e.providerId == ProviderId::CurseForge);
                e.preferredVersionId = qe.value(6).toString();
                e.preferredVersionNumber = qe.value(7).toString();
                e.fileName = qe.value(8).toString();
                e.sha1 = qe.value(9).toString();
                e.sha512 = qe.value(10).toString();
                e.managedLocalPath = qe.value(11).toString();
                e.versionPolicy = static_cast<PresetVersionPolicy>(qe.value(12).toInt());
                e.required = qe.value(13).toInt() != 0;
                const int eCh = qe.value(14).toInt();
                e.allowedChannels = eCh > 0 ? ReleaseChannelMask::fromInt(eCh) : ReleaseChannelMask(ReleaseChannelFlag::None);
                e.configRelativePath = qe.value(15).toString();
                e.isConfigFile = !e.configRelativePath.isEmpty();
                p.entries.push_back(std::move(e));
            }
        }
        m_presets.push_back(std::move(p));
    }
}

const ContentPreset* PresetService::findPreset(const QString& presetId) const {
    for (const auto& p : m_presets) {
        if (p.id == presetId) return &p;
    }
    return nullptr;
}

bool PresetService::savePresetRowAndEntries(const ContentPreset& preset, QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not open.";
        return false;
    }
    if (!m_db->beginTransaction()) {
        if (errorOut) *errorOut = "Failed starting SQLite transaction for preset save.";
        return false;
    }

    QSqlQuery q(m_db->connection());
    q.prepare(R"(
        INSERT INTO presets(
            id, name, description, icon_key, restricted_mc_version, restricted_loader,
            default_policy, default_channels, created_at, updated_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(id) DO UPDATE SET
            name = excluded.name,
            description = excluded.description,
            icon_key = excluded.icon_key,
            restricted_mc_version = excluded.restricted_mc_version,
            restricted_loader = excluded.restricted_loader,
            default_policy = excluded.default_policy,
            default_channels = excluded.default_channels,
            updated_at = excluded.updated_at
    )");
    q.addBindValue(nonNullP(preset.id));
    q.addBindValue(nonNullP(preset.name));
    q.addBindValue(nonNullP(preset.description));
    q.addBindValue(nonNullP(preset.iconKey.isEmpty() ? QStringLiteral("sakura") : preset.iconKey));
    q.addBindValue(nonNullP(preset.restrictedMcVersion));
    q.addBindValue(preset.restrictedLoader);
    q.addBindValue(static_cast<int>(preset.defaultPolicy));
    q.addBindValue(preset.defaultChannels.toInt() > 0 ? preset.defaultChannels.toInt() : static_cast<int>(ReleaseChannelFlag::Release));
    q.addBindValue(nonNullP(preset.createdAt));
    q.addBindValue(nonNullP(preset.updatedAt));
    if (!q.exec()) {
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = "Failed saving preset header.";
        return false;
    }

    QSqlQuery del(m_db->connection());
    del.prepare("DELETE FROM preset_entries WHERE preset_id = ?");
    del.addBindValue(preset.id);
    if (!del.exec()) {
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = "Failed clearing previous preset entries.";
        return false;
    }

    QSqlQuery ins(m_db->connection());
    ins.prepare(R"(
        INSERT INTO preset_entries(
            id, preset_id, sort_order, content_type, display_name, provider_id, project_id,
            preferred_version_id, preferred_version_number, file_name, sha1, sha512,
            managed_local_path, version_policy, required, allowed_channels, config_relative_path
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )");
    for (int i = 0; i < preset.entries.size(); ++i) {
        const auto& e = preset.entries[i];
        const QString eid = e.id.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : e.id;
        ins.addBindValue(nonNullP(eid));
        ins.addBindValue(nonNullP(preset.id));
        ins.addBindValue(i);
        ins.addBindValue(static_cast<int>(e.contentType));
        ins.addBindValue(nonNullP(e.displayName));
        ins.addBindValue(nonNullP(e.hasProviderIdentity ? providerIdKey(e.providerId) : QString()));
        ins.addBindValue(nonNullP(e.projectId));
        ins.addBindValue(nonNullP(e.preferredVersionId));
        ins.addBindValue(nonNullP(e.preferredVersionNumber));
        ins.addBindValue(nonNullP(e.fileName));
        ins.addBindValue(nonNullP(e.sha1));
        ins.addBindValue(nonNullP(e.sha512));
        ins.addBindValue(nonNullP(e.managedLocalPath));
        ins.addBindValue(static_cast<int>(e.versionPolicy));
        ins.addBindValue(e.required ? 1 : 0);
        ins.addBindValue(e.allowedChannels.toInt());
        ins.addBindValue(nonNullP(e.isConfigFile ? e.configRelativePath : QString()));
        if (!ins.exec()) {
            m_db->rollbackTransaction();
            if (errorOut) *errorOut = "Failed inserting preset entry.";
            return false;
        }
    }

    if (!m_db->commitTransaction()) {
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = "Failed committing preset transaction.";
        return false;
    }
    return true;
}

QString PresetService::createPreset(const ContentPreset& input, QString* errorOut) {
    if (input.name.trimmed().isEmpty()) {
        if (errorOut) *errorOut = "Preset name cannot be empty.";
        return {};
    }
    ContentPreset p = input;
    if (p.id.trimmed().isEmpty() || !isValidPresetId(p.id) || findPreset(p.id) != nullptr) {
        p.id = "preset-" + QUuid::createUuid().toString(QUuid::Id128).left(16);
    }
    p.name = input.name.trimmed();
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    if (p.createdAt.isEmpty()) p.createdAt = now;
    p.updatedAt = now;

    if (!savePresetRowAndEntries(p, errorOut)) return {};
    reloadFromDb();
    emit presetsChanged();
    emit logMessage(LogSeverity::Info, "Presets", QString("Created preset '%1' (%2 entries).").arg(p.name).arg(p.entries.size()));
    return p.id;
}

bool PresetService::updatePreset(const ContentPreset& updated, QString* errorOut) {
    if (updated.id.isEmpty() || !findPreset(updated.id)) {
        if (errorOut) *errorOut = "Preset not found.";
        return false;
    }
    if (updated.name.trimmed().isEmpty()) {
        if (errorOut) *errorOut = "Preset name cannot be empty.";
        return false;
    }
    ContentPreset p = updated;
    p.name = updated.name.trimmed();
    p.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    if (!savePresetRowAndEntries(p, errorOut)) return false;
    reloadFromDb();
    emit presetsChanged();
    return true;
}

bool PresetService::renamePreset(const QString& presetId, const QString& newName, QString* errorOut) {
    const auto* existing = findPreset(presetId);
    if (!existing) {
        if (errorOut) *errorOut = "Preset not found.";
        return false;
    }
    ContentPreset copy = *existing;
    copy.name = newName.trimmed();
    return updatePreset(copy, errorOut);
}

QString PresetService::storeManagedFileForPreset(const QString& presetId,
                                                 const QString& sourceAbsPath,
                                                 const QString& desiredRelName,
                                                 QString* errorOut) const {
    if (!m_paths || !isValidPresetId(presetId)) {
        if (errorOut) *errorOut = "Invalid preset identifier.";
        return {};
    }
    const QFileInfo fi(sourceAbsPath);
    if (!fi.exists() || !fi.isFile() || fi.isSymLink()) {
        if (errorOut) *errorOut = "Source file does not exist or is invalid.";
        return {};
    }
    QString cleanRel;
    if (!ModpackManifestParser::isSafeModpackRelativePath(desiredRelName, &cleanRel)) {
        cleanRel = QFileInfo(sourceAbsPath).fileName();
        if (!DataPaths::isSafeSingleFileName(cleanRel)) {
            if (errorOut) *errorOut = "Unsafe filename for preset storage.";
            return {};
        }
    }
    const QString presetDir = m_paths->presetsStorageDir() + "/" + presetId + "/files";
    const QString dstAbs = QDir::cleanPath(presetDir + "/" + cleanRel);
    if (!DataPaths::isPathStrictlyInside(m_paths->presetsStorageDir(), dstAbs)) {
        if (errorOut) *errorOut = "Preset storage target path escaped managed directory.";
        return {};
    }
    if (!QDir().mkpath(QFileInfo(dstAbs).absolutePath())) {
        if (errorOut) *errorOut = "Unable to create preset storage directory.";
        return {};
    }
    QFile::remove(dstAbs);
    if (!QFile::copy(sourceAbsPath, dstAbs)) {
        if (errorOut) *errorOut = "Failed copying file into managed preset storage.";
        return {};
    }
    return m_paths->toRelativePath(dstAbs);
}

QString PresetService::duplicatePreset(const QString& sourcePresetId, const QString& newName, QString* errorOut) {
    const auto* src = findPreset(sourcePresetId);
    if (!src) {
        if (errorOut) *errorOut = "Source preset not found.";
        return {};
    }
    ContentPreset copy = *src;
    copy.id = "preset-" + QUuid::createUuid().toString(QUuid::Id128).left(16);
    copy.name = newName.trimmed().isEmpty() ? (src->name + " (Copy)") : newName.trimmed();
    copy.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    copy.updatedAt = copy.createdAt;

    // Deep-copy any retained local preset files so duplicated preset is 100% independent (§16)
    for (auto& e : copy.entries) {
        e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!e.managedLocalPath.isEmpty() && m_paths) {
            const QString srcAbs = m_paths->resolveManagedPath(e.managedLocalPath);
            if (QFileInfo::exists(srcAbs)) {
                const QString relName = e.isConfigFile ? e.configRelativePath : (e.fileName.isEmpty() ? QFileInfo(srcAbs).fileName() : e.fileName);
                const QString newRel = storeManagedFileForPreset(copy.id, srcAbs, relName);
                if (!newRel.isEmpty()) e.managedLocalPath = newRel;
            }
        }
    }
    return createPreset(copy, errorOut);
}

bool PresetService::deletePreset(const QString& presetId, QString* errorOut) {
    if (!m_db || !m_db->isOpen() || !isValidPresetId(presetId)) {
        if (errorOut) *errorOut = "Invalid preset deletion request.";
        return false;
    }
    QSqlQuery q(m_db->connection());
    q.prepare("DELETE FROM presets WHERE id = ?");
    q.addBindValue(presetId);
    if (!q.exec()) {
        if (errorOut) *errorOut = "Failed deleting preset from database.";
        return false;
    }
    if (m_paths) {
        const QString pDir = m_paths->presetsStorageDir() + "/" + presetId;
        if (QDir(pDir).exists() && DataPaths::isPathStrictlyInside(m_paths->presetsStorageDir(), pDir)) {
            DataPaths::safeRemoveDirectoryInside(m_paths->presetsStorageDir(), pDir);
        }
    }
    reloadFromDb();
    emit presetsChanged();
    return true;
}

QString PresetService::createPresetFromSelectedItems(const QString& profileId,
                                                     const QStringList& selectedRelativePaths,
                                                     const QString& presetName,
                                                     QString* errorOut) {
    if (!m_profileRepo || !m_contentService) {
        if (errorOut) *errorOut = "PresetService not initialized.";
        return {};
    }
    const auto* prof = m_profileRepo->findById(profileId);
    if (!prof) {
        if (errorOut) *errorOut = "Source profile not found.";
        return {};
    }

    const auto snap = m_contentService->snapshot(profileId);
    QHash<QString, InstalledContentItem> byRel;
    for (const auto& m : snap.mods) byRel.insert(m.relativePath, m);
    for (const auto& rp : snap.resourcePacks) byRel.insert(rp.relativePath, rp);
    for (const auto& sp : snap.shaderPacks) byRel.insert(sp.relativePath, sp);

    ContentPreset preset;
    preset.id = "preset-" + QUuid::createUuid().toString(QUuid::Id128).left(16);
    preset.name = presetName.trimmed().isEmpty() ? (prof->name + " Preset") : presetName.trimmed();
    preset.description = QString("Created from %1 (%2 · %3) — reusable across compatible profiles.")
                             .arg(prof->name, prof->mcVersion, loaderName(prof->loader));
    preset.iconKey = prof->iconKey.isEmpty() ? "sakura" : prof->iconKey;
    preset.defaultPolicy = PresetVersionPolicy::CompatibleVersions;
    preset.defaultChannels = m_updateService ? m_updateService->defaultAllowedChannels() : ReleaseChannelMask(ReleaseChannelFlag::Release);

    for (const QString& rel : selectedRelativePaths) {
        if (!byRel.contains(rel)) continue;
        const auto& it = byRel.value(rel);
        PresetEntry e;
        e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        e.contentType = localToBrowseType(it.type);
        e.displayName = it.displayName;
        e.fileName = it.fileName;
        e.sha1 = it.sha1;
        e.sha512 = it.sha512;
        e.preferredVersionId = it.versionId;
        e.preferredVersionNumber = it.version;
        e.versionPolicy = PresetVersionPolicy::CompatibleVersions;
        e.required = true;

        ProviderId pid = ProviderId::LocalFiles;
        if (!it.providerId.isEmpty() && !it.projectId.isEmpty() && providerIdFromKey(it.providerId, &pid)
            && (pid == ProviderId::Modrinth || pid == ProviderId::CurseForge)) {
            e.providerId = pid;
            e.hasProviderIdentity = true;
            e.projectId = it.projectId;
        } else if (!it.isDirectory && QFileInfo::exists(it.absolutePath)) {
            // Retain local file copy safely inside managed preset storage (§16) so deleting profile never breaks preset!
            e.managedLocalPath = storeManagedFileForPreset(preset.id, it.absolutePath, it.fileName);
        }
        preset.entries.push_back(std::move(e));
    }

    return createPreset(preset, errorOut);
}

QString PresetService::createPresetFromProfile(const QString& profileId,
                                               const QString& presetName,
                                               bool includeConfigs,
                                               QString* errorOut) {
    if (!m_profileRepo || !m_contentService) {
        if (errorOut) *errorOut = "PresetService not initialized.";
        return {};
    }
    const auto* prof = m_profileRepo->findById(profileId);
    if (!prof) {
        if (errorOut) *errorOut = "Source profile not found.";
        return {};
    }

    const auto snap = m_contentService->snapshot(profileId);
    QStringList allRels;
    for (const auto& m : snap.mods) if (m.enabled) allRels << m.relativePath;
    for (const auto& rp : snap.resourcePacks) allRels << rp.relativePath;
    for (const auto& sp : snap.shaderPacks) allRels << sp.relativePath;

    const QString createdId = createPresetFromSelectedItems(profileId, allRels, presetName, errorOut);
    if (createdId.isEmpty() || !includeConfigs) return createdId;

    // Optionally copy safe config/ files (never worlds, saves, logs, or credentials §18!)
    const auto* pPtr = findPreset(createdId);
    if (!pPtr) return createdId;
    ContentPreset updated = *pPtr;
    const QString gDir = prof->gameDir.isEmpty() ? m_paths->profileGameDir(profileId) : prof->gameDir;
    const QString cfgDir = gDir + "/config";
    if (QDir(cfgDir).exists()) {
        QDirIterator it(cfgDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        int count = 0;
        while (it.hasNext() && count < 200) {
            const QString fp = it.next();
            const QFileInfo fi(fp);
            if (fi.isSymLink() || fi.size() > 4LL * 1024 * 1024) continue;
            const QString rel = QDir(gDir).relativeFilePath(fp);
            QString safeRel;
            if (!isSafePresetConfigPath(rel, &safeRel)) continue;

            PresetEntry ce;
            ce.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            ce.displayName = safeRel;
            ce.fileName = fi.fileName();
            ce.isConfigFile = true;
            ce.configRelativePath = safeRel;
            ce.required = false;
            ce.managedLocalPath = storeManagedFileForPreset(createdId, fp, safeRel);
            if (!ce.managedLocalPath.isEmpty()) {
                updated.entries.push_back(std::move(ce));
                ++count;
            }
        }
        updatePreset(updated);
    }
    return createdId;
}

// ================= Preset Export & Import (.hikopreset.zip) (§24) =================

bool PresetService::exportPreset(const QString& presetId, const QString& destZipPath, QString* errorOut) const {
    const auto* p = findPreset(presetId);
    if (!p) {
        if (errorOut) *errorOut = "Preset not found.";
        return false;
    }

    QVector<QPair<QString, QString>> diskEntries;
    QJsonArray entriesArr;
    for (const auto& e : p->entries) {
        QJsonObject o;
        o.insert("contentType", static_cast<int>(e.contentType));
        o.insert("displayName", e.displayName);
        if (e.hasProviderIdentity) {
            o.insert("providerId", providerIdKey(e.providerId));
            o.insert("projectId", e.projectId);
        }
        if (!e.preferredVersionId.isEmpty()) o.insert("preferredVersionId", e.preferredVersionId);
        if (!e.preferredVersionNumber.isEmpty()) o.insert("preferredVersionNumber", e.preferredVersionNumber);
        if (!e.fileName.isEmpty()) o.insert("fileName", e.fileName);
        if (!e.sha1.isEmpty()) o.insert("sha1", e.sha1);
        if (!e.sha512.isEmpty()) o.insert("sha512", e.sha512);
        o.insert("versionPolicy", static_cast<int>(e.versionPolicy));
        o.insert("required", e.required);
        o.insert("allowedChannels", static_cast<int>(e.allowedChannels.toInt()));
        if (e.isConfigFile) o.insert("configRelativePath", e.configRelativePath);

        if (!e.managedLocalPath.isEmpty() && m_paths) {
            const QString abs = m_paths->resolveManagedPath(e.managedLocalPath);
            const QFileInfo fi(abs);
            if (fi.exists() && fi.isFile() && !fi.isSymLink()) {
                const QString relInZip = "files/" + (e.isConfigFile ? e.configRelativePath : (e.fileName.isEmpty() ? fi.fileName() : e.fileName));
                QString normZip;
                if (ModpackManifestParser::isSafeModpackRelativePath(relInZip, &normZip)) {
                    o.insert("archiveFileEntry", normZip);
                    diskEntries.push_back({normZip, abs});
                }
            }
        }
        entriesArr.append(o);
    }

    QJsonObject root;
    root.insert("format", "hikoLauncher.preset");
    root.insert("formatVersion", 1);
    root.insert("exportedBy", "hikoLauncher/0.5.4");
    root.insert("exportedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    root.insert("name", p->name);
    root.insert("description", p->description);
    root.insert("iconKey", p->iconKey);
    root.insert("restrictedMcVersion", p->restrictedMcVersion);
    root.insert("restrictedLoader", p->restrictedLoader);
    root.insert("defaultPolicy", static_cast<int>(p->defaultPolicy));
    root.insert("defaultChannels", static_cast<int>(p->defaultChannels.toInt()));
    root.insert("entries", entriesArr);

    const QVector<QPair<QString, QByteArray>> memEntries = {
        {"hikopreset.json", QJsonDocument(root).toJson(QJsonDocument::Indented)}
    };
    return ContentArchiveReader::createZipFromEntries(destZipPath, memEntries, diskEntries, errorOut);
}

PresetImportResult PresetService::importPreset(const QString& archivePath) {
    PresetImportResult res;
    QVector<ZipEntryInfo> zipEntries;
    QString zipErr;
    if (!ContentArchiveReader::inspectZipEntries(archivePath, &zipEntries, 4096, 256LL * 1024 * 1024, &zipErr)) {
        res.errorMessage = "Invalid or unsafe preset archive: " + zipErr;
        return res;
    }
    QSet<QString> entrySet;
    for (const auto& ze : zipEntries) {
        if (ze.isSymlink || !ze.isSafePath) {
            res.errorMessage = QString("Refused preset archive with unsafe/symlink entry: '%1'.").arg(ze.rawPath);
            return res;
        }
        entrySet.insert(ze.normalizedPath);
    }
    if (!entrySet.contains("hikopreset.json")) {
        res.errorMessage = "Unsupported archive: missing hikopreset.json manifest.";
        return res;
    }

    const auto manifestRead = ContentArchiveReader::readZipEntry(archivePath, "hikopreset.json", 4LL * 1024 * 1024);
    if (!manifestRead.ok) {
        res.errorMessage = "Unable to read hikopreset.json: " + manifestRead.error;
        return res;
    }

    QJsonParseError pe{};
    const auto doc = QJsonDocument::fromJson(manifestRead.data, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        res.errorMessage = "Malformed hikopreset.json: " + pe.errorString();
        return res;
    }
    const auto root = doc.object();
    if (root.value("format").toString() != "hikoLauncher.preset" || root.value("formatVersion").toInt(-1) != 1) {
        res.errorMessage = "Unsupported hikoLauncher preset format or formatVersion.";
        return res;
    }

    ContentPreset preset;
    preset.id = "preset-" + QUuid::createUuid().toString(QUuid::Id128).left(16);
    preset.name = root.value("name").toString().trimmed();
    if (preset.name.isEmpty()) preset.name = "Imported Preset";
    preset.description = root.value("description").toString().trimmed();
    preset.iconKey = root.value("iconKey").toString("sakura").trimmed();
    preset.restrictedMcVersion = root.value("restrictedMcVersion").toString().trimmed();
    preset.restrictedLoader = root.value("restrictedLoader").toInt(-1);
    preset.defaultPolicy = static_cast<PresetVersionPolicy>(root.value("defaultPolicy").toInt(0));
    const int dCh = root.value("defaultChannels").toInt(1);
    preset.defaultChannels = dCh > 0 ? ReleaseChannelMask::fromInt(dCh) : ReleaseChannelMask(ReleaseChannelFlag::Release);

    const QJsonArray arr = root.value("entries").toArray();
    for (const auto& ev : arr) {
        if (!ev.isObject()) continue;
        const auto eo = ev.toObject();
        PresetEntry e;
        e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        e.contentType = static_cast<ContentType>(eo.value("contentType").toInt(0));
        e.displayName = eo.value("displayName").toString().trimmed();
        e.preferredVersionId = eo.value("preferredVersionId").toString().trimmed();
        e.preferredVersionNumber = eo.value("preferredVersionNumber").toString().trimmed();
        e.fileName = eo.value("fileName").toString().trimmed();
        e.sha1 = eo.value("sha1").toString().trimmed().toLower();
        e.sha512 = eo.value("sha512").toString().trimmed().toLower();
        e.versionPolicy = static_cast<PresetVersionPolicy>(eo.value("versionPolicy").toInt(0));
        e.required = eo.value("required").toBool(true);
        const int eCh = eo.value("allowedChannels").toInt(0);
        e.allowedChannels = eCh > 0 ? ReleaseChannelMask::fromInt(eCh) : ReleaseChannelMask(ReleaseChannelFlag::None);

        const QString pidKey = eo.value("providerId").toString().trimmed();
        const QString projId = eo.value("projectId").toString().trimmed();
        ProviderId pid = ProviderId::LocalFiles;
        if (!pidKey.isEmpty() && !projId.isEmpty() && providerIdFromKey(pidKey, &pid)
            && (pid == ProviderId::Modrinth || pid == ProviderId::CurseForge)) {
            e.providerId = pid;
            e.projectId = projId;
            e.hasProviderIdentity = true;
        }

        const QString cfgPath = eo.value("configRelativePath").toString().trimmed();
        if (!cfgPath.isEmpty()) {
            QString safeCfg;
            if (!isSafePresetConfigPath(cfgPath, &safeCfg)) {
                res.warnings << QString("Skipped unsafe configuration entry '%1'.").arg(cfgPath);
                continue;
            }
            e.isConfigFile = true;
            e.configRelativePath = safeCfg;
        }

        const QString archEntry = eo.value("archiveFileEntry").toString().trimmed();
        if (!archEntry.isEmpty()) {
            if (!entrySet.contains(archEntry)) {
                res.missingLocalFiles << (e.displayName.isEmpty() ? archEntry : e.displayName);
                res.warnings << QString("Referenced local file '%1' is missing from preset archive.").arg(archEntry);
            } else if (m_paths) {
                const auto fileRead = ContentArchiveReader::readZipEntry(archivePath, archEntry, 64LL * 1024 * 1024);
                if (fileRead.ok) {
                    const QString relOut = e.isConfigFile ? e.configRelativePath : (e.fileName.isEmpty() ? QFileInfo(archEntry).fileName() : e.fileName);
                    QString safeOut;
                    if (ModpackManifestParser::isSafeModpackRelativePath(relOut, &safeOut)) {
                        const QString absOut = QDir::cleanPath(m_paths->presetsStorageDir() + "/" + preset.id + "/files/" + safeOut);
                        if (DataPaths::isPathStrictlyInside(m_paths->presetsStorageDir(), absOut)
                            && QDir().mkpath(QFileInfo(absOut).absolutePath())) {
                            QSaveFile sf(absOut);
                            if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate)
                                && sf.write(fileRead.data) == fileRead.data.size() && sf.commit()) {
                                e.managedLocalPath = m_paths->toRelativePath(absOut);
                            }
                        }
                    }
                }
            }
        } else if (!e.hasProviderIdentity && !e.isConfigFile) {
            res.missingLocalFiles << (e.displayName.isEmpty() ? e.fileName : e.displayName);
            res.warnings << QString("Local-only entry '%1' has no provider identity and no embedded file.").arg(e.displayName);
        }

        preset.entries.push_back(std::move(e));
    }

    QString saveErr;
    const QString createdId = createPreset(preset, &saveErr);
    if (createdId.isEmpty()) {
        res.errorMessage = saveErr;
        return res;
    }
    res.ok = true;
    res.preset = *findPreset(createdId);
    return res;
}

// ================= Cross-Version & Cross-Loader Preset Resolution (§19-§23) =================

DependencyResolutionRequest PresetService::buildDependencyRequest(const ContentPreset& preset,
                                                                  const GameProfile& profile,
                                                                  const ProfileContentSnapshot& installedSnapshot,
                                                                  const QVector<ContentPinRecord>& profilePins,
                                                                  const QSet<QString>& excludedEntryIds,
                                                                  const QSet<QString>& selectedOptionalDepKeys,
                                                                  ReleaseChannelMask globalDefaultChannels) {
    DependencyResolutionRequest req;
    req.profile = profile;
    req.installedSnapshot = installedSnapshot;
    req.pins = profilePins;
    req.selectedOptionalKeys = selectedOptionalDepKeys;
    req.defaultAllowedChannels = (preset.defaultChannels != ReleaseChannelFlag::None)
                                     ? preset.defaultChannels
                                     : globalDefaultChannels;

    // Map already installed provider projects so we detect updates vs already-installed cleanly
    QHash<QString, InstalledContentItem> installedByProjKey;
    auto indexInst = [&](const QVector<InstalledContentItem>& list) {
        for (const auto& it : list) {
            if (!it.providerId.isEmpty() && !it.projectId.isEmpty()) {
                installedByProjKey.insert(makeProviderProjectKey(it.providerId, it.projectId), it);
            }
        }
    };
    indexInst(installedSnapshot.mods);
    indexInst(installedSnapshot.resourcePacks);
    indexInst(installedSnapshot.shaderPacks);

    QSet<QString> seenTargetKeys;
    for (const auto& e : preset.entries) {
        if (e.isConfigFile || excludedEntryIds.contains(e.id) || !e.hasProviderIdentity) continue;
        if (e.contentType == ContentType::Mod && profile.loader == LoaderType::Vanilla) continue;

        const QString key = e.projectKey();
        if (seenTargetKeys.contains(key)) continue;
        seenTargetKeys.insert(key);

        // If already installed and compatible, check if pinned or exact version already matches
        const bool isInstalled = installedByProjKey.contains(key);
        const auto inst = installedByProjKey.value(key);

        RequestedInstallTarget t;
        t.providerId = e.providerId;
        t.projectId = e.projectId;
        t.contentType = e.contentType;

        const PresetVersionPolicy effPol = (e.versionPolicy == PresetVersionPolicy::Mixed)
                                               ? PresetVersionPolicy::CompatibleVersions
                                               : e.versionPolicy;
        if (effPol == PresetVersionPolicy::ExactVersion) {
            // Exact version policy: never silently substitute another version! (§20)
            t.preferredVersionId = e.preferredVersionId;
        } else {
            // Compatible versions policy: resolve newest compatible release for THIS profile! (§19-§20)
            t.preferredVersionId.clear();
        }

        if (isInstalled) {
            // If already installed and compatible under CompatibleVersions, reuse without forcing churn unless ExactVersion differs
            if (effPol == PresetVersionPolicy::CompatibleVersions && inst.compatStatus == LocalCompatStatus::Compatible) {
                continue; // Will be reported honestly as AlreadyInstalled in evaluatePresetForProfile!
            }
            if (effPol == PresetVersionPolicy::ExactVersion && !e.preferredVersionId.isEmpty()
                && inst.versionId == e.preferredVersionId) {
                continue;
            }
            t.isUpdate = true;
            t.existingRelativePath = inst.relativePath;
            t.preserveDisabledState = !inst.enabled;
        }
        req.targets.push_back(std::move(t));
    }
    return req;
}

bool PresetService::looksLikeOpaqueProjectId(const QString& displayName, const QString& projectId) {
    const QString dn = displayName.trimmed();
    const QString pid = projectId.trimmed();
    if (dn.isEmpty()) return true;
    if (!pid.isEmpty() && dn.compare(pid, Qt::CaseInsensitive) == 0) return true;
    // Detect unformatted Modrinth 8-char base62 IDs (e.g. AANobbMI, gvQqBUqZ) when displayName has no spaces
    if (dn.size() == 8 && !dn.contains(' ') && !dn.contains('-') && !dn.contains('_')) {
        bool hasUpper = false, hasLower = false, allAlnum = true;
        for (QChar c : dn) {
            if (!c.isLetterOrNumber()) { allAlnum = false; break; }
            if (c.isUpper()) hasUpper = true;
            if (c.isLower()) hasLower = true;
        }
        if (allAlnum && hasUpper && hasLower && !pid.isEmpty() && dn == pid) return true;
    }
    return false;
}

QString PresetService::cachedProjectTitle(const ProviderCache* cache, ProviderId providerId, const QString& projectId) {
    if (!cache || projectId.trimmed().isEmpty()) return {};
    const QString cleanId = projectId.trimmed();
    if (providerId == ProviderId::Modrinth) {
        const auto ce = cache->get("modrinth:project:" + cleanId);
        if (ce.found && !ce.payload.isEmpty()) {
            const QJsonObject o = QJsonDocument::fromJson(ce.payload).object();
            const QString title = o.value("title").toString().trimmed();
            if (!title.isEmpty() && !looksLikeOpaqueProjectId(title, cleanId)) {
                return title;
            }
        }
    }
    return {};
}

PresetProfilePlan PresetService::evaluatePresetForProfile(const ContentPreset& preset,
                                                          const GameProfile& profile,
                                                          const ProfileContentSnapshot& installedSnapshot,
                                                          const QVector<ContentPinRecord>& profilePins,
                                                          const DependencyCandidateCatalog& catalog,
                                                          const DataPaths* paths,
                                                          const QSet<QString>& excludedEntryIds,
                                                          const QSet<QString>& selectedOptionalDepKeys,
                                                          bool allowConfigOverwrite,
                                                          ReleaseChannelMask globalDefaultChannels,
                                                          const QHash<QString, QString>& cachedTitlesByKey) {
    PresetProfilePlan plan;
    plan.profileId = profile.id;
    plan.profileName = profile.name;
    plan.mcVersion = profile.mcVersion;
    plan.loader = profile.loader;
    plan.resolved = true;

    // 1. Check optional explicit preset MC / Loader restrictions (§16)
    if (!preset.restrictedMcVersion.isEmpty()
        && preset.restrictedMcVersion.compare(profile.mcVersion, Qt::CaseInsensitive) != 0) {
        plan.hasBlockingIssues = true;
        plan.blockingReasons << QString("Preset '%1' is explicitly restricted to Minecraft %2 (target profile is %3).")
                                    .arg(preset.name, preset.restrictedMcVersion, profile.mcVersion);
        return plan;
    }
    if (preset.restrictedLoader >= 0 && static_cast<LoaderType>(preset.restrictedLoader) != profile.loader) {
        plan.hasBlockingIssues = true;
        plan.blockingReasons << QString("Preset '%1' is explicitly restricted to %2 (target profile uses %3).")
                                    .arg(preset.name, loaderName(static_cast<LoaderType>(preset.restrictedLoader)),
                                         loaderName(profile.loader));
        return plan;
    }

    // Index already-installed items & pins for target profile
    QHash<QString, InstalledContentItem> installedByProjKey;
    QHash<QString, InstalledContentItem> installedBySha1;
    auto indexInst = [&](const QVector<InstalledContentItem>& list) {
        for (const auto& it : list) {
            if (!it.providerId.isEmpty() && !it.projectId.isEmpty()) {
                installedByProjKey.insert(makeProviderProjectKey(it.providerId, it.projectId), it);
            }
            if (!it.sha1.isEmpty()) installedBySha1.insert(it.sha1.toLower(), it);
        }
    };
    indexInst(installedSnapshot.mods);
    indexInst(installedSnapshot.resourcePacks);
    indexInst(installedSnapshot.shaderPacks);

    QHash<QString, ContentPinRecord> pinByRel;
    for (const auto& pin : profilePins) {
        if (pin.isPinned()) pinByRel.insert(pin.relativePath, pin);
    }

    const ReleaseChannelMask effDefaultChan = (preset.defaultChannels != ReleaseChannelFlag::None)
                                                  ? preset.defaultChannels
                                                  : globalDefaultChannels;
    const QString gameDir = profile.gameDir.isEmpty() && paths ? paths->profileGameDir(profile.id) : profile.gameDir;

    // 2. Pre-screen every entry independently so optional unavailable entries never block required ones!
    QSet<QString> solverExcluded = excludedEntryIds;

    auto resolveEntryTitle = [&](const PresetEntry& rawEntry) -> PresetEntry {
        PresetEntry resolved = rawEntry;
        if (!resolved.hasProviderIdentity || resolved.projectId.trimmed().isEmpty()) {
            if (resolved.displayName.trimmed().isEmpty()) {
                resolved.displayName = !resolved.fileName.isEmpty() ? resolved.fileName : resolved.configRelativePath;
            }
            return resolved;
        }
        const QString pKey = resolved.projectKey();
        QString bestTitle;
        if (const auto* cat = catalog.findByKey(pKey)) {
            const QString cn = cat->project.name.trimmed();
            if (!cn.isEmpty() && !looksLikeOpaqueProjectId(cn, resolved.projectId)) {
                bestTitle = cn;
            }
        }
        if (bestTitle.isEmpty()) {
            const QString ct = cachedTitlesByKey.value(pKey).trimmed();
            if (!ct.isEmpty() && !looksLikeOpaqueProjectId(ct, resolved.projectId)) {
                bestTitle = ct;
            }
        }
        if (bestTitle.isEmpty() && installedByProjKey.contains(pKey)) {
            const QString iname = installedByProjKey.value(pKey).displayName.trimmed();
            if (!iname.isEmpty() && !looksLikeOpaqueProjectId(iname, resolved.projectId)) {
                bestTitle = iname;
            }
        }
        if (!bestTitle.isEmpty()) {
            resolved.displayName = bestTitle;
        } else if (looksLikeOpaqueProjectId(resolved.displayName, resolved.projectId)) {
            resolved.displayName = QString("%1 Project (%2)")
                                       .arg(providerDisplayName(resolved.providerId), resolved.projectId);
        }
        return resolved;
    };

    for (const auto& rawEntry : preset.entries) {
        const PresetEntry e = resolveEntryTitle(rawEntry);

        // Keep user-excluded entries visible in the preview tree so they can be re-checked anytime,
        // while excluding them from dependency solving & installation (§3, §4).
        if (excludedEntryIds.contains(e.id)) {
            PresetResolvedItem ri;
            ri.entry = e;
            ri.status = PresetItemPlanStatus::ExcludedByUser;
            ri.included = false;
            ri.blocksApplication = false;
            ri.explanation = "Excluded by user — check this item to include it again.";
            plan.items.push_back(std::move(ri));
            continue;
        }

        // 2a. Optional configuration file entry
        if (e.isConfigFile) {
            PresetResolvedItem ri;
            ri.entry = e;
            const QString srcAbs = (paths && !e.managedLocalPath.isEmpty()) ? paths->resolveManagedPath(e.managedLocalPath) : QString();
            if (srcAbs.isEmpty() || !QFileInfo::exists(srcAbs)) {
                ri.status = PresetItemPlanStatus::UnknownSource;
                ri.explanation = "Managed configuration file is missing from preset storage.";
                ri.blocksApplication = e.required;
                if (e.required) {
                    plan.hasBlockingIssues = true;
                    plan.blockingReasons << QString("Required config '%1' is missing.").arg(e.configRelativePath);
                }
                plan.items.push_back(std::move(ri));
                continue;
            }
            const QString dstAbs = QDir::cleanPath(gameDir + "/" + e.configRelativePath);
            const bool exists = QFileInfo::exists(dstAbs);
            ri.status = exists ? PresetItemPlanStatus::ConfigConflict : PresetItemPlanStatus::ConfigNew;
            ri.estimatedBytes = QFileInfo(srcAbs).size();
            ri.explanation = exists
                                 ? (allowConfigOverwrite ? "Existing config will be replaced (confirmed by user)."
                                                         : "Config file already exists — preserved unless overwrite is explicitly enabled.")
                                 : "New configuration file will be added.";
            plan.items.push_back(std::move(ri));

            PresetConfigPlan cp;
            cp.entryId = e.id;
            cp.configRelativePath = e.configRelativePath;
            cp.managedSourceAbsPath = srcAbs;
            cp.targetAlreadyExists = exists;
            cp.allowOverwrite = allowConfigOverwrite;
            cp.fileSizeBytes = QFileInfo(srcAbs).size();
            plan.configPlans.push_back(std::move(cp));
            continue;
        }

        // 2b. Vanilla profile cannot install mods (§19)
        if (e.contentType == ContentType::Mod && profile.loader == LoaderType::Vanilla) {
            PresetResolvedItem ri;
            ri.entry = e;
            ri.status = PresetItemPlanStatus::IncompatibleTarget;
            ri.explanation = "Mods cannot be installed into a Vanilla profile (loader will not be changed automatically).";
            ri.blocksApplication = e.required;
            if (e.required) {
                plan.hasBlockingIssues = true;
                plan.blockingReasons << QString("Required mod '%1' is incompatible with Vanilla profile '%2'.").arg(e.displayName, profile.name);
            }
            plan.items.push_back(std::move(ri));
            solverExcluded.insert(e.id);
            continue;
        }

        // 2c. Local-only entry without provider identity
        if (!e.hasProviderIdentity) {
            PresetResolvedItem ri;
            ri.entry = e;
            const QString srcAbs = (paths && !e.managedLocalPath.isEmpty()) ? paths->resolveManagedPath(e.managedLocalPath) : QString();
            if (!e.sha1.isEmpty() && installedBySha1.contains(e.sha1.toLower())) {
                ri.status = PresetItemPlanStatus::AlreadyInstalled;
                ri.explanation = "Identical file (SHA-1 match) already installed in target profile.";
                plan.items.push_back(std::move(ri));
            } else if (!srcAbs.isEmpty() && QFileInfo::exists(srcAbs)) {
                ri.status = PresetItemPlanStatus::LocalManagedFile;
                ri.estimatedBytes = QFileInfo(srcAbs).size();
                ri.explanation = "Retained local preset file (no online provider; compatibility not cross-version resolved).";
                plan.items.push_back(std::move(ri));
                plan.localFileCopies.push_back(e);
            } else {
                ri.status = PresetItemPlanStatus::UnknownSource;
                ri.explanation = "Unknown source: no verified online provider identity and no local file available.";
                ri.blocksApplication = e.required;
                if (e.required) {
                    plan.hasBlockingIssues = true;
                    plan.blockingReasons << QString("Required item '%1' has unknown source and cannot be obtained.").arg(e.displayName);
                }
                plan.items.push_back(std::move(ri));
            }
            continue;
        }

        // 2d. Provider-backed entry: check already installed / pinned / candidate availability in catalog
        const QString key = e.projectKey();
        const PresetVersionPolicy effPol = (e.versionPolicy == PresetVersionPolicy::Mixed)
                                               ? PresetVersionPolicy::CompatibleVersions
                                               : e.versionPolicy;

        if (installedByProjKey.contains(key)) {
            const auto& inst = installedByProjKey.value(key);
            const bool isPinned = pinByRel.contains(inst.relativePath);
            if (effPol == PresetVersionPolicy::CompatibleVersions && inst.compatStatus == LocalCompatStatus::Compatible) {
                PresetResolvedItem ri;
                ri.entry = e;
                ri.status = PresetItemPlanStatus::AlreadyInstalled;
                ri.proposedVersion = inst.version;
                ri.explanation = QString("Already installed (%1) and compatible — reused without re-downloading.").arg(inst.version);
                plan.items.push_back(std::move(ri));
                solverExcluded.insert(e.id);
                continue;
            }
            if (effPol == PresetVersionPolicy::ExactVersion && !e.preferredVersionId.isEmpty() && inst.versionId == e.preferredVersionId) {
                PresetResolvedItem ri;
                ri.entry = e;
                ri.status = PresetItemPlanStatus::AlreadyInstalled;
                ri.proposedVersion = inst.version;
                ri.explanation = QString("Exact version %1 is already installed.").arg(inst.version);
                plan.items.push_back(std::move(ri));
                solverExcluded.insert(e.id);
                continue;
            }
            if (isPinned) {
                PresetResolvedItem ri;
                ri.entry = e;
                ri.status = PresetItemPlanStatus::PinnedConflict;
                ri.explanation = QString("Target profile has '%1' pinned at %2 — preset will not silently override user pin.")
                                     .arg(inst.displayName, inst.version);
                ri.blocksApplication = e.required;
                if (e.required) {
                    plan.hasBlockingIssues = true;
                    plan.blockingReasons << ri.explanation;
                }
                plan.items.push_back(std::move(ri));
                solverExcluded.insert(e.id);
                continue;
            }
        }

        // Check if ANY eligible candidate exists in catalog for THIS profile's MC + loader + policy
        const ReleaseChannelMask chMask = (e.allowedChannels != ReleaseChannelFlag::None) ? e.allowedChannels : effDefaultChan;
        bool hasEligible = false;
        QString bestVerNum;
        qint64 bestSize = -1;
        if (const auto* catEntry = catalog.findByKey(key)) {
            for (const auto& v : catEntry->versions) {
                if (effPol == PresetVersionPolicy::ExactVersion && !e.preferredVersionId.isEmpty()
                    && v.versionId != e.preferredVersionId) {
                    continue;
                }
                QString why;
                if (DependencyResolver::isVersionCompatibleWithProfile(catEntry, v, profile, e.contentType, chMask, nullptr, nullptr, &why)) {
                    hasEligible = true;
                    bestVerNum = v.versionNumber.isEmpty() ? v.name : v.versionNumber;
                    if (const auto* pf = v.primaryFile()) bestSize = pf->sizeBytes;
                    break;
                }
            }
        }

        if (!hasEligible) {
            PresetResolvedItem ri;
            ri.entry = e;
            ri.status = PresetItemPlanStatus::UnavailableForTarget;
            ri.explanation = (effPol == PresetVersionPolicy::ExactVersion)
                                 ? QString("Exact version '%1' is not compatible with MC %2 (%3) — not silently substituted.")
                                       .arg(e.preferredVersionNumber.isEmpty() ? e.preferredVersionId : e.preferredVersionNumber,
                                            profile.mcVersion, loaderName(profile.loader))
                                 : QString("No compatible %1 release available for MC %2 (%3).")
                                       .arg(releaseChannelMaskText(chMask), profile.mcVersion, loaderName(profile.loader));
            ri.blocksApplication = e.required;
            if (e.required) {
                plan.hasBlockingIssues = true;
                plan.blockingReasons << QString("Required preset item '%1': %2").arg(e.displayName, ri.explanation);
            } else {
                plan.warnings << QString("Optional item '%1' skipped for %2: %3").arg(e.displayName, profile.name, ri.explanation);
            }
            plan.items.push_back(std::move(ri));
            solverExcluded.insert(e.id);
            continue;
        }

        PresetResolvedItem ri;
        ri.entry = e;
        ri.status = installedByProjKey.contains(key) ? PresetItemPlanStatus::RequiresUpdate : PresetItemPlanStatus::NewCompatible;
        ri.proposedVersion = bestVerNum;
        ri.estimatedBytes = bestSize;
        ri.explanation = (ri.status == PresetItemPlanStatus::RequiresUpdate)
                             ? QString("Will update existing item to compatible release %1.").arg(bestVerNum)
                             : QString("Compatible release %1 for MC %2 (%3).").arg(bestVerNum, profile.mcVersion, loaderName(profile.loader));
        plan.items.push_back(std::move(ri));
    }

    // 3. Resolve all remaining eligible provider entries + required dependencies TOGETHER in one unified solver pass! (§22)
    const auto depReq = buildDependencyRequest(preset, profile, installedSnapshot, profilePins,
                                               solverExcluded, selectedOptionalDepKeys, effDefaultChan);
    if (!depReq.targets.isEmpty()) {
        plan.dependencyResult = DependencyResolver::solve(depReq, catalog);
        plan.estimatedDownloadBytes = plan.dependencyResult.estimatedDownloadBytes;
        if (!plan.dependencyResult.solved || plan.dependencyResult.hasBlockingConflicts) {
            plan.hasBlockingIssues = true;
            for (const auto& c : plan.dependencyResult.conflicts) {
                plan.blockingReasons << c.explanation;
            }
        }
    } else {
        plan.dependencyResult.solved = true;
    }

    return plan;
}

bool PresetService::applyStagedPresetExtras(const PresetProfilePlan& plan,
                                           bool allowConfigOverwrite,
                                           int* configsAppliedOut,
                                           int* localFilesAppliedOut,
                                           QString* errorOut) const {
    if (!m_paths || !m_profileRepo || !m_contentService) {
        if (errorOut) *errorOut = "PresetService not initialized.";
        return false;
    }
    if (m_contentService->isProfileLockedForModification(plan.profileId)) {
        if (errorOut) *errorOut = "Destination profile is currently running Minecraft.";
        return false;
    }
    const auto* prof = m_profileRepo->findById(plan.profileId);
    if (!prof) {
        if (errorOut) *errorOut = "Destination profile not found.";
        return false;
    }
    const QString gameDir = prof->gameDir.isEmpty() ? m_paths->profileGameDir(plan.profileId) : prof->gameDir;

    int cfgApplied = 0;
    int locApplied = 0;

    // 1. Copy managed local preset files (non-config) without silently overwriting existing files
    for (const auto& e : plan.localFileCopies) {
        const QString srcAbs = m_paths->resolveManagedPath(e.managedLocalPath);
        if (srcAbs.isEmpty() || !QFileInfo::exists(srcAbs)) continue;
        const QString dstDir = m_contentService->contentDirectoryPath(plan.profileId, presetEntryLocalType(e.contentType));
        if (dstDir.isEmpty()) continue;
        const QString fname = DataPaths::isSafeSingleFileName(e.fileName) ? e.fileName : QFileInfo(srcAbs).fileName();
        const QString dstAbs = QDir::cleanPath(dstDir + "/" + fname);
        if (!DataPaths::isPathStrictlyInside(dstDir, dstAbs)) continue;
        if (QFileInfo::exists(dstAbs)) continue; // Never silently overwrite unrelated local file
        QDir().mkpath(dstDir);
        if (QFile::copy(srcAbs, dstAbs)) ++locApplied;
    }

    // 2. Apply optional configuration files with explicit overwrite guard & rollback safety (§22)
    struct BackedUpCfg { QString dstAbs; QString bakAbs; bool existed = false; };
    QVector<BackedUpCfg> appliedCfgs;
    const QString bakDir = m_paths->contentStagingDir() + "/preset-cfg-bak-" + QUuid::createUuid().toString(QUuid::Id128).left(10);

    bool ok = true;
    for (const auto& cp : plan.configPlans) {
        QString safeRel;
        if (!isSafePresetConfigPath(cp.configRelativePath, &safeRel)) continue;
        if (cp.targetAlreadyExists && !allowConfigOverwrite && !cp.allowOverwrite) {
            continue; // Preserve existing config file when overwrite not confirmed!
        }
        const QString dstAbs = QDir::cleanPath(gameDir + "/" + safeRel);
        if (!DataPaths::isPathStrictlyInside(gameDir, dstAbs)) continue;

        BackedUpCfg b;
        b.dstAbs = dstAbs;
        b.existed = QFileInfo::exists(dstAbs);
        if (b.existed) {
            QDir().mkpath(bakDir);
            b.bakAbs = bakDir + "/" + QString::number(appliedCfgs.size()) + ".bak";
            if (!QFile::copy(dstAbs, b.bakAbs)) {
                if (errorOut) *errorOut = "Failed backing up existing config before replacement: " + safeRel;
                ok = false;
                break;
            }
        }
        QDir().mkpath(QFileInfo(dstAbs).absolutePath());
        QFile srcF(cp.managedSourceAbsPath);
        if (!srcF.open(QIODevice::ReadOnly)) {
            if (errorOut) *errorOut = "Missing preset config source: " + safeRel;
            ok = false;
            break;
        }
        QSaveFile sf(dstAbs);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate) || sf.write(srcF.readAll()) < 0 || !sf.commit()) {
            if (errorOut) *errorOut = "Failed writing preset config: " + safeRel;
            ok = false;
            break;
        }
        appliedCfgs.push_back(b);
        ++cfgApplied;
    }

    if (!ok) {
        // Roll back any partially written config files
        for (int i = appliedCfgs.size() - 1; i >= 0; --i) {
            const auto& b = appliedCfgs[i];
            QFile::remove(b.dstAbs);
            if (b.existed && QFileInfo::exists(b.bakAbs)) {
                QFile::copy(b.bakAbs, b.dstAbs);
            }
        }
        if (QDir(bakDir).exists()) DataPaths::safeRemoveDirectoryInside(m_paths->contentStagingDir(), bakDir);
        return false;
    }

    if (QDir(bakDir).exists()) DataPaths::safeRemoveDirectoryInside(m_paths->contentStagingDir(), bakDir);
    if (locApplied > 0) m_contentService->refreshProfileSync(plan.profileId, false);
    if (configsAppliedOut) *configsAppliedOut = cfgApplied;
    if (localFilesAppliedOut) *localFilesAppliedOut = locApplied;
    return true;
}

// ================= PresetApplicationCoordinator =================

PresetApplicationCoordinator::PresetApplicationCoordinator(PresetService* presetService,
                                                           ProfileRepository* profileRepo,
                                                           InstalledContentService* contentService,
                                                           ContentUpdateService* updateService,
                                                           ContentBrowserManager* browserManager,
                                                           const DataPaths* paths,
                                                           QObject* parent)
    : QObject(parent),
      m_presetService(presetService),
      m_profileRepo(profileRepo),
      m_contentService(contentService),
      m_updateService(updateService),
      m_browser(browserManager),
      m_paths(paths),
      m_depCoord(new DependencyResolutionCoordinator(browserManager, this)) {
    connect(m_depCoord, &DependencyResolutionCoordinator::progressMessage,
            this, &PresetApplicationCoordinator::resolutionProgress);
    connect(m_depCoord, &DependencyResolutionCoordinator::resolutionFinished,
            this, &PresetApplicationCoordinator::onCurrentProfileDepResolved);
}

quint64 PresetApplicationCoordinator::resolveForProfiles(const ContentPreset& preset,
                                                         const QStringList& profileIds,
                                                         const QSet<QString>& excludedEntryIds,
                                                         const QSet<QString>& selectedOptionalDepKeys,
                                                         bool allowConfigOverwrite) {
    cancel();
    ++m_generation;
    m_preset = preset;
    m_excludedEntryIds = excludedEntryIds;
    m_selectedOptDepKeys = selectedOptionalDepKeys;
    m_allowConfigOverwrite = allowConfigOverwrite;
    m_queue = profileIds;
    m_completedPlans.clear();
    m_running = true;
    absorbCachedAndCatalogTitles(nullptr);
    startNextProfile();
    return m_generation;
}

void PresetApplicationCoordinator::cancel() {
    if (m_running) {
        ++m_generation;
    }
    m_running = false;
    m_queue.clear();
    m_currentProfileId.clear();
    if (m_depCoord) m_depCoord->cancel();
}

void PresetApplicationCoordinator::absorbCachedAndCatalogTitles(const DependencyCandidateCatalog* catalog) {
    if (catalog) {
        for (auto it = catalog->entries.constBegin(); it != catalog->entries.constEnd(); ++it) {
            const QString title = it.value().project.name.trimmed();
            if (!title.isEmpty() && !PresetService::looksLikeOpaqueProjectId(title, it.value().project.projectId)) {
                m_resolvedTitlesByKey.insert(it.key(), title);
            }
        }
    }
    if (m_browser) {
        const ProviderCache& cache = m_browser->cache();
        for (const auto& e : m_preset.entries) {
            if (!e.hasProviderIdentity || e.projectId.trimmed().isEmpty()) continue;
            const QString key = e.projectKey();
            if (m_resolvedTitlesByKey.contains(key)) continue;
            const QString cached = PresetService::cachedProjectTitle(&cache, e.providerId, e.projectId);
            if (!cached.isEmpty()) {
                m_resolvedTitlesByKey.insert(key, cached);
            }
        }
    }
}

void PresetApplicationCoordinator::startNextProfile() {
    if (!m_running) return;
    if (m_queue.isEmpty()) {
        m_running = false;
        const quint64 gen = m_generation;
        const QVector<PresetProfilePlan> finished = m_completedPlans;
        QMetaObject::invokeMethod(this, [this, gen, finished]() {
            if (gen != m_generation) return;
            emit allPlansFinished(finished);
            emit allPlansFinishedWithGeneration(gen, finished);
        }, Qt::QueuedConnection);
        return;
    }

    m_currentProfileId = m_queue.takeFirst();
    const auto* prof = m_profileRepo ? m_profileRepo->findById(m_currentProfileId) : nullptr;
    if (!prof) {
        startNextProfile();
        return;
    }

    emit resolutionProgress(QString("Resolving preset '%1' for '%2' (MC %3 · %4)...")
                                .arg(m_preset.name, prof->name, prof->mcVersion, loaderName(prof->loader)));

    const auto snap = m_contentService ? m_contentService->snapshot(m_currentProfileId) : ProfileContentSnapshot{};
    const auto pins = m_updateService ? m_updateService->pinsForProfile(m_currentProfileId) : QVector<ContentPinRecord>{};
    const auto globalCh = m_updateService ? m_updateService->defaultAllowedChannels() : ReleaseChannelMask(ReleaseChannelFlag::Release);

    // Fetch all provider-backed entries through DependencyResolutionCoordinator so we get full catalog + transitive deps!
    const auto req = PresetService::buildDependencyRequest(
        m_preset, *prof, snap, pins, m_excludedEntryIds, m_selectedOptDepKeys, globalCh);

    if (req.targets.isEmpty()) {
        // No remote provider targets needed -> evaluate locally right away
        DependencyCandidateCatalog emptyCat;
        absorbCachedAndCatalogTitles(nullptr);
        auto plan = PresetService::evaluatePresetForProfile(
            m_preset, *prof, snap, pins, emptyCat, m_paths,
            m_excludedEntryIds, m_selectedOptDepKeys, m_allowConfigOverwrite, globalCh,
            m_resolvedTitlesByKey);
        m_completedPlans.push_back(plan);
        emit profilePlanReady(plan);
        startNextProfile();
        return;
    }

    m_depCoord->startResolution(req);
}

void PresetApplicationCoordinator::onCurrentProfileDepResolved(const DependencyResolutionResult&) {
    if (!m_running) return;
    const auto* prof = m_profileRepo ? m_profileRepo->findById(m_currentProfileId) : nullptr;
    if (prof) {
        const auto snap = m_contentService ? m_contentService->snapshot(m_currentProfileId) : ProfileContentSnapshot{};
        const auto pins = m_updateService ? m_updateService->pinsForProfile(m_currentProfileId) : QVector<ContentPinRecord>{};
        const auto globalCh = m_updateService ? m_updateService->defaultAllowedChannels() : ReleaseChannelMask(ReleaseChannelFlag::Release);

        absorbCachedAndCatalogTitles(&m_depCoord->catalog());
        auto plan = PresetService::evaluatePresetForProfile(
            m_preset, *prof, snap, pins, m_depCoord->catalog(), m_paths,
            m_excludedEntryIds, m_selectedOptDepKeys, m_allowConfigOverwrite, globalCh,
            m_resolvedTitlesByKey);
        m_completedPlans.push_back(plan);
        emit profilePlanReady(plan);
    }
    startNextProfile();
}

} // namespace hiko
