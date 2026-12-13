#include "ModpackService.h"
#include "ContentArchiveReader.h"
#include "ContentMetadataParser.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSqlQuery>
#include <QUrl>
#include <QUuid>
#include <functional>

namespace hiko {

namespace {

QString nonNullStr(const QString& s) {
    return s.isNull() ? QStringLiteral("") : s;
}

bool isSensitiveOrExcludedForExport(const QString& relPath) {
    const QString lower = relPath.toLower();
    if (lower.contains("provider_secrets.ini")
        || lower.endsWith(".sqlite")
        || lower.endsWith(".sqlite-wal")
        || lower.endsWith(".sqlite-shm")
        || lower.startsWith("logs/")
        || lower.startsWith("crash-reports/")
        || lower.startsWith("natives/")
        || lower.startsWith(".fabric/")
        || lower.startsWith("libraries/")
        || lower.startsWith("assets/")
        || lower == "launcher_accounts.json"
        || lower == "launcher_profiles.json"
        || lower == "usercache.json"
        || lower == "usernamecache.json"
        || lower == "realms_persistence.json"
        || lower == "optionsof.txt.bak") {
        return true;
    }
    return false;
}

bool copyFileSafely(const QString& src, const QString& dst, QString* errorOut) {
    const QFileInfo fi(src);
    if (!fi.exists() || !fi.isFile() || fi.isSymLink()) {
        if (errorOut) *errorOut = "Source file is missing or invalid: " + src;
        return false;
    }
    if (!QDir().mkpath(QFileInfo(dst).absolutePath())) {
        if (errorOut) *errorOut = "Cannot create destination directory for: " + dst;
        return false;
    }
    if (QFileInfo::exists(dst) && !QFile::remove(dst)) {
        if (errorOut) *errorOut = "Cannot replace destination file: " + dst;
        return false;
    }
    if (!QFile::copy(src, dst)) {
        if (errorOut) *errorOut = "Failed copying file into staged profile: " + QFileInfo(dst).fileName();
        return false;
    }
    return true;
}

LocalContentType inferLocalContentType(const QString& relPath) {
    if (relPath.startsWith("mods/", Qt::CaseInsensitive)) return LocalContentType::Mod;
    if (relPath.startsWith("resourcepacks/", Qt::CaseInsensitive)) return LocalContentType::ResourcePack;
    if (relPath.startsWith("shaderpacks/", Qt::CaseInsensitive)) return LocalContentType::ShaderPack;
    if (relPath.startsWith("texturepacks/", Qt::CaseInsensitive)) return LocalContentType::TexturePack;
    if (relPath.contains("/datapacks/", Qt::CaseInsensitive)) return LocalContentType::DataPack;
    return LocalContentType::Mod;
}

} // namespace

ModpackService::ModpackService(Database* db,
                               const DataPaths* paths,
                               ProfileRepository* profileRepo,
                               InstalledContentService* contentService,
                               ContentBrowserManager* browserManager,
                               QObject* parent)
    : QObject(parent),
      m_db(db),
      m_paths(paths),
      m_profileRepo(profileRepo),
      m_contentService(contentService),
      m_browser(browserManager),
      m_archiveDownloader(this),
      m_installDownloader(this),
      m_cfNam(this) {
    m_archiveDownloader.setMaxConcurrent(2);
    m_installDownloader.setMaxConcurrent(6);

    connect(&m_archiveDownloader, &DownloadManager::logMessage, this, &ModpackService::logMessage);
    connect(&m_archiveDownloader, &DownloadManager::progressUpdated, this,
            [this](const DownloadBatchProgress& prog) {
                if (m_archiveDownloadActive) {
                    emit archiveDownloadProgress(QString("Downloading %1...").arg(m_dlProject.name), prog);
                }
            });
    connect(&m_archiveDownloader, &DownloadManager::batchFinished, this, &ModpackService::onArchiveDownloadFinished);

    connect(&m_installDownloader, &DownloadManager::logMessage, this, &ModpackService::logMessage);
    connect(&m_installDownloader, &DownloadManager::progressUpdated, this,
            [this](const DownloadBatchProgress& prog) {
                if (!m_installActive) return;
                m_activeDownloadedBytes = prog.downloadedBytes;
                int pct = 10;
                if (prog.totalBytes > 0) {
                    pct = 10 + static_cast<int>((prog.downloadedBytes * 75) / prog.totalBytes);
                } else if (prog.totalFiles > 0) {
                    pct = 10 + ((prog.completedFiles * 75) / prog.totalFiles);
                }
                emit modpackInstallProgress(
                    QString("Downloading modpack files (%1/%2)...").arg(prog.completedFiles).arg(prog.totalFiles),
                    qBound(10, pct, 85), prog);
            });
    connect(&m_installDownloader, &DownloadManager::batchFinished, this, &ModpackService::onInstallDownloadsFinished);
}

bool ModpackService::writeModpackJournal(const ModpackJournal& j, QString* errorOut) const {
    if (!m_paths || j.journalFilePath.isEmpty()) return false;
    QDir().mkpath(m_paths->contentJournalsDir());

    QJsonObject obj;
    obj.insert("type", "modpack_install");
    obj.insert("journalId", j.journalId);
    obj.insert("stagedProfileId", j.stagedProfileId);
    obj.insert("stagingDir", j.stagingDir);
    obj.insert("phase", j.phase);
    obj.insert("profileName", j.profileName);
    obj.insert("updatedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    QSaveFile sf(j.journalFilePath);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = "Unable to write modpack transaction journal.";
        return false;
    }
    sf.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    if (!sf.commit()) {
        if (errorOut) *errorOut = "Unable to commit modpack transaction journal.";
        return false;
    }
    return true;
}

bool ModpackService::readModpackJournal(const QString& path, ModpackJournal* out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const auto doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return false;
    const auto o = doc.object();
    if (o.value("type").toString() != "modpack_install") return false;

    ModpackJournal j;
    j.journalId = o.value("journalId").toString();
    j.journalFilePath = path;
    j.stagedProfileId = o.value("stagedProfileId").toString();
    j.stagingDir = o.value("stagingDir").toString();
    j.phase = o.value("phase").toString();
    j.profileName = o.value("profileName").toString();
    const bool ok = !j.journalId.isEmpty() && !j.stagedProfileId.isEmpty();
    if (out) *out = std::move(j);
    return ok;
}

void ModpackService::rollbackStagedModpack(const ModpackJournal& j) {
    if (!m_paths) return;

    // 1. Remove staging directory safely inside modpackStagingDir()
    if (!j.stagingDir.isEmpty() && DataPaths::isPathStrictlyInside(m_paths->modpackStagingDir(), j.stagingDir)) {
        DataPaths::safeRemoveDirectoryInside(m_paths->modpackStagingDir(), j.stagingDir);
    }

    // 2. Remove any partially published profile directory inside profilesDir()
    if (DataPaths::isValidProfileId(j.stagedProfileId)) {
        const QString profRoot = m_paths->profileRootDir(j.stagedProfileId);
        if (QDir(profRoot).exists() && DataPaths::isPathStrictlyInside(m_paths->profilesDir(), profRoot)) {
            DataPaths::safeRemoveDirectoryInside(m_paths->profilesDir(), profRoot);
        }
    }

    // 3. Remove any incomplete DB records for stagedProfileId
    if (m_profileRepo && m_profileRepo->findById(j.stagedProfileId) != nullptr) {
        m_profileRepo->deleteProfile(j.stagedProfileId, false);
    }
    if (m_db && m_db->isOpen() && !j.stagedProfileId.isEmpty()) {
        QSqlQuery q(m_db->connection());
        q.prepare("DELETE FROM modpack_provenance WHERE profile_id = ?");
        q.addBindValue(j.stagedProfileId);
        q.exec();

        QSqlQuery q2(m_db->connection());
        q2.prepare("DELETE FROM content_metadata_cache WHERE profile_id = ?");
        q2.addBindValue(j.stagedProfileId);
        q2.exec();
    }

    // 4. Remove journal file
    if (!j.journalFilePath.isEmpty()) {
        QFile::remove(j.journalFilePath);
    }
}

void ModpackService::cleanupDownloadedArchiveStaging(const QString& archivePath) {
    if (!m_paths) return;
    const QString stagingRoot = m_paths->modpackStagingDir();
    QString dirToClean;

    if (!archivePath.trimmed().isEmpty()) {
        const QFileInfo fi(archivePath);
        const QString parentDir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
        if (DataPaths::isPathStrictlyInside(stagingRoot, parentDir)) {
            dirToClean = parentDir;
        }
    } else if (!m_dlArchiveStageDir.isEmpty() && DataPaths::isPathStrictlyInside(stagingRoot, m_dlArchiveStageDir)) {
        dirToClean = m_dlArchiveStageDir;
    }

    if (dirToClean.isEmpty()) return;

    // Never delete a directory currently used by an active download or active install!
    const QString cleanCanon = QFileInfo(dirToClean).canonicalFilePath();
    if (m_archiveDownloadActive && !m_dlArchiveStageDir.isEmpty()) {
        const QString actDl = QFileInfo(m_dlArchiveStageDir).canonicalFilePath();
        if (!cleanCanon.isEmpty() && cleanCanon == actDl) return;
    }
    if (m_installActive && !m_activeManifest.archivePath.isEmpty()) {
        const QString actParent = QFileInfo(m_activeManifest.archivePath).absolutePath();
        if (QFileInfo(actParent).canonicalFilePath() == cleanCanon) return;
    }

    DataPaths::safeRemoveDirectoryInside(stagingRoot, dirToClean);
    if (!m_dlArchiveStageDir.isEmpty()
        && (dirToClean == m_dlArchiveStageDir || QFileInfo(m_dlArchiveStageDir).canonicalFilePath() == cleanCanon)) {
        m_dlArchiveStageDir.clear();
        m_dlArchivePath.clear();
    }
}

qint64 ModpackService::stagingDiskUsageBytes() const {
    if (!m_paths) return 0;
    QDir root(m_paths->modpackStagingDir());
    if (!root.exists()) return 0;
    qint64 total = 0;
    int visited = 0;
    std::function<void(const QString&)> walk = [&](const QString& p) {
        QDir d(p);
        const auto entries = d.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        for (const auto& fi : entries) {
            if (++visited > 30000) return;
            if (fi.isSymLink()) continue;
            if (fi.isDir()) walk(fi.absoluteFilePath());
            else if (fi.isFile()) total += fi.size();
        }
    };
    walk(m_paths->modpackStagingDir());
    return total;
}

int ModpackService::purgeAbandonedStaging(QStringList* removedNamesOut) {
    if (!m_paths) return 0;
    const QString stagingRoot = m_paths->modpackStagingDir();
    QDir root(stagingRoot);
    if (!root.exists()) return 0;

    // Collect protected canonical paths (active operations + any uncommitted recovery journals)
    QSet<QString> protectedPaths;
    auto protectDir = [&](const QString& p) {
        if (p.isEmpty()) return;
        const QString c = QFileInfo(p).canonicalFilePath();
        if (!c.isEmpty()) protectedPaths.insert(c);
        protectedPaths.insert(QDir::cleanPath(p));
    };
    if (m_archiveDownloadActive) protectDir(m_dlArchiveStageDir);
    if (m_installActive) {
        protectDir(m_activeJournal.stagingDir);
        if (!m_activeManifest.archivePath.isEmpty()) {
            protectDir(QFileInfo(m_activeManifest.archivePath).absolutePath());
        }
    }
    QDir jDir(m_paths->contentJournalsDir());
    if (jDir.exists()) {
        for (const auto& fi : jDir.entryInfoList({"modpack-*.json"}, QDir::Files)) {
            ModpackJournal j;
            if (readModpackJournal(fi.absoluteFilePath(), &j) && j.phase != "Committed") {
                protectDir(j.stagingDir);
            }
        }
    }

    int removed = 0;
    const auto entries = root.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot);
    for (const auto& fi : entries) {
        if (fi.isSymLink()) continue;
        const QString abs = fi.absoluteFilePath();
        const QString canon = fi.canonicalFilePath();
        if (protectedPaths.contains(QDir::cleanPath(abs)) || (!canon.isEmpty() && protectedPaths.contains(canon))) {
            continue;
        }
        if (fi.isDir()) {
            if (DataPaths::safeRemoveDirectoryInside(stagingRoot, abs)) {
                ++removed;
                if (removedNamesOut) removedNamesOut->push_back(fi.fileName());
            }
        } else if (fi.isFile() && DataPaths::isPathStrictlyInside(stagingRoot, abs)) {
            if (QFile::remove(abs)) {
                ++removed;
                if (removedNamesOut) removedNamesOut->push_back(fi.fileName());
            }
        }
    }
    if (removed > 0) {
        emit logMessage(LogSeverity::Info, "Modpacks",
                        QString("Cleaned up %1 abandoned temporary modpack staging item(s).").arg(removed));
    }
    return removed;
}

