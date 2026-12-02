#include "ContentInstallService.h"
#include "ContentArchiveReader.h"
#include "ContentMetadataParser.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlQuery>
#include <QUuid>

namespace hiko {

namespace {

QString sanitizeSafeFileName(const QString& rawName) {
    QString name = QFileInfo(rawName.trimmed()).fileName();
    name.replace('/', '_');
    name.replace('\\', '_');
    name.remove('\0');
    if (name.isEmpty() || name == "." || name == "..") return {};
    return name;
}

} // namespace

ContentInstallService::ContentInstallService(Database* db,
                                             const DataPaths* paths,
                                             ProfileRepository* profileRepo,
                                             InstalledContentService* contentService,
                                             QObject* parent)
    : QObject(parent),
      m_db(db),
      m_paths(paths),
      m_profileRepo(profileRepo),
      m_contentService(contentService),
      m_downloader(this) {
    m_downloader.setMaxConcurrent(2);

    connect(&m_downloader, &DownloadManager::logMessage, this, &ContentInstallService::logMessage);
    connect(&m_downloader, &DownloadManager::progressUpdated, this, [this](const DownloadBatchProgress& prog) {
        if (!m_active) return;
        emit installProgress(m_activePreview.selectedFile.fileName, prog);
    });
    connect(&m_downloader, &DownloadManager::batchFinished, this, &ContentInstallService::finalizeStagedDownload);
}

ContentInstallPreview ContentInstallService::buildInstallPreview(const QString& profileId,
                                                                 const RemoteProjectSummary& project,
                                                                 const RemoteVersionInfo& version,
                                                                 const QString& worldFolder,
                                                                 const RemoteVersionFile* explicitFile) const {
    ContentInstallPreview prev;
    prev.profileId = profileId;
    prev.worldFolder = worldFolder;
    prev.project = project;
    prev.version = version;

    const RemoteVersionFile* filePtr = explicitFile ? explicitFile : version.primaryFile();
    if (filePtr) prev.selectedFile = *filePtr;
    prev.directDownloadAllowed = version.allowsDirectDownload && !prev.selectedFile.downloadUrl.trimmed().isEmpty();

    const auto* prof = m_profileRepo ? m_profileRepo->findById(profileId) : nullptr;
    if (!prof) {
        prev.warnings << "Destination profile not found.";
        return prev;
    }

    if (m_contentService && m_contentService->isProfileLockedForModification(profileId)) {
        prev.profileRunning = true;
        prev.warnings << "Destination profile is currently running Minecraft. Close the game before installing.";
    }

    if (project.contentType == ContentType::Modpack) {
        prev.warnings << "Ready-made modpack installation is planned for Milestone 3.2. Downloading an .mrpack archive does not install a modpack.";
        return prev;
    }

    if (!prev.directDownloadAllowed) {
        prev.warnings << "This provider/project restricts direct third-party downloads. Open the official project page to download manually.";
    }

    bool supportedLocal = false;
    const LocalContentType localType = toLocalContentType(project.contentType, &supportedLocal);
    if (!supportedLocal) {
        prev.warnings << QString("Content type '%1' cannot be installed directly into a client profile.").arg(contentTypeName(project.contentType));
        return prev;
    }

    // Check MC version & loader compatibility conservatively
    if (version.mcVersions.isEmpty() && version.loaders.isEmpty()) {
        prev.compatibilityUnknown = true;
        prev.warnings << "Upstream source did not declare structured Minecraft version or loader metadata (Unknown Compatibility). File will be inspected locally before installation.";
    } else {
        if (!version.mcVersions.isEmpty() && !version.mcVersions.contains(prof->mcVersion, Qt::CaseInsensitive)) {
            prev.matchesProfileMcVersion = false;
            prev.warnings << QString("Selected release targets Minecraft %1, whereas profile '%2' uses Minecraft %3.")
                                 .arg(version.mcVersions.join(", "), prof->name, prof->mcVersion);
        }
        if (localType == LocalContentType::Mod) {
            const QString profLoader = loaderName(prof->loader);
            if (prof->loader == LoaderType::Vanilla) {
                prev.matchesProfileLoader = false;
                prev.warnings << QString("Profile '%1' uses Vanilla %2 and does not load mods.").arg(prof->name, prof->mcVersion);
            } else if (!version.loaders.isEmpty() && !version.loaders.contains(profLoader, Qt::CaseInsensitive)) {
                prev.matchesProfileLoader = false;
                prev.warnings << QString("Selected release targets %1, whereas profile '%2' uses %3.")
                                     .arg(version.loaders.join("/"), prof->name, profLoader);
            }
        }
    }

    // Resolve destination directory & check filename collision
    if (m_contentService) {
        prev.targetDirectory = m_contentService->contentDirectoryPath(profileId, localType, worldFolder);
        if (localType == LocalContentType::DataPack && prev.targetDirectory.isEmpty()) {
            prev.warnings << "Data packs are scoped per world. Select a destination world in this profile before installing.";
        }
        const QString safeName = sanitizeSafeFileName(prev.selectedFile.fileName);
        if (!prev.targetDirectory.isEmpty() && !safeName.isEmpty()) {
            prev.targetFilePath = prev.targetDirectory + "/" + safeName;
            if (QFileInfo::exists(prev.targetFilePath)) {
                prev.filenameCollision = true;
                prev.warnings << QString("File '%1' already exists in destination directory.").arg(safeName);
            }
        }
    }

    // Inspect declared dependencies against currently installed content (§18)
    const ProfileContentSnapshot snap = m_contentService ? m_contentService->snapshot(profileId) : ProfileContentSnapshot{};
    for (const auto& dep : version.dependencies) {
        DependencyCheckItem item;
        item.dep = dep;

        if (dep.type == RemoteDependencyType::Embedded) {
            item.state = DependencyCheckState::Embedded;
            item.explanation = "Bundled inside this file.";
            prev.dependencyChecks.push_back(item);
            continue;
        }

        // Check whether an enabled installed mod already has this provider projectId or matching modId
        bool foundEnabled = false;
        bool foundDisabled = false;
        for (const auto& m : snap.mods) {
            const bool matchByProj = (!dep.projectId.isEmpty() &&
                                      m.providerId == providerIdKey(dep.providerId) &&
                                      m.projectId == dep.projectId);
            const bool matchById = (!dep.projectId.isEmpty() &&
                                    m.modId.compare(dep.projectId, Qt::CaseInsensitive) == 0);
            if (matchByProj || matchById) {
                if (m.enabled) foundEnabled = true;
                else foundDisabled = true;
            }
        }

        if (dep.type == RemoteDependencyType::Incompatible) {
            if (foundEnabled) {
                item.state = DependencyCheckState::IncompatiblePresent;
                item.explanation = "Declared incompatible project is currently installed and enabled.";
            } else {
                item.state = DependencyCheckState::Satisfied;
                item.explanation = "Incompatible project is not enabled.";
            }
        } else if (dep.type == RemoteDependencyType::Required) {
            if (foundEnabled) {
                item.state = DependencyCheckState::Satisfied;
                item.explanation = "Already installed and enabled in this profile.";
            } else if (foundDisabled) {
                item.state = DependencyCheckState::MissingRequired;
                item.explanation = "Installed in this profile, but currently disabled.";
            } else {
                item.state = DependencyCheckState::MissingRequired;
                item.explanation = "Required dependency not detected in this profile (install manually; automatic dependency solver planned for Milestone 3.1).";
            }
        } else {
            if (foundEnabled) {
                item.state = DependencyCheckState::Satisfied;
                item.explanation = "Optional dependency is installed.";
            } else {
                item.state = DependencyCheckState::MissingOptional;
                item.explanation = "Optional dependency (not installed).";
            }
        }
        prev.dependencyChecks.push_back(item);
    }

    return prev;
}

bool ContentInstallService::startInstall(const ContentInstallPreview& preview,
                                         bool replaceExisting,
                                         bool offlineMode,
                                         const QList<QPair<QByteArray, QByteArray>>& extraHeaders,
                                         QString* immediateErrorOut) {
    if (m_active) {
        if (immediateErrorOut) *immediateErrorOut = "Another content installation is already in progress.";
        return false;
    }
    if (offlineMode) {
        if (immediateErrorOut) *immediateErrorOut = "Offline mode is enabled. Disable offline mode to download new content.";
        return false;
    }
    if (preview.project.contentType == ContentType::Modpack) {
        if (immediateErrorOut) *immediateErrorOut = "Modpack installation is deferred to Milestone 3.2.";
        return false;
    }
    if (preview.profileRunning || (m_contentService && m_contentService->isProfileLockedForModification(preview.profileId))) {
        if (immediateErrorOut) *immediateErrorOut = "Cannot install content while this profile is currently running Minecraft.";
        return false;
    }
    if (!preview.directDownloadAllowed || preview.selectedFile.downloadUrl.trimmed().isEmpty()) {
        if (immediateErrorOut) *immediateErrorOut = "Direct download is not available for this release. Use the official project page.";
        return false;
    }
    const QUrl dlUrl(preview.selectedFile.downloadUrl.trimmed());
    if (!dlUrl.isValid() || dlUrl.scheme().compare("https", Qt::CaseInsensitive) != 0) {
        if (immediateErrorOut) *immediateErrorOut = "Refused download URL: only HTTPS URLs are permitted.";
        return false;
    }

    const QString safeName = sanitizeSafeFileName(preview.selectedFile.fileName);
    if (safeName.isEmpty() || !DataPaths::isSafeSingleFileName(safeName)) {
        if (immediateErrorOut) *immediateErrorOut = "Unsafe or empty target filename rejected.";
        return false;
    }
    if (preview.targetDirectory.isEmpty()) {
        if (immediateErrorOut) *immediateErrorOut = "Destination directory is not valid (select a world for data packs).";
        return false;
    }
    const QString targetPath = preview.targetDirectory + "/" + safeName;
    if (QFileInfo::exists(targetPath) && !replaceExisting) {
        if (immediateErrorOut) {
            *immediateErrorOut = QString("File '%1' already exists in destination. Confirm replacement before overwriting.").arg(safeName);
        }
        return false;
    }

    if (!m_paths || !QDir().mkpath(m_paths->contentStagingDir())) {
        if (immediateErrorOut) *immediateErrorOut = "Unable to prepare temporary download staging directory.";
        return false;
    }

    const QString stageToken = QUuid::createUuid().toString(QUuid::Id128).left(12);
    m_activeStagePath = m_paths->contentStagingDir() + "/" + stageToken + "_" + safeName;
    m_activePreview = preview;
    m_activePreview.targetFilePath = targetPath;
    m_activeReplaceExisting = replaceExisting;
    m_active = true;

    DownloadRequest req;
    req.url = preview.selectedFile.downloadUrl.trimmed();
    req.destPath = m_activeStagePath;
    req.expectedSha1 = preview.selectedFile.sha1;
    req.expectedSha512 = preview.selectedFile.sha512;
    req.expectedSize = preview.selectedFile.sizeBytes;
    req.label = QString("%1 (%2)").arg(preview.project.name, safeName);
    req.maxRetries = 2;
    req.customHeaders = extraHeaders;

    emit logMessage(LogSeverity::Info, "ContentInstall",
                    QString("Downloading '%1' (%2) from %3 into staging...")
                        .arg(preview.project.name, safeName, providerDisplayName(preview.project.providerId)));

    m_downloader.startBatch({req}, offlineMode);
    return true;
}

void ContentInstallService::cancelInstall() {
    if (!m_active) return;
    m_downloader.cancel();
}

void ContentInstallService::finalizeStagedDownload(const DownloadBatchResult& dlRes) {
    if (!m_active) return;
    m_active = false;

    const auto prev = m_activePreview;
    const QString stagePath = m_activeStagePath;
    m_activeStagePath.clear();

    ContentInstallResult res;
    res.profileId = prev.profileId;
    res.localType = toLocalContentType(prev.project.contentType);
    res.fileName = sanitizeSafeFileName(prev.selectedFile.fileName);
    res.providerId = prev.project.providerId;
    res.projectId = prev.project.projectId;
    res.versionId = prev.version.versionId;

    auto cleanupStage = [&]() {
        if (!stagePath.isEmpty() && QFileInfo::exists(stagePath)) {
            QFile::remove(stagePath);
        }
    };

    if (dlRes.cancelled) {
        cleanupStage();
        res.cancelled = true;
        res.errorMessage = "Installation cancelled by user.";
        emit logMessage(LogSeverity::Info, "ContentInstall", "Cancelled download of " + res.fileName);
        emit installFinished(res);
        return;
    }

    if (!dlRes.ok || !QFileInfo::exists(stagePath)) {
        cleanupStage();
        res.errorMessage = dlRes.errors.isEmpty() ? "Download failed." : dlRes.errors.join("\n");
        emit logMessage(LogSeverity::Error, "ContentInstall", "Download failed: " + res.errorMessage);
        emit installFinished(res);
        return;
    }

    // Re-check running-profile lock right before publishing to disk
    QString lockErr;
    if (m_contentService && m_contentService->isProfileLockedForModification(prev.profileId, &lockErr)) {
        cleanupStage();
        res.errorMessage = lockErr;
        emit installFinished(res);
        return;
    }

    // Safe local archive/file inspection BEFORE publishing (never executes code!)
    if (res.fileName.endsWith(".jar", Qt::CaseInsensitive) || res.fileName.endsWith(".zip", Qt::CaseInsensitive)) {
        QString zipErr;
        if (!ContentArchiveReader::isValidZipFile(stagePath, &zipErr)) {
            cleanupStage();
            res.errorMessage = "Downloaded archive failed integrity validation: " + zipErr;
            emit logMessage(LogSeverity::Error, "ContentInstall", res.errorMessage);
            emit installFinished(res);
            return;
        }
    }

    // Compute real SHA-1 & SHA-512 of the validated staged file
    const QString actualSha1 = DownloadManager::computeFileSha1(stagePath);
    const QString actualSha512 = DownloadManager::computeFileSha512(stagePath);

    // Ensure destination directory exists and verify strict containment
    if (!QDir().mkpath(prev.targetDirectory)) {
        cleanupStage();
        res.errorMessage = "Unable to create destination directory: " + prev.targetDirectory;
        emit installFinished(res);
        return;
    }
    const QString finalPath = prev.targetDirectory + "/" + res.fileName;
    if (!DataPaths::isPathStrictlyInside(prev.targetDirectory, finalPath)) {
        cleanupStage();
        res.errorMessage = "Refused publishing file outside destination profile directory.";
        emit installFinished(res);
        return;
    }

    if (QFileInfo::exists(finalPath)) {
        if (!m_activeReplaceExisting) {
            cleanupStage();
            res.errorMessage = QString("File '%1' already exists in destination.").arg(res.fileName);
            emit installFinished(res);
            return;
        }
        if (!QFile::remove(finalPath)) {
            cleanupStage();
            res.errorMessage = QString("Unable to replace existing file '%1'.").arg(res.fileName);
            emit installFinished(res);
            return;
        }
    }

    // Atomic publish from staging -> destination
    if (!QFile::rename(stagePath, finalPath)) {
        if (!QFile::copy(stagePath, finalPath)) {
            cleanupStage();
            res.errorMessage = "Failed to publish downloaded file to destination.";
            emit installFinished(res);
            return;
        }
        cleanupStage();
    }

    // Refresh InstalledContentService first so the file exists in SQLite cache, then write provider attribution!
    const auto* prof = m_profileRepo ? m_profileRepo->findById(prev.profileId) : nullptr;
    const QString gameDir = prof ? prof->gameDir : QString();
    const QString relPath = gameDir.isEmpty() ? res.fileName : QDir(gameDir).relativeFilePath(finalPath);

    if (m_contentService) {
        m_contentService->refreshProfileSync(prev.profileId, false);
    }

    const QString dlUrl = prev.selectedFile.downloadUrl.trimmed();
    const QString sourceUrl = (prev.project.providerId == ProviderId::Modrinth && dlUrl.contains("cdn.modrinth.com/data/", Qt::CaseInsensitive))
        ? dlUrl
        : (!prev.project.websiteUrl.isEmpty() ? prev.project.websiteUrl : dlUrl);
    recordProviderAttribution(prev.profileId, res.localType, relPath,
                              prev.project.providerId, prev.project.projectId, prev.version.versionId,
                              sourceUrl, actualSha1, actualSha512);

    if (m_contentService) {
        m_contentService->refreshProfileSync(prev.profileId, false);
    }

    res.ok = true;
    res.installedRelativePath = relPath;
    res.installedAbsolutePath = finalPath;

    if (res.localType == LocalContentType::ResourcePack) {
        res.postInstallNotes << "Installed to resourcepacks/. Activate and order it inside Minecraft's Resource Packs menu.";
    } else if (res.localType == LocalContentType::ShaderPack) {
        res.postInstallNotes << "Installed to shaderpacks/. Requires Iris or Oculus and selection in Minecraft's Video Settings.";
    } else if (res.localType == LocalContentType::DataPack) {
        res.postInstallNotes << QString("Installed to saves/%1/datapacks/. level.dat was not modified.").arg(prev.worldFolder);
    }
    if (prev.hasMissingRequiredDependencies()) {
        res.postInstallNotes << "Warning: One or more required dependencies were not detected in this profile. Install them before launching.";
    }

    emit logMessage(LogSeverity::Info, "ContentInstall",
                    QString("Installed '%1' (%2) from %3 into profile [%4].")
                        .arg(prev.project.name, res.fileName, providerDisplayName(prev.project.providerId), prev.profileId.left(8)));
    emit installFinished(res);
}

bool ContentInstallService::recordProviderAttribution(const QString& profileId,
                                                      LocalContentType type,
                                                      const QString& relativePath,
                                                      ProviderId providerId,
                                                      const QString& projectId,
                                                      const QString& versionId,
                                                      const QString& sourceUrl,
                                                      const QString& sha1,
                                                      const QString& sha512) {
    if (!m_db || !m_db->isOpen() || profileId.isEmpty() || relativePath.isEmpty()) return false;
    auto nonNull = [](const QString& s) -> QString { return s.isNull() ? QStringLiteral("") : s; };
    QSqlQuery q(m_db->connection());
    q.prepare("UPDATE content_metadata_cache SET "
              "provider_id = ?, project_id = ?, version_id = ?, source_url = ?, "
              "sha1 = CASE WHEN length(?) > 0 THEN ? ELSE sha1 END, "
              "sha512 = CASE WHEN length(?) > 0 THEN ? ELSE sha512 END, "
              "updated_at = ? "
              "WHERE profile_id = ? AND content_type = ? AND relative_path = ?");
    q.addBindValue(nonNull(providerIdKey(providerId)));
    q.addBindValue(nonNull(projectId));
    q.addBindValue(nonNull(versionId));
    q.addBindValue(nonNull(sourceUrl));
    q.addBindValue(nonNull(sha1));
    q.addBindValue(nonNull(sha1));
    q.addBindValue(nonNull(sha512));
    q.addBindValue(nonNull(sha512));
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    q.addBindValue(nonNull(profileId));
    q.addBindValue(static_cast<int>(type));
    q.addBindValue(nonNull(relativePath));
    return q.exec() && q.numRowsAffected() > 0;
}

} // namespace hiko
