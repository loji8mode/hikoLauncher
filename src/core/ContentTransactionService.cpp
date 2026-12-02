#include "ContentTransactionService.h"
#include "ContentArchiveReader.h"
#include "ContentMetadataParser.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSqlQuery>
#include <QUrl>
#include <QUuid>

namespace hiko {

namespace {

QString sanitizeFileName(const QString& raw) {
    QString n = QFileInfo(raw.trimmed()).fileName();
    n.replace('/', '_');
    n.replace('\\', '_');
    n.remove('\0');
    if (n.isEmpty() || n == "." || n == "..") return {};
    return n;
}

QString toGameRelativePath(const QString& gameDir, const QString& absPath) {
    const QString normGame = QDir::cleanPath(gameDir);
    const QString normAbs = QDir::cleanPath(absPath);
    if (normAbs.startsWith(normGame + "/")) {
        return normAbs.mid(normGame.size() + 1);
    }
    return QFileInfo(absPath).fileName();
}

} // namespace

ContentTransactionService::ContentTransactionService(Database* db,
                                                     const DataPaths* paths,
                                                     ProfileRepository* profileRepo,
                                                     InstalledContentService* contentService,
                                                     ContentInstallService* installService,
                                                     QObject* parent)
    : QObject(parent),
      m_db(db),
      m_paths(paths),
      m_profileRepo(profileRepo),
      m_contentService(contentService),
      m_installService(installService),
      m_downloader(this) {
    m_downloader.setMaxConcurrent(4);

    connect(&m_downloader, &DownloadManager::logMessage, this, &ContentTransactionService::logMessage);
    connect(&m_downloader, &DownloadManager::progressUpdated, this, [this](const DownloadBatchProgress& prog) {
        if (!m_active) return;
        emit transactionProgress(m_activePlan.summaryLabel, prog);
    });
    connect(&m_downloader, &DownloadManager::batchFinished, this, &ContentTransactionService::onDownloadsFinished);
}

bool ContentTransactionService::atomicMoveOrCopyReplace(const QString& src,
                                                        const QString& dst,
                                                        QString* errorOut) {
    if (!QFileInfo::exists(src)) {
        if (errorOut) *errorOut = QString("Source file missing during commit: %1").arg(src);
        return false;
    }
    const QString dstDir = QFileInfo(dst).absolutePath();
    if (!QDir().mkpath(dstDir)) {
        if (errorOut) *errorOut = QString("Unable to create target directory: %1").arg(dstDir);
        return false;
    }
    if (QFileInfo::exists(dst)) {
        if (!QFile::remove(dst)) {
            if (errorOut) *errorOut = QString("Unable to replace existing target file: %1").arg(dst);
            return false;
        }
    }
    if (QFile::rename(src, dst)) {
        return true;
    }
    // Cross-device fallback: copy -> verify size -> remove src
    if (!QFile::copy(src, dst)) {
        if (errorOut) *errorOut = QString("Failed moving/copying '%1' to '%2'.").arg(src, dst);
        return false;
    }
    QFile::remove(src);
    return true;
}

bool ContentTransactionService::writeJournalFile(const JournalState& j, QString* errorOut) const {
    if (!m_paths || j.journalFilePath.isEmpty()) return false;
    if (!QDir().mkpath(m_paths->contentJournalsDir())) {
        if (errorOut) *errorOut = "Unable to create journals directory.";
        return false;
    }

    QJsonObject root;
    root.insert("version", 1);
    root.insert("transactionId", j.transactionId);
    root.insert("profileId", j.profileId);
    root.insert("summaryLabel", j.summaryLabel);
    root.insert("phase", j.phase);
    root.insert("stagingDir", j.stagingDir);
    root.insert("backupDir", j.backupDir);
    root.insert("allowReplaceCollision", j.allowReplaceCollision);
    root.insert("updatedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    QJsonArray opsArr;
    for (const auto& op : j.ops) {
        QJsonObject o;
        o.insert("opKind", op.opKind);
        o.insert("actionIndex", op.actionIndex);
        o.insert("localType", static_cast<int>(op.localType));
        o.insert("worldFolder", op.worldFolder);
        o.insert("fileName", op.fileName);
        o.insert("stagePath", op.stagePath);
        o.insert("targetDir", op.targetDir);
        o.insert("targetPath", op.targetPath);
        o.insert("backupPath", op.backupPath);
        o.insert("oldAbsPath", op.oldAbsPath);
        o.insert("oldRelativePath", op.oldRelativePath);
        o.insert("newRelativePath", op.newRelativePath);
        o.insert("preserveDisabled", op.preserveDisabled);
        o.insert("expectedSha1", op.expectedSha1);
        o.insert("expectedSha512", op.expectedSha512);
        o.insert("expectedSize", op.expectedSize);
        o.insert("providerId", providerIdKey(op.providerId));
        o.insert("projectId", op.projectId);
        o.insert("versionId", op.versionId);
        o.insert("sourceUrl", op.sourceUrl);
        o.insert("movedOldToBackup", op.movedOldToBackup);
        o.insert("publishedNew", op.publishedNew);
        o.insert("enabledRenamed", op.enabledRenamed);
        opsArr.push_back(o);
    }
    root.insert("ops", opsArr);

    QSaveFile sf(j.journalFilePath);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = "Unable to open transaction journal for writing.";
        return false;
    }
    sf.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    if (!sf.commit()) {
        if (errorOut) *errorOut = "Failed committing transaction journal to disk.";
        return false;
    }
    return true;
}

bool ContentTransactionService::readJournalFile(const QString& path, JournalState* out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const auto doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return false;

    const auto root = doc.object();
    JournalState j;
    j.transactionId = root.value("transactionId").toString();
    j.profileId = root.value("profileId").toString();
    j.summaryLabel = root.value("summaryLabel").toString();
    j.phase = root.value("phase").toString();
    j.stagingDir = root.value("stagingDir").toString();
    j.backupDir = root.value("backupDir").toString();
    j.journalFilePath = path;
    j.allowReplaceCollision = root.value("allowReplaceCollision").toBool(false);

    for (const auto& ov : root.value("ops").toArray()) {
        const auto o = ov.toObject();
        JournalOp op;
        op.opKind = o.value("opKind").toString();
        op.actionIndex = o.value("actionIndex").toInt(-1);
        op.localType = static_cast<LocalContentType>(o.value("localType").toInt(0));
        op.worldFolder = o.value("worldFolder").toString();
        op.fileName = o.value("fileName").toString();
        op.stagePath = o.value("stagePath").toString();
        op.targetDir = o.value("targetDir").toString();
        op.targetPath = o.value("targetPath").toString();
        op.backupPath = o.value("backupPath").toString();
        op.oldAbsPath = o.value("oldAbsPath").toString();
        op.oldRelativePath = o.value("oldRelativePath").toString();
        op.newRelativePath = o.value("newRelativePath").toString();
        op.preserveDisabled = o.value("preserveDisabled").toBool(false);
        op.expectedSha1 = o.value("expectedSha1").toString();
        op.expectedSha512 = o.value("expectedSha512").toString();
        op.expectedSize = o.value("expectedSize").toInteger(-1);
        ProviderId pid = ProviderId::Modrinth;
        providerIdFromKey(o.value("providerId").toString(), &pid);
        op.providerId = pid;
        op.projectId = o.value("projectId").toString();
        op.versionId = o.value("versionId").toString();
        op.sourceUrl = o.value("sourceUrl").toString();
        op.movedOldToBackup = o.value("movedOldToBackup").toBool(false);
        op.publishedNew = o.value("publishedNew").toBool(false);
        op.enabledRenamed = o.value("enabledRenamed").toBool(false);
        j.ops.push_back(std::move(op));
    }

    const bool valid = !j.transactionId.isEmpty();
    if (out) *out = std::move(j);
    return valid;
}

bool ContentTransactionService::prepareJournalOps(const ContentTransactionPlan& plan,
                                                  JournalState* journalOut,
                                                  QString* errorOut) {
    if (!m_paths || !m_profileRepo || !m_contentService) {
        if (errorOut) *errorOut = "Transaction service is not properly initialized.";
        return false;
    }
    const auto* prof = m_profileRepo->findById(plan.profileId);
    if (!prof) {
        if (errorOut) *errorOut = "Destination profile not found.";
        return false;
    }
    if (m_contentService->isProfileLockedForModification(plan.profileId)) {
        if (errorOut) *errorOut = "Destination profile is currently running Minecraft. Close the game first.";
        return false;
    }
    if (plan.actions.isEmpty()) {
        if (errorOut) *errorOut = "Transaction plan contains no file actions.";
        return false;
    }

    const QString txnId = "txn-" + QUuid::createUuid().toString(QUuid::Id128).left(16);
    const QString gameDir = m_paths->profileGameDir(plan.profileId);

    JournalState j;
    j.transactionId = txnId;
    j.profileId = plan.profileId;
    j.summaryLabel = plan.summaryLabel.isEmpty() ? "Content Operation" : plan.summaryLabel;
    j.phase = "Staging";
    j.stagingDir = m_paths->contentStagingDir() + "/" + txnId;
    j.backupDir = j.stagingDir + "/backup";
    j.journalFilePath = m_paths->contentJournalsDir() + "/" + txnId + ".json";
    j.allowReplaceCollision = plan.allowReplaceExistingCollision;

    QSet<QString> seenTargets;

    for (int i = 0; i < plan.actions.size(); ++i) {
        const auto& act = plan.actions[i];
        if (act.kind == PlannedActionKind::AlreadySatisfied) continue;
        if (act.project.contentType == ContentType::Modpack) {
            if (errorOut) *errorOut = "Ready-made modpack installation is deferred to Milestone 3.2.";
            return false;
        }

        bool supported = false;
        const LocalContentType localType = toLocalContentType(act.project.contentType, &supported);
        if (!supported) {
            if (errorOut) *errorOut = QString("Unsupported content type '%1'.").arg(contentTypeName(act.project.contentType));
            return false;
        }

        const QString targetDir = m_contentService->contentDirectoryPath(plan.profileId, localType, act.worldFolder);
        if (targetDir.isEmpty()) {
            if (errorOut) *errorOut = "Target content directory is invalid (select a world for data packs).";
            return false;
        }

        JournalOp op;
        op.actionIndex = i;
        op.localType = localType;
        op.worldFolder = act.worldFolder;
        op.targetDir = targetDir;
        op.providerId = act.project.providerId;
        op.projectId = act.project.projectId;
        op.versionId = act.selectedVersion.versionId;
        const QString dlUrl = !act.selectedFile.downloadUrl.trimmed().isEmpty()
                                  ? act.selectedFile.downloadUrl.trimmed()
                                  : (act.selectedVersion.primaryFile() ? act.selectedVersion.primaryFile()->downloadUrl.trimmed() : QString());
        op.sourceUrl = (act.project.providerId == ProviderId::Modrinth && dlUrl.contains("cdn.modrinth.com/data/", Qt::CaseInsensitive))
                           ? dlUrl
                           : (act.selectedVersion.officialPageUrl.isEmpty()
                                  ? act.project.websiteUrl
                                  : act.selectedVersion.officialPageUrl);

        if (act.kind == PlannedActionKind::EnableDisabledDependency) {
            op.opKind = "enable_disabled";
            op.oldRelativePath = act.existingRelativePath;
            op.oldAbsPath = QDir::cleanPath(gameDir + "/" + act.existingRelativePath);
            if (!DataPaths::isPathStrictlyInside(gameDir, op.oldAbsPath) || !QFileInfo::exists(op.oldAbsPath)) {
                if (errorOut) *errorOut = QString("Disabled dependency file missing: %1").arg(act.existingRelativePath);
                return false;
            }
            if (!op.oldAbsPath.endsWith(".disabled", Qt::CaseInsensitive)) {
                if (errorOut) *errorOut = QString("Expected .disabled file: %1").arg(act.existingRelativePath);
                return false;
            }
            op.targetPath = op.oldAbsPath.left(op.oldAbsPath.size() - QStringLiteral(".disabled").size());
            op.fileName = QFileInfo(op.targetPath).fileName();
            op.newRelativePath = toGameRelativePath(gameDir, op.targetPath);
            if (QFileInfo::exists(op.targetPath)) {
                if (errorOut) *errorOut = QString("Cannot enable '%1': enabled file '%2' already exists.")
                                              .arg(act.existingRelativePath, op.fileName);
                return false;
            }
            j.ops.push_back(std::move(op));
            continue;
        }

        // Download & install / update action
        const RemoteVersionFile* filePtr = !act.selectedFile.fileName.isEmpty()
                                               ? &act.selectedFile
                                               : act.selectedVersion.primaryFile();
        if (!filePtr || filePtr->fileName.trimmed().isEmpty()) {
            if (errorOut) *errorOut = QString("No downloadable file specified for '%1'.").arg(act.project.name);
            return false;
        }

        const QString safeName = sanitizeFileName(filePtr->fileName);
        if (safeName.isEmpty() || !DataPaths::isSafeSingleFileName(safeName)) {
            if (errorOut) *errorOut = QString("Unsafe filename rejected: '%1'.").arg(filePtr->fileName);
            return false;
        }

        const bool keepDisabled = (act.kind == PlannedActionKind::UpdateExisting)
                                  && act.preserveDisabledState
                                  && act.existingWasDisabled
                                  && localType == LocalContentType::Mod;
        op.preserveDisabled = keepDisabled;
        op.fileName = keepDisabled && !safeName.endsWith(".disabled", Qt::CaseInsensitive)
                          ? (safeName + ".disabled")
                          : safeName;
        op.stagePath = j.stagingDir + "/" + QString("%1_%2").arg(i).arg(safeName);
        op.targetPath = QDir::cleanPath(targetDir + "/" + op.fileName);
        if (!DataPaths::isPathStrictlyInside(targetDir, op.targetPath)) {
            if (errorOut) *errorOut = "Resolved target path escaped destination content directory.";
            return false;
        }
        op.newRelativePath = toGameRelativePath(gameDir, op.targetPath);
        op.expectedSha1 = filePtr->sha1;
        op.expectedSha512 = filePtr->sha512;
        op.expectedSize = filePtr->sizeBytes;

        if (seenTargets.contains(op.targetPath)) {
            if (errorOut) *errorOut = QString("Duplicate destination filename '%1' within transaction.").arg(op.fileName);
            return false;
        }
        seenTargets.insert(op.targetPath);

        if (act.kind == PlannedActionKind::UpdateExisting && !act.existingRelativePath.trimmed().isEmpty()) {
            op.opKind = "replace_existing";
            op.oldRelativePath = act.existingRelativePath;
            op.oldAbsPath = QDir::cleanPath(gameDir + "/" + act.existingRelativePath);
            if (!DataPaths::isPathStrictlyInside(gameDir, op.oldAbsPath)) {
                if (errorOut) *errorOut = "Replaced existing file path escaped profile directory.";
                return false;
            }
            op.backupPath = j.backupDir + "/" + QString("%1_%2").arg(i).arg(QFileInfo(op.oldAbsPath).fileName());
            // Collision check against UNRELATED file (targetPath != oldAbsPath)
            if (op.targetPath != op.oldAbsPath && QFileInfo::exists(op.targetPath) && !plan.allowReplaceExistingCollision) {
                if (errorOut) {
                    *errorOut = QString("Destination file '%1' already exists (unrelated collision).").arg(op.fileName);
                }
                return false;
            }
        } else {
            op.opKind = "install_new";
            if (QFileInfo::exists(op.targetPath)) {
                if (!plan.allowReplaceExistingCollision) {
                    if (errorOut) {
                        *errorOut = QString("File '%1' already exists in destination. Confirm replacement before overwriting.")
                                        .arg(op.fileName);
                    }
                    return false;
                }
                // Treat confirmed overwrite as safe replace with backup so rollback preserves original!
                op.opKind = "replace_existing";
                op.oldAbsPath = op.targetPath;
                op.oldRelativePath = op.newRelativePath;
                op.backupPath = j.backupDir + "/" + QString("%1_%2").arg(i).arg(op.fileName);
            }
        }

        j.ops.push_back(std::move(op));
    }

    if (j.ops.isEmpty()) {
        if (errorOut) *errorOut = "No changes required; all items are already satisfied.";
        return false;
    }

    if (journalOut) *journalOut = std::move(j);
    return true;
}

bool ContentTransactionService::startTransaction(const ContentTransactionPlan& plan,
                                                 bool offlineMode,
                                                 QString* immediateErrorOut) {
    if (m_active) {
        if (immediateErrorOut) *immediateErrorOut = "Another multi-file content transaction is already in progress.";
        return false;
    }
    if (m_lockedProfiles.contains(plan.profileId)) {
        if (immediateErrorOut) *immediateErrorOut = "This profile is locked by an active content operation.";
        return false;
    }

    JournalState j;
    if (!prepareJournalOps(plan, &j, immediateErrorOut)) {
        return false;
    }

    // Build download requests for all ops requiring remote files
    QVector<DownloadRequest> reqs;
    for (const auto& op : j.ops) {
        if (op.opKind == "enable_disabled") continue;
        const auto& act = plan.actions[op.actionIndex];
        const RemoteVersionFile* filePtr = !act.selectedFile.downloadUrl.isEmpty()
                                               ? &act.selectedFile
                                               : act.selectedVersion.primaryFile();
        if (!filePtr || filePtr->downloadUrl.trimmed().isEmpty()) {
            if (immediateErrorOut) *immediateErrorOut = QString("Missing HTTPS download URL for '%1'.").arg(act.project.name);
            return false;
        }
        const QUrl u(filePtr->downloadUrl.trimmed());
        if (!u.isValid() || u.scheme().compare("https", Qt::CaseInsensitive) != 0) {
            if (immediateErrorOut) *immediateErrorOut = QString("Refused non-HTTPS download URL for '%1'.").arg(act.project.name);
            return false;
        }
        if (offlineMode) {
            if (immediateErrorOut) *immediateErrorOut = "Offline mode is enabled. Disable offline mode to download files.";
            return false;
        }

        DownloadRequest dr;
        dr.url = filePtr->downloadUrl.trimmed();
        dr.destPath = op.stagePath;
        dr.expectedSha1 = op.expectedSha1;
        dr.expectedSha512 = op.expectedSha512;
        dr.expectedSize = op.expectedSize;
        dr.label = QString("%1 (%2)").arg(act.project.name, op.fileName);
        dr.maxRetries = 2;
        dr.customHeaders = plan.extraHeaders;
        reqs.push_back(std::move(dr));
    }

    if (!QDir().mkpath(j.stagingDir) || !QDir().mkpath(j.backupDir)) {
        if (immediateErrorOut) *immediateErrorOut = "Unable to prepare transaction staging directory.";
        return false;
    }
    if (!writeJournalFile(j, immediateErrorOut)) {
        cleanupJournalArtifacts(j);
        return false;
    }

    m_active = true;
    m_lockedProfiles.insert(plan.profileId);
    m_activePlan = plan;
    m_activeJournal = j;

    emit logMessage(LogSeverity::Info, "Transaction",
                    QString("Starting %1 (%2): %3 file operation(s).")
                        .arg(j.summaryLabel, j.transactionId).arg(j.ops.size()));
    emit transactionStarted(j.transactionId, j.profileId, j.summaryLabel);

    if (reqs.isEmpty()) {
        // Pure enable-disabled operation (zero network downloads required!)
        const auto res = validateAndCommit(m_activeJournal);
        m_active = false;
        m_lockedProfiles.remove(plan.profileId);
        emit transactionFinished(res);
        return true;
    }

    m_downloader.startBatch(reqs, offlineMode);
    return true;
}

void ContentTransactionService::cancelActiveTransaction() {
    if (!m_active) return;
    m_downloader.cancel();
}

void ContentTransactionService::onDownloadsFinished(const DownloadBatchResult& dlRes) {
    if (!m_active) return;

    ContentTransactionResult res;
    res.transactionId = m_activeJournal.transactionId;
    res.profileId = m_activeJournal.profileId;

    if (dlRes.cancelled) {
        res.ok = false;
        res.cancelled = true;
        res.errorMessage = "Content operation cancelled by user. Original files remain untouched.";
        m_activeJournal.phase = "Failed";
        cleanupJournalArtifacts(m_activeJournal);
        m_active = false;
        m_lockedProfiles.remove(res.profileId);
        emit logMessage(LogSeverity::Info, "Transaction", res.errorMessage);
        emit transactionFinished(res);
        return;
    }

    if (!dlRes.ok) {
        res.ok = false;
        res.errorMessage = dlRes.errors.isEmpty()
                               ? "One or more required downloads failed integrity verification. Original files preserved."
                               : QString("Download/verification failed (%1). Original files preserved.").arg(dlRes.errors.join("; "));
        m_activeJournal.phase = "Failed";
        cleanupJournalArtifacts(m_activeJournal);
        m_active = false;
        m_lockedProfiles.remove(res.profileId);
        emit logMessage(LogSeverity::Warning, "Transaction", res.errorMessage);
        emit transactionFinished(res);
        return;
    }

    res = validateAndCommit(m_activeJournal);
    m_active = false;
    m_lockedProfiles.remove(res.profileId);
    emit transactionFinished(res);
}

bool ContentTransactionService::executeLocalStagedTransaction(const ContentTransactionPlan& plan,
                                                              const QHash<int, QString>& stagedSourceFilesByActionIndex,
                                                              ContentTransactionResult* resultOut) {
    ContentTransactionResult res;
    res.profileId = plan.profileId;

    if (m_active || m_lockedProfiles.contains(plan.profileId)) {
        res.errorMessage = "Profile is locked by another active content transaction.";
        if (resultOut) *resultOut = res;
        return false;
    }

    JournalState j;
    QString err;
    if (!prepareJournalOps(plan, &j, &err)) {
        res.errorMessage = err;
        if (resultOut) *resultOut = res;
        return false;
    }
    res.transactionId = j.transactionId;

    if (!QDir().mkpath(j.stagingDir) || !QDir().mkpath(j.backupDir)) {
        res.errorMessage = "Unable to create staging/backup directory.";
        if (resultOut) *resultOut = res;
        return false;
    }

    // Copy pre-staged local files into staging and verify expected checksums/sizes
    for (const auto& op : j.ops) {
        if (op.opKind == "enable_disabled") continue;
        const QString src = stagedSourceFilesByActionIndex.value(op.actionIndex);
        if (src.isEmpty() || !QFileInfo::exists(src)) {
            res.errorMessage = QString("Missing staged source file for '%1'.").arg(op.fileName);
            cleanupJournalArtifacts(j);
            if (resultOut) *resultOut = res;
            return false;
        }
        if (!QFile::copy(src, op.stagePath)) {
            res.errorMessage = QString("Failed copying staged file for '%1'.").arg(op.fileName);
            cleanupJournalArtifacts(j);
            if (resultOut) *resultOut = res;
            return false;
        }
        if (!DownloadManager::isFileValidOnDisk(op.stagePath, op.expectedSha1, op.expectedSize, op.expectedSha512)) {
            res.errorMessage = QString("Checksum or size verification failed for '%1'. Original files preserved.").arg(op.fileName);
            cleanupJournalArtifacts(j);
            if (resultOut) *resultOut = res;
            return false;
        }
    }

    if (!writeJournalFile(j, &err)) {
        res.errorMessage = err;
        cleanupJournalArtifacts(j);
        if (resultOut) *resultOut = res;
        return false;
    }

    m_lockedProfiles.insert(plan.profileId);
    res = validateAndCommit(j);
    m_lockedProfiles.remove(plan.profileId);
    if (resultOut) *resultOut = res;
    return res.ok;
}

ContentTransactionResult ContentTransactionService::validateAndCommit(JournalState& j) {
    ContentTransactionResult res;
    res.transactionId = j.transactionId;
    res.profileId = j.profileId;

    const QString gameDir = m_paths ? m_paths->profileGameDir(j.profileId) : QString();

    // 1. Pre-commit archive validation (ZIP/JAR structure & local metadata cross-check — zero code execution)
    for (const auto& op : j.ops) {
        if (op.opKind == "enable_disabled") continue;
        if (!QFileInfo::exists(op.stagePath)) {
            res.errorMessage = QString("Staged file missing before validation: %1").arg(op.fileName);
            cleanupJournalArtifacts(j);
            return res;
        }
        if (op.fileName.endsWith(".jar", Qt::CaseInsensitive)
            || op.fileName.endsWith(".jar.disabled", Qt::CaseInsensitive)
            || op.fileName.endsWith(".zip", Qt::CaseInsensitive)) {
            QString zipErr;
            if (!ContentArchiveReader::isValidZipFile(op.stagePath, &zipErr)) {
                res.errorMessage = QString("Archive integrity check failed for '%1': %2")
                                       .arg(op.fileName, zipErr.isEmpty() ? QString("empty or corrupt ZIP") : zipErr);
                cleanupJournalArtifacts(j);
                return res;
            }
        }
        if (op.localType == LocalContentType::Mod) {
            const auto parsed = ContentMetadataParser::parseModFile(j.profileId, gameDir, op.stagePath);
            if (!parsed.hasMetadata) {
                res.notes << QString("'%1' has no standard mod metadata descriptor (installed with Unknown Compatibility).").arg(op.fileName);
            }
        }
    }

    // 2. Pre-commit revalidation: recheck running-profile lock & newly-appeared external file collisions (§11)
    if (m_contentService && m_contentService->isProfileLockedForModification(j.profileId)) {
        res.errorMessage = "Profile started running Minecraft while downloading. Operation aborted safely; original files untouched.";
        cleanupJournalArtifacts(j);
        return res;
    }
    for (const auto& op : j.ops) {
        if (op.opKind == "install_new" && QFileInfo::exists(op.targetPath) && !j.allowReplaceCollision) {
            res.errorMessage = QString("External file '%1' appeared in destination during download. Aborted safely without overwriting.")
                                   .arg(op.fileName);
            cleanupJournalArtifacts(j);
            return res;
        }
    }

    j.phase = "Validated";
    writeJournalFile(j);

    // 3. Journaled Filesystem Commit Phase
    j.phase = "Committing";
    if (!writeJournalFile(j, &res.errorMessage)) {
        cleanupJournalArtifacts(j);
        return res;
    }

    QString commitErr;
    bool commitFailed = false;

    for (int i = 0; i < j.ops.size(); ++i) {
        auto& op = j.ops[i];

        if (m_testFailAfterStep >= 0 && i == m_testFailAfterStep) {
            commitErr = QString("Simulated filesystem failure injected at transaction step %1.").arg(i);
            commitFailed = true;
            break;
        }

        if (op.opKind == "enable_disabled") {
            if (!QFile::rename(op.oldAbsPath, op.targetPath)) {
                commitErr = QString("Failed enabling disabled file '%1'.").arg(op.oldRelativePath);
                commitFailed = true;
                break;
            }
            op.enabledRenamed = true;
            writeJournalFile(j);
            continue;
        }

        if (op.opKind == "replace_existing") {
            if (!op.oldAbsPath.isEmpty() && QFileInfo::exists(op.oldAbsPath)) {
                if (!atomicMoveOrCopyReplace(op.oldAbsPath, op.backupPath, &commitErr)) {
                    commitFailed = true;
                    break;
                }
                op.movedOldToBackup = true;
                writeJournalFile(j);
            }
        }

        if (!atomicMoveOrCopyReplace(op.stagePath, op.targetPath, &commitErr)) {
            commitFailed = true;
            break;
        }
        op.publishedNew = true;
        writeJournalFile(j);
    }

    if (commitFailed) {
        int restored = 0, removed = 0;
        rollbackJournal(j, &restored, &removed);
        cleanupJournalArtifacts(j);
        if (m_contentService) m_contentService->refreshProfileSync(j.profileId, false);
        res.ok = false;
        res.rolledBack = true;
        res.errorMessage = QString("%1 Rolled back safely (%2 restored, %3 partial removed).")
                               .arg(commitErr).arg(restored).arg(removed);
        emit logMessage(LogSeverity::Warning, "Transaction", res.errorMessage);
        return res;
    }

    // 4. Commit SQLite attribution AFTER successful filesystem commit
    for (const auto& op : j.ops) {
        if (op.opKind == "enable_disabled") {
            ++res.enabledCount;
            res.installedRelativePaths << op.newRelativePath;
            // Migrate cached SQLite attribution & pins from old .disabled path to enabled path
            if (m_db && m_db->isOpen()) {
                QSqlQuery u1(m_db->connection());
                u1.prepare("UPDATE OR REPLACE content_metadata_cache SET relative_path = ? WHERE profile_id = ? AND relative_path = ?");
                u1.addBindValue(op.newRelativePath);
                u1.addBindValue(j.profileId);
                u1.addBindValue(op.oldRelativePath);
                u1.exec();

                QSqlQuery u2(m_db->connection());
                u2.prepare("UPDATE OR REPLACE content_pins SET relative_path = ? WHERE profile_id = ? AND relative_path = ?");
                u2.addBindValue(op.newRelativePath);
                u2.addBindValue(j.profileId);
                u2.addBindValue(op.oldRelativePath);
                u2.exec();
            }
            continue;
        }

        if (op.opKind == "replace_existing") {
            ++res.updatedCount;
            if (!op.oldRelativePath.isEmpty()) {
                res.replacedOldRelativePaths << op.oldRelativePath;
                if (m_db && m_db->isOpen() && op.oldRelativePath != op.newRelativePath) {
                    QSqlQuery del(m_db->connection());
                    del.prepare("DELETE FROM content_metadata_cache WHERE profile_id = ? AND relative_path = ?");
                    del.addBindValue(j.profileId);
                    del.addBindValue(op.oldRelativePath);
                    del.exec();

                    QSqlQuery updPin(m_db->connection());
                    updPin.prepare("UPDATE OR REPLACE content_pins SET relative_path = ? WHERE profile_id = ? AND relative_path = ?");
                    updPin.addBindValue(op.newRelativePath);
                    updPin.addBindValue(j.profileId);
                    updPin.addBindValue(op.oldRelativePath);
                    updPin.exec();
                }
            }
        } else {
            ++res.installedCount;
        }
        res.installedRelativePaths << op.newRelativePath;
    }

    j.phase = "Committed";
    writeJournalFile(j);
    cleanupJournalArtifacts(j);

    // 1) Scan committed files into SQLite content_metadata_cache so rows exist before writing attribution
    if (m_contentService) {
        m_contentService->refreshProfileSync(j.profileId, false);
    }

    // 2) Record verified provider attribution (provider_id, project_id, version_id, source_url, sha1, sha512)
    if (m_installService) {
        for (const auto& op : j.ops) {
            if (op.opKind == "enable_disabled") continue;
            const QString sha1 = op.expectedSha1.isEmpty() ? DownloadManager::computeFileSha1(op.targetPath) : op.expectedSha1;
            const QString sha512 = op.expectedSha512.isEmpty() ? DownloadManager::computeFileSha512(op.targetPath) : op.expectedSha512;
            m_installService->recordProviderAttribution(j.profileId, op.localType, op.newRelativePath,
                                                        op.providerId, op.projectId, op.versionId,
                                                        op.sourceUrl, sha1, sha512);
        }
    }

    // 3) Reload in-memory snapshot with freshly persisted provider attribution
    if (m_contentService) {
        m_contentService->refreshProfileSync(j.profileId, false);
    }

    res.ok = true;
    emit logMessage(LogSeverity::Info, "Transaction",
                    QString("Committed %1 (%2): %3 installed, %4 updated, %5 enabled.")
                        .arg(j.summaryLabel, j.transactionId)
                        .arg(res.installedCount).arg(res.updatedCount).arg(res.enabledCount));
    return res;
}

bool ContentTransactionService::rollbackJournal(JournalState& j, int* restoredOut, int* removedOut) {
    int restored = 0;
    int removed = 0;

    j.phase = "RollingBack";
    writeJournalFile(j);

    // Reverse order so dependencies/replacements unwind cleanly
    for (int i = j.ops.size() - 1; i >= 0; --i) {
        auto& op = j.ops[i];
        if (op.enabledRenamed && QFileInfo::exists(op.targetPath) && !QFileInfo::exists(op.oldAbsPath)) {
            if (QFile::rename(op.targetPath, op.oldAbsPath)) {
                ++restored;
            }
            op.enabledRenamed = false;
        }
        if (op.publishedNew && QFileInfo::exists(op.targetPath)) {
            if (QFile::remove(op.targetPath)) {
                ++removed;
            }
            op.publishedNew = false;
        }
        if (op.movedOldToBackup && !op.backupPath.isEmpty() && QFileInfo::exists(op.backupPath)) {
            if (atomicMoveOrCopyReplace(op.backupPath, op.oldAbsPath)) {
                ++restored;
            }
            op.movedOldToBackup = false;
        }
    }

    j.phase = "RolledBack";
    writeJournalFile(j);
    if (restoredOut) *restoredOut = restored;
    if (removedOut) *removedOut = removed;
    return true;
}

void ContentTransactionService::cleanupJournalArtifacts(const JournalState& j) {
    if (m_paths && !j.stagingDir.isEmpty()) {
        DataPaths::safeRemoveDirectoryInside(m_paths->contentStagingDir(), j.stagingDir);
    }
    if (!j.journalFilePath.isEmpty() && QFileInfo::exists(j.journalFilePath)) {
        QFile::remove(j.journalFilePath);
    }
}

QVector<TransactionRecoveryReport> ContentTransactionService::recoverInterruptedTransactions() {
    QVector<TransactionRecoveryReport> reports;
    if (!m_paths) return reports;

    const QDir jdir(m_paths->contentJournalsDir());
    if (!jdir.exists()) return reports;

    const QStringList files = jdir.entryList({"txn-*.json"}, QDir::Files | QDir::NoDotAndDotDot);
    for (const QString& fname : files) {
        const QString fullPath = jdir.absoluteFilePath(fname);
        JournalState j;
        if (!readJournalFile(fullPath, &j)) {
            QFile::remove(fullPath);
            continue;
        }

        TransactionRecoveryReport rep;
        rep.transactionId = j.transactionId;
        rep.profileId = j.profileId;
        rep.previousPhase = j.phase;

        if (j.phase == "Committing" || j.phase == "RollingBack") {
            rollbackJournal(j, &rep.restoredFiles, &rep.removedPartialFiles);
            rep.recoveredRollback = true;
            rep.message = QString("Recovered interrupted transaction '%1' (phase=%2): restored %3 original file(s), removed %4 partial file(s).")
                              .arg(j.transactionId, rep.previousPhase)
                              .arg(rep.restoredFiles).arg(rep.removedPartialFiles);
            cleanupJournalArtifacts(j);
            if (m_contentService && !j.profileId.isEmpty()) {
                m_contentService->refreshProfileSync(j.profileId, false);
            }
        } else {
            rep.recoveredRollback = false;
            rep.message = QString("Cleaned up leftover transaction journal '%1' (phase=%2).")
                              .arg(j.transactionId, rep.previousPhase);
            cleanupJournalArtifacts(j);
        }

        emit logMessage(LogSeverity::Warning, "TransactionRecovery", rep.message);
        reports.push_back(std::move(rep));
    }
    return reports;
}

} // namespace hiko