QVector<ModpackRecoveryReport> ModpackService::recoverInterruptedModpackInstalls() {
    QVector<ModpackRecoveryReport> reports;
    if (!m_paths) return reports;

    QDir jDir(m_paths->contentJournalsDir());
    if (jDir.exists()) {
        const auto files = jDir.entryInfoList({"modpack-*.json"}, QDir::Files);
        for (const auto& fi : files) {
            ModpackJournal j;
            if (!readModpackJournal(fi.absoluteFilePath(), &j)) {
                QFile::remove(fi.absoluteFilePath());
                continue;
            }
            if (j.phase == "Committed") {
                if (!j.stagingDir.isEmpty() && DataPaths::isPathStrictlyInside(m_paths->modpackStagingDir(), j.stagingDir)) {
                    DataPaths::safeRemoveDirectoryInside(m_paths->modpackStagingDir(), j.stagingDir);
                }
                QFile::remove(fi.absoluteFilePath());
                continue;
            }

            ModpackRecoveryReport rep;
            rep.journalId = j.journalId;
            rep.stagedProfileId = j.stagedProfileId;
            rep.previousPhase = j.phase;
            rep.cleanedStaging = !j.stagingDir.isEmpty() && QDir(j.stagingDir).exists();
            rep.removedIncompleteProfile = DataPaths::isValidProfileId(j.stagedProfileId)
                                           && (QDir(m_paths->profileRootDir(j.stagedProfileId)).exists()
                                               || (m_profileRepo && m_profileRepo->findById(j.stagedProfileId) != nullptr));
            rollbackStagedModpack(j);
            rep.message = QString("Cleaned up interrupted modpack install '%1' (stopped during %2); existing profiles untouched.")
                              .arg(j.profileName.isEmpty() ? j.stagedProfileId : j.profileName, j.phase);
            emit logMessage(LogSeverity::Warning, "Modpacks", rep.message);
            reports.push_back(std::move(rep));
        }
    }

    // Also remove any orphaned temporary archive download staging folders (dl-*) left behind from crashes/aborts
    purgeAbandonedStaging();
    return reports;
}

bool ModpackService::downloadAndInspectModpackArchive(const RemoteProjectSummary& project,
                                                      const RemoteVersionInfo& version,
                                                      bool offlineMode,
                                                      QString* immediateErrorOut) {
    if (m_archiveDownloadActive) {
        if (immediateErrorOut) *immediateErrorOut = "Another modpack manifest download is already in progress.";
        return false;
    }
    if (offlineMode) {
        if (immediateErrorOut) *immediateErrorOut = "Offline mode is enabled. Disable offline mode to download online modpacks.";
        return false;
    }
    if (!version.allowsDirectDownload || !version.primaryFile() || version.primaryFile()->downloadUrl.trimmed().isEmpty()) {
        if (immediateErrorOut) {
            *immediateErrorOut = "This modpack release restricts direct third-party downloads. Open its official page to download the archive manually, then use Import Modpack.";
        }
        return false;
    }

    const auto* pf = version.primaryFile();
    const QUrl u(pf->downloadUrl.trimmed());
    if (!u.isValid() || u.scheme().compare("https", Qt::CaseInsensitive) != 0) {
        if (immediateErrorOut) *immediateErrorOut = "Refused non-HTTPS modpack archive URL.";
        return false;
    }

    QString fname = QFileInfo(pf->fileName).fileName();
    if (fname.isEmpty() || !DataPaths::isSafeSingleFileName(fname)) {
        fname = "modpack.mrpack";
    }

    // Clean any previously finished preview archive download staging before starting a new one (§13)
    cleanupDownloadedArchiveStaging();

    const QString dlId = "dl-" + QUuid::createUuid().toString(QUuid::Id128).left(12);
    m_dlArchiveStageDir = m_paths->modpackStagingDir() + "/" + dlId;
    if (!QDir().mkpath(m_dlArchiveStageDir)) {
        if (immediateErrorOut) *immediateErrorOut = "Unable to create modpack staging directory.";
        return false;
    }
    m_dlArchivePath = m_dlArchiveStageDir + "/" + fname;
    m_dlProject = project;
    m_dlVersion = version;
    m_archiveDownloadActive = true;

    DownloadRequest dr;
    dr.url = pf->downloadUrl.trimmed();
    dr.destPath = m_dlArchivePath;
    dr.expectedSha1 = pf->sha1;
    dr.expectedSha512 = pf->sha512;
    dr.expectedSize = pf->sizeBytes;
    dr.label = QString("%1 (%2)").arg(project.name, fname);
    dr.maxRetries = 2;

    m_archiveDownloader.startBatch({dr}, offlineMode);
    return true;
}

void ModpackService::cancelArchiveDownload() {
    if (!m_archiveDownloadActive) return;
    m_archiveDownloader.cancel();
    m_archiveDownloadActive = false;
    if (!m_dlArchiveStageDir.isEmpty() && m_paths
        && DataPaths::isPathStrictlyInside(m_paths->modpackStagingDir(), m_dlArchiveStageDir)) {
        DataPaths::safeRemoveDirectoryInside(m_paths->modpackStagingDir(), m_dlArchiveStageDir);
    }
}

void ModpackService::onArchiveDownloadFinished(const DownloadBatchResult& result) {
    if (!m_archiveDownloadActive) return;
    m_archiveDownloadActive = false;

    if (!result.ok || result.cancelled || !QFileInfo::exists(m_dlArchivePath)) {
        const QString err = result.errors.isEmpty() ? "Modpack archive download failed or was cancelled." : result.errors.join("\n");
        if (m_paths && DataPaths::isPathStrictlyInside(m_paths->modpackStagingDir(), m_dlArchiveStageDir)) {
            DataPaths::safeRemoveDirectoryInside(m_paths->modpackStagingDir(), m_dlArchiveStageDir);
        }
        emit archiveDownloadedAndInspected(ModpackManifest{}, err);
        return;
    }

    ModpackManifest manifest = ModpackManifestParser::inspectArchive(m_dlArchivePath);
    if (!manifest.valid) {
        if (m_paths && DataPaths::isPathStrictlyInside(m_paths->modpackStagingDir(), m_dlArchiveStageDir)) {
            DataPaths::safeRemoveDirectoryInside(m_paths->modpackStagingDir(), m_dlArchiveStageDir);
        }
        emit archiveDownloadedAndInspected(manifest, manifest.errorMessage);
        return;
    }

    // Enrich provenance & artwork metadata from Browse project/release without overriding manifest MC/loader!
    manifest.providerId = m_dlProject.providerId;
    manifest.hasProviderIdentity = !m_dlProject.projectId.isEmpty();
    manifest.projectId = m_dlProject.projectId;
    manifest.releaseId = m_dlVersion.versionId;
    if (manifest.version.isEmpty()) manifest.version = m_dlVersion.versionNumber;
    if (manifest.author.isEmpty()) manifest.author = m_dlProject.authors.join(", ");
    if (manifest.description.isEmpty()) manifest.description = m_dlProject.summary;
    manifest.remoteIconUrl = m_dlProject.iconUrl;
    manifest.sourceUrl = m_dlProject.websiteUrl;

    emit archiveDownloadedAndInspected(manifest, QString());
}

ModpackManifest ModpackService::applyCurseForgeFileMetadata(const ModpackManifest& manifest,
                                                            const QHash<QString, RemoteVersionInfo>& resolvedByFileId) {
    ModpackManifest out = manifest;
    for (auto& f : out.files) {
        if (f.providerId != ProviderId::CurseForge || !f.needsMetadataResolution) continue;
        const auto it = resolvedByFileId.constFind(f.fileId);
        if (it == resolvedByFileId.constEnd()) {
            f.allowsDirectDownload = false;
            f.restrictionReason = QString("File %1 (Project %2) metadata could not be retrieved from CurseForge API.")
                                      .arg(f.fileId, f.projectId);
            continue;
        }
        const auto& rv = it.value();
        f.needsMetadataResolution = false;
        f.displayName = rv.name.isEmpty() ? f.displayName : rv.name;
        f.officialPageUrl = rv.officialPageUrl.isEmpty() ? f.officialPageUrl : rv.officialPageUrl;
        f.allowsDirectDownload = rv.allowsDirectDownload;
        if (const auto* pf = rv.primaryFile()) {
            QString safeName = QFileInfo(pf->fileName).fileName();
            if (!safeName.isEmpty() && DataPaths::isSafeSingleFileName(safeName)) {
                f.relativePath = "mods/" + safeName;
                if (f.displayName.startsWith("CurseForge Project")) f.displayName = safeName;
            }
            f.sha1 = pf->sha1;
            f.fileSizeBytes = pf->sizeBytes;
            if (rv.allowsDirectDownload && !pf->downloadUrl.trimmed().isEmpty()) {
                const QUrl u(pf->downloadUrl.trimmed());
                if (u.isValid() && u.scheme().compare("https", Qt::CaseInsensitive) == 0) {
                    f.downloadUrls = {pf->downloadUrl.trimmed()};
                    f.sourceUrl = pf->downloadUrl.trimmed();
                } else {
                    f.allowsDirectDownload = false;
                    f.restrictionReason = "Provider returned an invalid or non-HTTPS download URL.";
                }
            } else {
                f.allowsDirectDownload = false;
                f.restrictionReason = "CurseForge author disabled third-party distribution for this file. Download it from the official page and locate it locally.";
            }
        } else {
            f.allowsDirectDownload = false;
            f.restrictionReason = "No downloadable file entry returned by CurseForge API.";
        }
    }
    return out;
}

bool ModpackService::resolveCurseForgeManifest(const ModpackManifest& manifest,
                                               bool offlineMode,
                                               QString* immediateErrorOut) {
    if (manifest.format != ModpackFormat::CurseForgeZip) {
        if (immediateErrorOut) *immediateErrorOut = "Manifest is not a CurseForge modpack.";
        return false;
    }
    if (offlineMode) {
        if (immediateErrorOut) *immediateErrorOut = "Offline mode is enabled. CurseForge modpack resolution requires online API access.";
        return false;
    }
    const QString apiKey = m_browser ? m_browser->registry().curseForgeApiKeyForAuth() : QString();
    if (apiKey.trimmed().isEmpty()) {
        const QString msg = "CurseForge modpack resolution requires a personal CurseForge API key configured in Settings → Content Sources.";
        if (immediateErrorOut) *immediateErrorOut = msg;
        emit curseForgeResolutionFinished(manifest, false, msg);
        return false;
    }

    QJsonArray fileIds;
    for (const auto& f : manifest.files) {
        if (f.needsMetadataResolution && !f.fileId.isEmpty()) {
            fileIds.append(f.fileId.toLongLong());
        }
    }
    if (fileIds.isEmpty()) {
        emit curseForgeResolutionFinished(manifest, true, QString());
        return true;
    }

    QJsonObject body;
    body.insert("fileIds", fileIds);
    QNetworkRequest req(QUrl("https://api.curseforge.com/v1/mods/files"));
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.5.4 (Linux; Qt6)");
    req.setRawHeader("Accept", "application/json");
    req.setRawHeader("x-api-key", apiKey.toUtf8());

    QNetworkReply* reply = m_cfNam.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    ModpackManifest captured = manifest;
    connect(reply, &QNetworkReply::finished, this, [this, reply, captured]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            emit curseForgeResolutionFinished(
                captured, false,
                QString("CurseForge API request failed: %1").arg(reply->errorString()));
            return;
        }
        const auto doc = QJsonDocument::fromJson(reply->readAll());
        if (!doc.isObject() || !doc.object().value("data").isArray()) {
            emit curseForgeResolutionFinished(captured, false, "Malformed CurseForge /v1/mods/files response.");
            return;
        }
        QHash<QString, RemoteVersionInfo> resolved;
        for (const auto& v : doc.object().value("data").toArray()) {
            const auto o = v.toObject();
            RemoteVersionInfo rv;
            rv.providerId = ProviderId::CurseForge;
            rv.projectId = QString::number(o.value("modId").toInteger());
            rv.versionId = QString::number(o.value("id").toInteger());
            rv.name = o.value("displayName").toString();
            const QString dlUrl = o.value("downloadUrl").toString().trimmed();
            const bool allowDist = o.value("isAvailable").toBool(true) && !dlUrl.isEmpty();
            rv.allowsDirectDownload = allowDist;
            rv.officialPageUrl = QString("https://www.curseforge.com/projects/%1/files/%2").arg(rv.projectId, rv.versionId);

            RemoteVersionFile rf;
            rf.fileName = o.value("fileName").toString();
            rf.downloadUrl = dlUrl;
            rf.sizeBytes = o.value("fileLength").toInteger(-1);
            rf.primary = true;
            for (const auto& hv : o.value("hashes").toArray()) {
                const auto ho = hv.toObject();
                if (ho.value("algo").toInt() == 1) rf.sha1 = ho.value("value").toString().toLower();
            }
            rv.files = {rf};
            resolved.insert(rv.versionId, rv);
        }
        emit curseForgeResolutionFinished(applyCurseForgeFileMetadata(captured, resolved), true, QString());
    });
    return true;
}

bool ModpackService::extractManifestOverrides(const ModpackManifest& manifest,
                                              const QString& destGameDir,
                                              int* extractedCountOut,
                                              QString* errorOut) const {
    int count = 0;
    if (manifest.overrides.isEmpty()) {
        if (extractedCountOut) *extractedCountOut = 0;
        return true;
    }
    if (manifest.archivePath.isEmpty() || !QFileInfo::exists(manifest.archivePath)) {
        if (errorOut) *errorOut = "Source modpack archive is missing; cannot extract overrides.";
        return false;
    }

    // Extract in exact manifest order: general overrides/ FIRST, then client-overrides/ SECOND (§9).
    // Never execute scripts; enforce path containment inside destGameDir on every single entry!
    for (const auto& ov : manifest.overrides) {
        QString safeRel;
        if (!ModpackManifestParser::isSafeModpackRelativePath(ov.targetRelativePath, &safeRel)) {
            if (errorOut) *errorOut = QString("Refused unsafe override target path: '%1'.").arg(ov.targetRelativePath);
            return false;
        }
        const QString absDst = QDir::cleanPath(destGameDir + "/" + safeRel);
        if (!DataPaths::isPathStrictlyInside(destGameDir, absDst)) {
            if (errorOut) *errorOut = QString("Override target escaped profile directory: '%1'.").arg(safeRel);
            return false;
        }
        const auto readRes = ContentArchiveReader::readZipEntry(
            manifest.archivePath, ov.archiveEntryPath, 128LL * 1024 * 1024);
        if (!readRes.ok) {
            if (errorOut) *errorOut = QString("Failed extracting override '%1': %2").arg(safeRel, readRes.error);
            return false;
        }
        if (!QDir().mkpath(QFileInfo(absDst).absolutePath())) {
            if (errorOut) *errorOut = "Failed creating directory for override: " + safeRel;
            return false;
        }
        QSaveFile sf(absDst);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            if (errorOut) *errorOut = "Failed opening override target for write: " + safeRel;
            return false;
        }
        if (sf.write(readRes.data) != readRes.data.size() || !sf.commit()) {
            if (errorOut) *errorOut = "Failed committing override file: " + safeRel;
            return false;
        }
        ++count;
    }

    if (extractedCountOut) *extractedCountOut = count;
    return true;
}

bool ModpackService::saveModpackProvenance(const QString& profileId,
                                           const ModpackManifest& manifest,
                                           const QStringList& managedRelPaths) const {
    if (!m_db || !m_db->isOpen() || profileId.isEmpty()) return false;
    QJsonArray arr;
    for (const QString& p : managedRelPaths) arr.append(p);

    QSqlQuery q(m_db->connection());
    q.prepare(R"(
        INSERT INTO modpack_provenance(
            profile_id, format, provider_id, project_id, release_id,
            version_name, manifest_sha256, manifest_json, managed_files_json, installed_at
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(profile_id) DO UPDATE SET
            format = excluded.format,
            provider_id = excluded.provider_id,
            project_id = excluded.project_id,
            release_id = excluded.release_id,
            version_name = excluded.version_name,
            manifest_sha256 = excluded.manifest_sha256,
            manifest_json = excluded.manifest_json,
            managed_files_json = excluded.managed_files_json,
            installed_at = excluded.installed_at
    )");
    q.addBindValue(nonNullStr(profileId));
    q.addBindValue(nonNullStr(modpackFormatKey(manifest.format)));
    q.addBindValue(nonNullStr(manifest.hasProviderIdentity ? providerIdKey(manifest.providerId) : QString()));
    q.addBindValue(nonNullStr(manifest.projectId));
    q.addBindValue(nonNullStr(manifest.releaseId));
    q.addBindValue(nonNullStr(manifest.version));
    q.addBindValue(nonNullStr(manifest.manifestSha256));
    q.addBindValue(nonNullStr(manifest.rawManifestJson));
    q.addBindValue(QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    return q.exec();
}

ModpackProvenanceRecord ModpackService::provenanceForProfile(const QString& profileId) const {
    ModpackProvenanceRecord rec;
    if (!m_db || !m_db->isOpen() || profileId.isEmpty()) return rec;

    QSqlQuery q(m_db->connection());
    q.prepare(R"(
        SELECT format, provider_id, project_id, release_id, version_name,
               manifest_sha256, manifest_json, managed_files_json, installed_at
        FROM modpack_provenance WHERE profile_id = ?
    )");
    q.addBindValue(profileId);
    if (!q.exec() || !q.next()) return rec;

    rec.profileId = profileId;
    const QString fmt = q.value(0).toString();
    if (fmt == "modrinth_mrpack") rec.format = ModpackFormat::ModrinthMrpack;
    else if (fmt == "curseforge_zip") rec.format = ModpackFormat::CurseForgeZip;
    else if (fmt == "hiko_profile") rec.format = ModpackFormat::HikoProfile;
    rec.providerId = q.value(1).toString();
    rec.projectId = q.value(2).toString();
    rec.releaseId = q.value(3).toString();
    rec.versionName = q.value(4).toString();
    rec.manifestSha256 = q.value(5).toString();
    rec.manifestJson = q.value(6).toString();
    const auto doc = QJsonDocument::fromJson(q.value(7).toByteArray());
    if (doc.isArray()) {
        for (const auto& v : doc.array()) rec.managedRelativePaths << v.toString();
    }
    rec.installedAt = q.value(8).toString();
    return rec;
}

bool ModpackService::isModpackManagedFile(const QString& profileId, const QString& relativePath) const {
    const auto prov = provenanceForProfile(profileId);
    if (!prov.isValid()) return false;
    QString clean = relativePath;
    if (clean.endsWith(".disabled", Qt::CaseInsensitive)) {
        clean.chop(QStringLiteral(".disabled").size());
    }
    return prov.managedRelativePaths.contains(relativePath) || prov.managedRelativePaths.contains(clean);
}

ModpackInstallResult ModpackService::finalizeStagedInstall(const ModpackManifest& manifest,
                                                           const ModpackInstallOptions& options,
                                                           ModpackJournal& journal,
                                                           const QVector<ModpackFileEntry>& installedEntries,
                                                           int skippedOptionalCount,
                                                           qint64 downloadedBytes,
                                                           qint64 elapsedMs) {
    ModpackInstallResult res;
    res.profileName = journal.profileName;
    res.skippedOptionalCount = skippedOptionalCount;
    res.downloadedBytes = downloadedBytes;

    const QString stagedGameDir = journal.stagingDir + "/game";

    // 1. Validate downloaded / staged mod JARs & ZIPs (structure only — never execute mod code!)
    for (const auto& f : installedEntries) {
        if (f.embeddedInArchive) continue;
        const QString absPath = QDir::cleanPath(stagedGameDir + "/" + f.relativePath);
        if (!QFileInfo::exists(absPath)) {
            res.errorMessage = QString("Required modpack file missing from staging: '%1'.").arg(f.relativePath);
            rollbackStagedModpack(journal);
            res.rolledBack = true;
            return res;
        }
        if (f.relativePath.endsWith(".jar", Qt::CaseInsensitive)
            || f.relativePath.endsWith(".zip", Qt::CaseInsensitive)) {
            QString zipErr;
            if (!ContentArchiveReader::isValidZipFile(absPath, &zipErr)) {
                res.errorMessage = QString("Archive integrity check failed for '%1': %2").arg(f.relativePath, zipErr);
                rollbackStagedModpack(journal);
                res.rolledBack = true;
                return res;
            }
        }
    }

    // 2. Extract overrides (general first, then client-overrides)
    journal.phase = "ExtractingOverrides";
    writeModpackJournal(journal);
    if (m_testFailPhase == "ExtractingOverrides") {
        res.errorMessage = "Simulated failure during override extraction.";
        rollbackStagedModpack(journal);
        res.rolledBack = true;
        return res;
    }

    int ovCount = 0;
    QString ovErr;
    if (!extractManifestOverrides(manifest, stagedGameDir, &ovCount, &ovErr)) {
        res.errorMessage = ovErr;
        rollbackStagedModpack(journal);
        res.rolledBack = true;
        return res;
    }
    res.extractedOverridesCount = ovCount;

    // 3. Publish staged profile directory atomically into profiles/<stagedProfileId>
    journal.phase = "Publishing";
    writeModpackJournal(journal);
    if (m_testFailPhase == "Publishing") {
        res.errorMessage = "Simulated failure during profile publication.";
        rollbackStagedModpack(journal);
        res.rolledBack = true;
        return res;
    }

    const QString finalRoot = m_paths->profileRootDir(journal.stagedProfileId);
    if (!QDir().mkpath(m_paths->profilesDir())) {
        res.errorMessage = "Unable to create profiles root directory.";
        rollbackStagedModpack(journal);
        res.rolledBack = true;
        return res;
    }
    if (QDir(finalRoot).exists()) {
        res.errorMessage = "Destination profile directory already exists.";
        rollbackStagedModpack(journal);
        res.rolledBack = true;
        return res;
    }
    if (!QDir().rename(journal.stagingDir, finalRoot)) {
        QString copyErr;
        if (!DataPaths::safeCopyDirectoryNoSymlinks(journal.stagingDir, finalRoot, &copyErr)) {
            res.errorMessage = "Failed publishing staged modpack profile: " + copyErr;
            rollbackStagedModpack(journal);
            res.rolledBack = true;
            return res;
        }
        DataPaths::safeRemoveDirectoryInside(m_paths->modpackStagingDir(), journal.stagingDir);
    }

    // 4. Register unified GameProfile in SQLite (InstallState::NotInstalled so Play verifies/installs MC runtime!)
    GameProfile prof;
    prof.id = journal.stagedProfileId;
    prof.name = journal.profileName;
    prof.mcVersion = manifest.mcVersion;
    prof.loader = manifest.loader;
    prof.loaderVersion = manifest.loaderVersion;
    prof.origin = (manifest.format == ModpackFormat::HikoProfile)
                      ? ProfileOrigin::CustomProfile
                      : ProfileOrigin::Modpack;
    prof.description = manifest.description;
    prof.iconKey = !manifest.iconKey.isEmpty()
                       ? manifest.iconKey
                       : (manifest.loader == LoaderType::Fabric ? "fabric"
                          : manifest.loader == LoaderType::Forge ? "forge"
                          : manifest.loader == LoaderType::NeoForge ? "neoforge" : "sakura");
    prof.coverKey = !manifest.coverKey.isEmpty()
                        ? manifest.coverKey
                        : (manifest.loader == LoaderType::Fabric ? "sakura_grove"
                           : manifest.loader == LoaderType::Forge ? "emerald_valley"
                           : manifest.loader == LoaderType::NeoForge ? "deep_slate" : "vanilla_plains");
    prof.sourceMetadata = QString("%1%2%3")
                              .arg(modpackFormatDisplayName(manifest.format),
                                   manifest.version.isEmpty() ? QString() : (" • v" + manifest.version),
                                   manifest.author.isEmpty() ? QString() : (" by " + manifest.author));
    prof.installState = ProfileInstallState::NotInstalled;
    prof.gameDir = m_paths->profileGameDir(prof.id);
    if (manifest.recommendedRamMb >= 1024 && manifest.recommendedRamMb <= 32768) {
        prof.useGlobalMemory = false;
        prof.maxRamMb = manifest.recommendedRamMb;
        prof.minRamMb = qMin(1024, prof.maxRamMb / 2);
    }

    // Import optional icon/cover embedded in HikoProfile or supplied by options
    auto importMediaFile = [&](const QString& srcPath, const QString& destDir, const QString& baseName) -> QString {
        if (srcPath.isEmpty() || !QFileInfo::exists(srcPath)) return {};
        QDir().mkpath(destDir);
        const QString ext = QFileInfo(srcPath).suffix().isEmpty() ? "png" : QFileInfo(srcPath).suffix();
        const QString dst = destDir + "/" + baseName + "." + ext;
        QFile::remove(dst);
        if (QFile::copy(srcPath, dst)) return m_paths->toRelativePath(dst);
        return {};
    };
    auto importMediaEntry = [&](const QString& archiveEntry, const QString& destDir, const QString& baseName) -> QString {
        if (archiveEntry.isEmpty() || manifest.archivePath.isEmpty()) return {};
        const auto rr = ContentArchiveReader::readZipEntry(manifest.archivePath, archiveEntry, 4LL * 1024 * 1024);
        if (!rr.ok || rr.data.isEmpty()) return {};
        QDir().mkpath(destDir);
        const QString ext = QFileInfo(archiveEntry).suffix().isEmpty() ? "png" : QFileInfo(archiveEntry).suffix();
        const QString dst = destDir + "/" + baseName + "." + ext;
        QSaveFile sf(dst);
        if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate) && sf.write(rr.data) == rr.data.size() && sf.commit()) {
            return m_paths->toRelativePath(dst);
        }
        return {};
    };

    if (!options.customIconLocalPath.isEmpty()) {
        prof.customIconPath = importMediaFile(options.customIconLocalPath, m_paths->iconsDir(), prof.id);
    } else if (!manifest.iconArchiveEntry.isEmpty()) {
        prof.customIconPath = importMediaEntry(manifest.iconArchiveEntry, m_paths->iconsDir(), prof.id);
    }
    if (!options.customCoverLocalPath.isEmpty()) {
        prof.coverImagePath = importMediaFile(options.customCoverLocalPath, m_paths->coversDir(), prof.id);
    } else if (!manifest.coverArchiveEntry.isEmpty()) {
        prof.coverImagePath = importMediaEntry(manifest.coverArchiveEntry, m_paths->coversDir(), prof.id);
    }

    QString repoErr;
    const QString createdId = m_profileRepo->createProfile(prof, &repoErr);
    if (createdId.isEmpty()) {
        res.errorMessage = "Failed registering modpack profile in SQLite: " + repoErr;
        rollbackStagedModpack(journal);
        res.rolledBack = true;
        return res;
    }

    // 5. Save modpack provenance & record verified provider attribution for installed files
    QStringList managedPaths;
    for (const auto& f : installedEntries) managedPaths << f.relativePath;
    for (const auto& o : manifest.overrides) {
        if (!managedPaths.contains(o.targetRelativePath)) managedPaths << o.targetRelativePath;
    }
    saveModpackProvenance(createdId, manifest, managedPaths);

    if (m_contentService) {
        m_contentService->refreshProfileSync(createdId, false);
        if (m_browser) {
            auto& installSvc = m_browser->installService();
            for (const auto& f : installedEntries) {
                if (!f.hasProviderIdentity) continue;
                installSvc.recordProviderAttribution(
                    createdId, inferLocalContentType(f.relativePath), f.relativePath,
                    f.providerId, f.projectId, f.versionId, f.sourceUrl, f.sha1, f.sha512);
            }
            m_contentService->refreshProfileSync(createdId, false);
        }
    }

    // 6. Mark journal Committed and clean up temporary archive download staging if any (§13)
    journal.phase = "Committed";
    writeModpackJournal(journal);
    QFile::remove(journal.journalFilePath);
    cleanupDownloadedArchiveStaging(manifest.archivePath);

    res.ok = true;
    res.createdProfileId = createdId;
    res.downloadedFilesCount = installedEntries.size();
    res.elapsedMs = elapsedMs;
    res.notes << QString("Installed %1 modpack file(s) and %2 override file(s) into independent profile '%3'.")
                     .arg(res.downloadedFilesCount).arg(res.extractedOverridesCount).arg(prof.name);
    res.notes << "Modpack content is ready. Press Play on Home to install/verify Minecraft & loader runtime files and launch.";

    emit logMessage(LogSeverity::Info, "Modpacks",
                    QString("Installed modpack '%1' (%2, MC %3 %4) -> profile [%5] in %6 ms.")
                        .arg(prof.name, modpackFormatDisplayName(manifest.format), prof.mcVersion,
                             loaderName(prof.loader), createdId.left(8))
                        .arg(elapsedMs));
    return res;
}

bool ModpackService::startModpackInstall(const ModpackManifest& manifest,
                                         const ModpackInstallOptions& options,
                                         bool offlineMode,
                                         QString* immediateErrorOut) {
    if (m_installActive) {
        if (immediateErrorOut) *immediateErrorOut = "Another modpack installation is already in progress.";
        return false;
    }
    if (!manifest.valid || !isModpackFormatSupported(manifest.format)) {
        if (immediateErrorOut) *immediateErrorOut = manifest.errorMessage.isEmpty() ? "Invalid or unsupported modpack manifest." : manifest.errorMessage;
        return false;
    }
    if (!m_paths || !m_profileRepo) {
        if (immediateErrorOut) *immediateErrorOut = "ModpackService is not properly initialized.";
        return false;
    }

    // Determine exact selected files and validate availability before touching disk!
    QVector<ModpackFileEntry> selectedAll;
    QVector<ModpackFileEntry> toDownload;
    QVector<QPair<ModpackFileEntry, QString>> manualLocalCopies;
    int skippedOpt = 0;

    for (const auto& f : manifest.files) {
        if (f.isExcludedForClient()) continue;
        if (f.isOptionalForClient() && !options.selectedOptionalRelativePaths.contains(f.relativePath)) {
            ++skippedOpt;
            continue;
        }
        if (f.embeddedInArchive) {
            selectedAll.push_back(f);
            continue;
        }
        const QString manualPath = options.manualFileOverridesByRelPath.value(f.relativePath, f.localManualPath);
        if (!manualPath.trimmed().isEmpty()) {
            if (!QFileInfo::exists(manualPath)) {
                if (immediateErrorOut) *immediateErrorOut = QString("Manually supplied file for '%1' does not exist.").arg(f.displayName);
                return false;
            }
            if (!f.sha1.isEmpty() || !f.sha512.isEmpty()) {
                if (!DownloadManager::isFileValidOnDisk(manualPath, f.sha1, f.fileSizeBytes, f.sha512)) {
                    if (immediateErrorOut) *immediateErrorOut = QString("Manually supplied file for '%1' failed checksum/size verification.").arg(f.displayName);
                    return false;
                }
            }
            selectedAll.push_back(f);
            manualLocalCopies.push_back({f, manualPath});
            continue;
        }

        if (f.needsMetadataResolution) {
            if (immediateErrorOut) {
                *immediateErrorOut = "CurseForge modpack metadata has not been resolved yet (requires a personal CurseForge API key in Settings → Content Sources).";
            }
            return false;
        }
        if (!f.allowsDirectDownload || f.downloadUrls.isEmpty()) {
            if (immediateErrorOut) {
                *immediateErrorOut = QString("Required file '%1' restricts direct third-party downloads. Download it from %2 and locate it manually before installing.")
                                         .arg(f.displayName, f.officialPageUrl.isEmpty() ? "its official page" : f.officialPageUrl);
            }
            return false;
        }
        if (offlineMode) {
            if (immediateErrorOut) *immediateErrorOut = "Offline mode is enabled. Disable offline mode to download modpack files.";
            return false;
        }
        selectedAll.push_back(f);
        toDownload.push_back(f);
    }

    const QString profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString jId = "mp-" + profileId.left(12);
    const QString profName = options.profileName.trimmed().isEmpty() ? manifest.name : options.profileName.trimmed();

    ModpackJournal j;
    j.journalId = jId;
    j.journalFilePath = m_paths->contentJournalsDir() + "/modpack-" + jId + ".json";
    j.stagedProfileId = profileId;
    j.stagingDir = m_paths->modpackStagingDir() + "/" + jId;
    j.phase = "Staging";
    j.profileName = profName;

    if (!QDir().mkpath(j.stagingDir + "/game") || !QDir().mkpath(j.stagingDir + "/natives") || !QDir().mkpath(j.stagingDir + "/logs")) {
        if (immediateErrorOut) *immediateErrorOut = "Failed creating staged modpack directory.";
        return false;
    }
    if (!writeModpackJournal(j, immediateErrorOut)) {
        rollbackStagedModpack(j);
        return false;
    }

    // Copy any manually supplied local files into staged game dir
    for (const auto& pair : manualLocalCopies) {
        const QString absDst = QDir::cleanPath(j.stagingDir + "/game/" + pair.first.relativePath);
        if (!DataPaths::isPathStrictlyInside(j.stagingDir + "/game", absDst)
            || !copyFileSafely(pair.second, absDst, immediateErrorOut)) {
            rollbackStagedModpack(j);
            return false;
        }
    }

    m_activeManifest = manifest;
    m_activeOptions = options;
    m_activeJournal = j;
    m_activeAllSelectedEntries = selectedAll;
    m_activeDownloadEntries = toDownload;
    m_activeSkippedOptional = skippedOpt;
    m_activeDownloadedBytes = 0;
    m_activeTimer.restart();
    m_installActive = true;

    emit modpackInstallStarted(profName);

    // If no remote downloads needed (e.g., HikoProfile native archive or all manual files), finalize synchronously!
    if (toDownload.isEmpty()) {
        m_installActive = false;
        const auto res = finalizeStagedInstall(m_activeManifest, m_activeOptions, m_activeJournal,
                                               m_activeAllSelectedEntries, m_activeSkippedOptional,
                                               0, m_activeTimer.elapsed());
        emit modpackInstallFinished(res);
        return res.ok;
    }

    // Build DownloadRequests for exact manifest URLs, hashes, and sizes (§9)
    m_activeJournal.phase = "Downloading";
    writeModpackJournal(m_activeJournal);

    QVector<DownloadRequest> reqs;
    reqs.reserve(toDownload.size());
    for (const auto& f : toDownload) {
        const QString absDst = QDir::cleanPath(j.stagingDir + "/game/" + f.relativePath);
        if (!DataPaths::isPathStrictlyInside(j.stagingDir + "/game", absDst)) {
            m_installActive = false;
            rollbackStagedModpack(m_activeJournal);
            if (immediateErrorOut) *immediateErrorOut = "Unsafe modpack file path escaped staging directory: " + f.relativePath;
            return false;
        }
        DownloadRequest dr;
        dr.url = f.downloadUrls.first();
        dr.destPath = absDst;
        dr.expectedSha1 = f.sha1;
        dr.expectedSha512 = f.sha512;
        dr.expectedSize = f.fileSizeBytes;
        dr.label = f.displayName;
        dr.maxRetries = 2;
        reqs.push_back(std::move(dr));
    }

    m_installDownloader.startBatch(reqs, offlineMode);
    return true;
}

void ModpackService::cancelActiveInstall() {
    if (!m_installActive) return;
    m_installDownloader.cancel();
    m_installActive = false;
    rollbackStagedModpack(m_activeJournal);
    cleanupDownloadedArchiveStaging(m_activeManifest.archivePath);
    ModpackInstallResult res;
    res.cancelled = true;
    res.rolledBack = true;
    res.profileName = m_activeJournal.profileName;
    res.errorMessage = "Modpack installation cancelled by user; staged files cleaned up.";
    emit modpackInstallFinished(res);
}

void ModpackService::onInstallDownloadsFinished(const DownloadBatchResult& result) {
    if (!m_installActive) return;
    m_installActive = false;

    if (!result.ok || result.cancelled || m_testFailPhase == "Downloading") {
        rollbackStagedModpack(m_activeJournal);
        cleanupDownloadedArchiveStaging(m_activeManifest.archivePath);
        ModpackInstallResult res;
        res.ok = false;
        res.cancelled = result.cancelled;
        res.rolledBack = true;
        res.profileName = m_activeJournal.profileName;
        res.errorMessage = result.errors.isEmpty() ? "One or more modpack files failed download or checksum verification." : result.errors.join("\n");
        emit logMessage(LogSeverity::Error, "Modpacks", "Modpack install failed and rolled back: " + res.errorMessage);
        emit modpackInstallFinished(res);
        return;
    }

    emit modpackInstallProgress("Applying modpack overrides & finalizing profile...", 90, DownloadBatchProgress{});
    const auto res = finalizeStagedInstall(m_activeManifest, m_activeOptions, m_activeJournal,
                                           m_activeAllSelectedEntries, m_activeSkippedOptional,
                                           m_activeDownloadedBytes, m_activeTimer.elapsed());
    emit modpackInstallFinished(res);
}

bool ModpackService::executeLocalModpackInstall(const ModpackManifest& manifest,
                                                const ModpackInstallOptions& options,
                                                const QHash<QString, QString>& preStagedFilesByRelPath,
                                                ModpackInstallResult* resultOut) {
    ModpackInstallResult res;
    QElapsedTimer timer;
    timer.start();

    if (!manifest.valid || !isModpackFormatSupported(manifest.format)) {
        res.errorMessage = manifest.errorMessage.isEmpty() ? "Invalid or unsupported modpack manifest." : manifest.errorMessage;
        if (resultOut) *resultOut = res;
        return false;
    }
    if (!m_paths || !m_profileRepo) {
        res.errorMessage = "ModpackService not initialized.";
        if (resultOut) *resultOut = res;
        return false;
    }

    QVector<ModpackFileEntry> selected;
    int skippedOpt = 0;
    for (const auto& f : manifest.files) {
        if (f.isExcludedForClient()) continue;
        if (f.isOptionalForClient() && !options.selectedOptionalRelativePaths.contains(f.relativePath)) {
            ++skippedOpt;
            continue;
        }
        selected.push_back(f);
    }

    const QString profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString jId = "mp-" + profileId.left(12);
    const QString profName = options.profileName.trimmed().isEmpty() ? manifest.name : options.profileName.trimmed();

    ModpackJournal j;
    j.journalId = jId;
    j.journalFilePath = m_paths->contentJournalsDir() + "/modpack-" + jId + ".json";
    j.stagedProfileId = profileId;
    j.stagingDir = m_paths->modpackStagingDir() + "/" + jId;
    j.phase = "Staging";
    j.profileName = profName;

    if (!QDir().mkpath(j.stagingDir + "/game") || !QDir().mkpath(j.stagingDir + "/natives") || !QDir().mkpath(j.stagingDir + "/logs")) {
        res.errorMessage = "Failed creating staged modpack directory.";
        if (resultOut) *resultOut = res;
        return false;
    }
    QString jErr;
    if (!writeModpackJournal(j, &jErr)) {
        rollbackStagedModpack(j);
        res.errorMessage = jErr;
        if (resultOut) *resultOut = res;
        return false;
    }

    qint64 totalBytes = 0;
    for (const auto& f : selected) {
        if (f.embeddedInArchive) continue;
        const QString src = options.manualFileOverridesByRelPath.value(
            f.relativePath, preStagedFilesByRelPath.value(f.relativePath, f.localManualPath));
        if (src.isEmpty() || !QFileInfo::exists(src)) {
            rollbackStagedModpack(j);
            res.rolledBack = true;
            res.errorMessage = QString("Missing required modpack file '%1'.").arg(f.relativePath);
            if (resultOut) *resultOut = res;
            return false;
        }
        if (!DownloadManager::isFileValidOnDisk(src, f.sha1, f.fileSizeBytes, f.sha512)) {
            rollbackStagedModpack(j);
            res.rolledBack = true;
            res.errorMessage = QString("Checksum or size verification failed for '%1'.").arg(f.relativePath);
            if (resultOut) *resultOut = res;
            return false;
        }
        const QString absDst = QDir::cleanPath(j.stagingDir + "/game/" + f.relativePath);
        QString cpErr;
        if (!DataPaths::isPathStrictlyInside(j.stagingDir + "/game", absDst)
            || !copyFileSafely(src, absDst, &cpErr)) {
            rollbackStagedModpack(j);
            res.rolledBack = true;
            res.errorMessage = cpErr.isEmpty() ? "Unsafe target path in modpack." : cpErr;
            if (resultOut) *resultOut = res;
            return false;
        }
        totalBytes += QFileInfo(absDst).size();
    }

    res = finalizeStagedInstall(manifest, options, j, selected, skippedOpt, totalBytes, timer.elapsed());
    if (resultOut) *resultOut = res;
    return res.ok;
}

// ================= Profile Export (§14) =================

ProfileExportResult ModpackService::exportProfile(const QString& profileId, const ProfileExportOptions& options) const {
    ProfileExportResult res;
    res.outputPath = options.destinationPath;
    if (!m_profileRepo || !m_paths) {
        res.errorMessage = "ModpackService not initialized.";
        return res;
    }
    const auto* prof = m_profileRepo->findById(profileId);
    if (!prof) {
        res.errorMessage = "Profile not found.";
        return res;
    }
    if (options.destinationPath.trimmed().isEmpty()) {
        res.errorMessage = "Destination export path is empty.";
        return res;
    }
    if (options.format == ProfileExportFormat::ModrinthMrpack) {
        return exportProfileMrpack(*prof, options);
    }
    return exportProfileNative(*prof, options);
}

ProfileExportResult ModpackService::exportProfileNative(const GameProfile& profile,
                                                        const ProfileExportOptions& options) const {
    ProfileExportResult res;
    res.outputPath = options.destinationPath;

    const QString gameDir = profile.gameDir.isEmpty() ? m_paths->profileGameDir(profile.id) : profile.gameDir;
    const auto snap = m_contentService ? m_contentService->snapshot(profile.id) : ProfileContentSnapshot{};

    QVector<QPair<QString, QString>> diskEntries;
    QJsonArray filesJson;
    QSet<QString> addedRel;

    auto addContentList = [&](const QVector<InstalledContentItem>& items) {
        for (const auto& it : items) {
            if (it.isDirectory || !QFileInfo::exists(it.absolutePath) || QFileInfo(it.absolutePath).isSymLink()) continue;
            if (isSensitiveOrExcludedForExport(it.relativePath) || addedRel.contains(it.relativePath)) continue;
            addedRel.insert(it.relativePath);

            const QString entryPath = "game/" + it.relativePath;
            diskEntries.push_back({entryPath, it.absolutePath});

            const QString sha1 = it.sha1.isEmpty() ? DownloadManager::computeFileSha1(it.absolutePath) : it.sha1;
            const QString sha512 = it.sha512.isEmpty() ? DownloadManager::computeFileSha512(it.absolutePath) : it.sha512;

            QJsonObject fo;
            fo.insert("relativePath", it.relativePath);
            fo.insert("displayName", it.displayName);
            fo.insert("fileSize", QFileInfo(it.absolutePath).size());
            fo.insert("sha1", sha1);
            fo.insert("sha512", sha512);
            fo.insert("embedded", true);
            fo.insert("archiveEntryPath", entryPath);
            if (!it.providerId.isEmpty()) fo.insert("providerId", it.providerId);
            if (!it.projectId.isEmpty()) fo.insert("projectId", it.projectId);
            if (!it.versionId.isEmpty()) fo.insert("versionId", it.versionId);
            if (!it.sourceUrl.isEmpty()) fo.insert("sourceUrl", it.sourceUrl);
            filesJson.append(fo);
            ++res.embeddedFilesCount;
        }
    };

    if (options.includeMods) addContentList(snap.mods);
    if (options.includeResourcePacks) addContentList(snap.resourcePacks);
    if (options.includeShaderPacks) addContentList(snap.shaderPacks);

    // Optional configs (config/, options.txt, optionsshaders.txt, defaultconfigs/) — never credentials/accounts!
    if (options.includeConfigs && QDir(gameDir).exists()) {
        auto addSubtree = [&](const QString& subDirName) {
            const QString absSub = gameDir + "/" + subDirName;
            if (!QDir(absSub).exists()) return;
            QDirIterator it(absSub, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString fp = it.next();
                const QFileInfo fi(fp);
                if (fi.isSymLink()) continue;
                const QString rel = QDir(gameDir).relativeFilePath(fp);
                if (isSensitiveOrExcludedForExport(rel) || addedRel.contains(rel)) continue;
                addedRel.insert(rel);
                diskEntries.push_back({"game/" + rel, fp});
                ++res.embeddedFilesCount;
            }
        };
        addSubtree("config");
        addSubtree("defaultconfigs");
        for (const char* singleCfgRaw : {"options.txt", "optionsshaders.txt", "servers.dat"}) {
            const QString singleCfg = QString::fromLatin1(singleCfgRaw);
            const QString fp = gameDir + "/" + singleCfg;
            const QFileInfo fi(fp);
            if (fi.exists() && fi.isFile() && !fi.isSymLink() && !addedRel.contains(singleCfg)) {
                addedRel.insert(singleCfg);
                diskEntries.push_back({"game/" + singleCfg, fp});
                ++res.embeddedFilesCount;
            }
        }
    }

    // Optional worlds (EXCLUDED by default!) & world datapacks
    QJsonArray includedWorldsJson;
    if (options.includeWorlds) {
        const QString savesDir = gameDir + "/saves";
        for (const auto& w : snap.worlds) {
            if (!options.selectedWorldFolders.isEmpty() && !options.selectedWorldFolders.contains(w.folderName)) continue;
            const QString wDir = savesDir + "/" + w.folderName;
            if (!QDir(wDir).exists()) continue;
            includedWorldsJson.append(w.folderName);
            QDirIterator it(wDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString fp = it.next();
                const QFileInfo fi(fp);
                if (fi.isSymLink()) continue;
                const QString rel = QDir(gameDir).relativeFilePath(fp);
                if (isSensitiveOrExcludedForExport(rel) || addedRel.contains(rel)) continue;
                addedRel.insert(rel);
                diskEntries.push_back({"game/" + rel, fp});
                ++res.embeddedFilesCount;
            }
        }
    } else if (options.includeDataPacks) {
        for (const auto& w : snap.worlds) {
            addContentList(w.dataPacks);
        }
    }

    // Optional managed icon & cover (strictly portable paths, never absolute host paths!)
    QString iconEntry, coverEntry;
    if (options.includeIconAndCover) {
        if (!profile.customIconPath.isEmpty()) {
            const QString absIcon = m_paths->resolveManagedPath(profile.customIconPath);
            const QFileInfo fi(absIcon);
            if (fi.exists() && fi.isFile() && !fi.isSymLink()) {
                iconEntry = "media/icon." + (fi.suffix().isEmpty() ? "png" : fi.suffix());
                diskEntries.push_back({iconEntry, absIcon});
            }
        }
        if (!profile.coverImagePath.isEmpty()) {
            const QString absCov = m_paths->resolveManagedPath(profile.coverImagePath);
            const QFileInfo fi(absCov);
            if (fi.exists() && fi.isFile() && !fi.isSymLink()) {
                coverEntry = "media/cover." + (fi.suffix().isEmpty() ? "png" : fi.suffix());
                diskEntries.push_back({coverEntry, absCov});
            }
        }
    }

    QJsonObject profObj;
    profObj.insert("name", options.packName.trimmed().isEmpty() ? profile.name : options.packName.trimmed());
    profObj.insert("version", options.packVersion.trimmed().isEmpty() ? "1.0.0" : options.packVersion.trimmed());
    profObj.insert("description", options.summary.trimmed().isEmpty() ? profile.description : options.summary.trimmed());
    profObj.insert("mcVersion", profile.mcVersion);
    profObj.insert("loader", loaderName(profile.loader));
    profObj.insert("loaderVersion", profile.loaderVersion);
    profObj.insert("iconKey", profile.iconKey);
    profObj.insert("coverKey", profile.coverKey);
    if (!iconEntry.isEmpty()) profObj.insert("iconArchiveEntry", iconEntry);
    if (!coverEntry.isEmpty()) profObj.insert("coverArchiveEntry", coverEntry);

    QJsonObject root;
    root.insert("format", "hikoLauncher.profile");
    root.insert("formatVersion", 1);
    root.insert("exportedBy", "hikoLauncher/0.5.4");
    root.insert("exportedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    root.insert("profile", profObj);
    root.insert("includedWorlds", includedWorldsJson);
    root.insert("files", filesJson);

    const QVector<QPair<QString, QByteArray>> memEntries = {
        {"hikoprofile.json", QJsonDocument(root).toJson(QJsonDocument::Indented)}
    };

    QString zipErr;
    if (!ContentArchiveReader::createZipFromEntries(options.destinationPath, memEntries, diskEntries, &zipErr)) {
        res.errorMessage = zipErr;
        return res;
    }
    res.ok = true;
    return res;
}

ProfileExportResult ModpackService::exportProfileMrpack(const GameProfile& profile,
                                                        const ProfileExportOptions& options) const {
    ProfileExportResult res;
    res.outputPath = options.destinationPath;

    const QString gameDir = profile.gameDir.isEmpty() ? m_paths->profileGameDir(profile.id) : profile.gameDir;
    const auto snap = m_contentService ? m_contentService->snapshot(profile.id) : ProfileContentSnapshot{};

    QJsonObject deps;
    deps.insert("minecraft", profile.mcVersion);
    if (profile.loader == LoaderType::Fabric && !profile.loaderVersion.isEmpty()) {
        deps.insert("fabric-loader", profile.loaderVersion);
    } else if (profile.loader == LoaderType::Forge && !profile.loaderVersion.isEmpty()) {
        deps.insert("forge", profile.loaderVersion);
    } else if (profile.loader == LoaderType::NeoForge && !profile.loaderVersion.isEmpty()) {
        deps.insert("neoforge", profile.loaderVersion);
    }

    QJsonArray filesArr;
    QVector<QPair<QString, QString>> overrideDiskEntries;
    QSet<QString> seenRel;

    auto handleItem = [&](const InstalledContentItem& it) {
        if (it.isDirectory || !QFileInfo::exists(it.absolutePath) || QFileInfo(it.absolutePath).isSymLink()) return;
        if (isSensitiveOrExcludedForExport(it.relativePath) || seenRel.contains(it.relativePath)) return;
        seenRel.insert(it.relativePath);

        const QUrl srcUrl(it.sourceUrl.trimmed());
        const bool hasModrinthCdnUrl = (it.providerId == "modrinth")
                                       && srcUrl.isValid()
                                       && srcUrl.scheme().compare("https", Qt::CaseInsensitive) == 0
                                       && srcUrl.host().endsWith("modrinth.com", Qt::CaseInsensitive)
                                       && srcUrl.path().contains("/data/");

        if (hasModrinthCdnUrl) {
            const QString sha1 = it.sha1.isEmpty() ? DownloadManager::computeFileSha1(it.absolutePath) : it.sha1;
            const QString sha512 = it.sha512.isEmpty() ? DownloadManager::computeFileSha512(it.absolutePath) : it.sha512;
            QString targetPath = it.relativePath;
            const bool isDisabled = targetPath.endsWith(".disabled", Qt::CaseInsensitive);
            if (isDisabled) targetPath.chop(QStringLiteral(".disabled").size());

            QJsonObject env;
            env.insert("client", isDisabled ? "optional" : "required");
            env.insert("server", (it.side == ModSide::Client) ? "unsupported" : (isDisabled ? "optional" : "required"));

            QJsonObject hashes;
            hashes.insert("sha1", sha1);
            hashes.insert("sha512", sha512);

            QJsonObject fo;
            fo.insert("path", targetPath);
            fo.insert("hashes", hashes);
            fo.insert("env", env);
            fo.insert("downloads", QJsonArray{it.sourceUrl.trimmed()});
            fo.insert("fileSize", QFileInfo(it.absolutePath).size());
            filesArr.append(fo);
            ++res.manifestReferencedCount;
        } else if (options.includeUnattributedInOverrides) {
            overrideDiskEntries.push_back({"overrides/" + it.relativePath, it.absolutePath});
            ++res.embeddedFilesCount;
            res.warnings << QString("Included '%1' inside overrides/ because it lacks a Modrinth CDN reference (ensure you have redistribution rights).")
                                .arg(it.relativePath);
        } else {
            ++res.skippedUnexportableCount;
            res.skippedItems << QString("%1 (not attributed to a redistributable Modrinth CDN URL; use hikoLauncher Native export for local-only transfer)")
                                    .arg(it.relativePath);
        }
    };

    if (options.includeMods) for (const auto& m : snap.mods) handleItem(m);
    if (options.includeResourcePacks) for (const auto& rp : snap.resourcePacks) handleItem(rp);
    if (options.includeShaderPacks) for (const auto& sp : snap.shaderPacks) handleItem(sp);

    if (options.includeConfigs && QDir(gameDir).exists()) {
        const QString cfgDir = gameDir + "/config";
        if (QDir(cfgDir).exists()) {
            QDirIterator it(cfgDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString fp = it.next();
                const QFileInfo fi(fp);
                if (fi.isSymLink()) continue;
                const QString rel = QDir(gameDir).relativeFilePath(fp);
                if (isSensitiveOrExcludedForExport(rel) || seenRel.contains(rel)) continue;
                seenRel.insert(rel);
                overrideDiskEntries.push_back({"overrides/" + rel, fp});
                ++res.embeddedFilesCount;
            }
        }
        for (const char* singleCfgRaw : {"options.txt", "optionsshaders.txt"}) {
            const QString singleCfg = QString::fromLatin1(singleCfgRaw);
            const QString fp = gameDir + "/" + singleCfg;
            const QFileInfo fi(fp);
            if (fi.exists() && fi.isFile() && !fi.isSymLink() && !seenRel.contains(singleCfg)) {
                seenRel.insert(singleCfg);
                overrideDiskEntries.push_back({"overrides/" + singleCfg, fp});
                ++res.embeddedFilesCount;
            }
        }
    }

    if (options.includeWorlds) {
        res.warnings << "Worlds are not exported in Modrinth .mrpack format by default; use hikoLauncher Native Profile export to transfer saves.";
    }

    QJsonObject idx;
    idx.insert("formatVersion", 1);
    idx.insert("game", "minecraft");
    idx.insert("versionId", options.packVersion.trimmed().isEmpty() ? "1.0.0" : options.packVersion.trimmed());
    idx.insert("name", options.packName.trimmed().isEmpty() ? profile.name : options.packName.trimmed());
    if (!options.summary.trimmed().isEmpty()) idx.insert("summary", options.summary.trimmed());
    idx.insert("files", filesArr);
    idx.insert("dependencies", deps);

    const QVector<QPair<QString, QByteArray>> memEntries = {
        {"modrinth.index.json", QJsonDocument(idx).toJson(QJsonDocument::Indented)}
    };

    QString zipErr;
    if (!ContentArchiveReader::createZipFromEntries(options.destinationPath, memEntries, overrideDiskEntries, &zipErr)) {
        res.errorMessage = zipErr;
        return res;
    }
    res.ok = true;
    return res;
}

} // namespace hiko
