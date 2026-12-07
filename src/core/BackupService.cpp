#include "BackupService.h"
#include "ContentArchiveReader.h"
#include "ServerConfigService.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QStorageInfo>
#include <QTimer>
#include <QUuid>

namespace hiko {

namespace {

QString sha256FileHex(const QString& filePath) {
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    char buf[65536];
    while (!f.atEnd()) {
        const qint64 n = f.read(buf, sizeof(buf));
        if (n > 0) h.addData(QByteArrayView(buf, static_cast<qsizetype>(n)));
    }
    return QString::fromLatin1(h.result().toHex());
}

QString sanitizeFileToken(const QString& raw) {
    QString out;
    for (const QChar c : raw.trimmed()) {
        if (c.isLetterOrNumber() || c == '-' || c == '_') out.append(c);
        else if (c.isSpace()) out.append('_');
    }
    if (out.isEmpty()) out = "target";
    return out.left(40);
}

bool copyDirectoryRecursiveNoSymlinks(const QString& srcDir, const QString& dstDir, QString* errorOut) {
    QDir src(srcDir);
    if (!src.exists()) {
        if (errorOut) *errorOut = "Source directory does not exist: " + srcDir;
        return false;
    }
    if (!QDir().mkpath(dstDir)) {
        if (errorOut) *errorOut = "Unable to create directory: " + dstDir;
        return false;
    }
    QDirIterator it(srcDir, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        if (fi.isSymLink()) continue;
        const QString rel = src.relativeFilePath(fi.absoluteFilePath());
        const QString target = QDir(dstDir).filePath(rel);
        if (fi.isDir()) {
            if (!QDir().mkpath(target)) {
                if (errorOut) *errorOut = "Failed creating directory: " + target;
                return false;
            }
        } else if (fi.isFile()) {
            QDir().mkpath(QFileInfo(target).absolutePath());
            QFile::remove(target);
            if (!QFile::copy(fi.absoluteFilePath(), target)) {
                if (errorOut) *errorOut = "Failed copying file: " + rel;
                return false;
            }
        }
    }
    return true;
}

int parseMcMajorMinorRank(const QString& mcVersion) {
    // Converts "26.3" -> 260300, "1.21.4" -> 12104, "1.20.1" -> 12001 for conservative downgrade guard
    const QStringList parts = mcVersion.trimmed().split('.');
    if (parts.size() < 2) return 0;
    const int a = parts[0].toInt();
    const int b = parts[1].toInt();
    const int c = (parts.size() >= 3) ? parts[2].toInt() : 0;
    return a * 10000 + b * 100 + c;
}

} // namespace

BackupService::BackupService(Database* db,
                             const DataPaths* paths,
                             ProfileRepository* profiles,
                             ServerRepository* servers,
                             ServerProcessManager* serverProcMgr,
                             const GlobalSettings* settings,
                             QObject* parent)
    : QObject(parent),
      m_db(db),
      m_paths(paths),
      m_profiles(profiles),
      m_servers(servers),
      m_serverProcMgr(serverProcMgr),
      m_settings(settings) {}

QString BackupService::effectiveDestinationDir() const {
    if (m_settings && !m_settings->backups.destinationDir.trimmed().isEmpty()) {
        return QDir::cleanPath(m_settings->backups.destinationDir.trimmed());
    }
    return m_paths ? m_paths->backupsDir() : QString();
}

bool BackupService::isExcludedRelativePath(const QString& relativePath) {
    const QString norm = relativePath.trimmed().toLower();
    if (norm.isEmpty()) return true;
    if (norm.contains("..")) return true;

    // Never include credentials, API keys, auth tokens, or private signing keys in portable backups (HIKO-SEC-014)
    // Uses precise filename/path patterns so legitimate Minecraft mods containing "token" in their name are preserved.
    static const QStringList kSecretPatterns = {
        "secrets/", "provider_secrets.ini", "curseforge_api_key", "authtoken.secret",
        "skin_sync_token", "skin_sync/credentials.json", "skin_sync/invites.json",
        "launcher_accounts.json", "supervisor.sock", "supervisor.lock",
        "private.key", ".pem", ".key", ".p12"
    };
    for (const QString& pat : kSecretPatterns) {
        if (norm.contains(pat)) return true;
    }

    // Never duplicate shared immutable Minecraft binaries, Java runtimes, or temporary caches (§13)
    static const QStringList kSkipPrefixes = {
        "shared/", "cache/", "runtime/", "logs/", "crash-reports/", "backups/", "updates/",
        "libraries/", "versions/", "assets/"
    };
    for (const QString& pref : kSkipPrefixes) {
        if (norm == pref.left(pref.size() - 1) || norm.startsWith(pref)) return true;
    }
    if (norm.endsWith(".lock") || norm.endsWith("/session.lock") || norm == "session.lock") return true;
    if (norm == "server.jar" || norm == "fabric-server-launch.jar") return true;
    return false;
}

bool BackupService::loadCatalog(QString* errorOut) {
    m_backups.clear();
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not open.";
        return false;
    }
    QSqlQuery q(m_db->connection());
    if (!q.exec("SELECT id, scope, target_id, target_name, mc_version, loader_type, archive_path, "
                "sha256, size_bytes, file_count, created_at, trigger_reason, consistent_live, notes "
                "FROM backups ORDER BY created_at DESC")) {
        if (errorOut) *errorOut = "Failed loading backups catalog: " + q.lastError().text();
        return false;
    }
    while (q.next()) {
        BackupRecord r;
        r.id = q.value(0).toString();
        r.scope = backupScopeFromId(q.value(1).toString());
        r.targetId = q.value(2).toString();
        r.targetName = q.value(3).toString();
        r.mcVersion = q.value(4).toString();
        r.loader = static_cast<LoaderType>(q.value(5).toInt());
        r.archivePath = q.value(6).toString();
        r.sha256 = q.value(7).toString();
        r.sizeBytes = q.value(8).toLongLong();
        r.fileCount = q.value(9).toInt();
        r.createdAt = q.value(10).toString();
        r.triggerReason = q.value(11).toString();
        r.consistentLive = q.value(12).toInt() != 0;
        r.notes = q.value(13).toString();
        m_backups.push_back(r);
    }
    emit backupsChanged();
    return true;
}

const BackupRecord* BackupService::findById(const QString& backupId) const {
    for (const auto& b : m_backups) {
        if (b.id == backupId) return &b;
    }
    return nullptr;
}

BackupStorageSummary BackupService::storageSummary() const {
    BackupStorageSummary s;
    s.destinationDir = effectiveDestinationDir();
    QDir().mkpath(s.destinationDir);
    for (const auto& b : m_backups) {
        if (QFileInfo::exists(b.archivePath)) {
            ++s.backupCount;
            s.totalBackupBytes += QFileInfo(b.archivePath).size();
        }
    }
    const QStorageInfo si(s.destinationDir);
    s.availableDiskBytes = si.isValid() ? si.bytesAvailable() : 0;
    return s;
}

bool BackupService::collectDirectoryFiles(const QString& baseDir,
                                          const QString& archivePrefix,
                                          QVector<QPair<QString, QString>>& outDiskEntries,
                                          qint64* totalBytesOut,
                                          QString* errorOut) const {
    QDir base(baseDir);
    if (!base.exists()) return true;
    QDirIterator it(baseDir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        if (m_cancelRequested.load()) {
            if (errorOut) *errorOut = "Backup cancelled by user.";
            return false;
        }
        it.next();
        const QFileInfo fi = it.fileInfo();
        if (fi.isSymLink() || !fi.isFile()) continue;
        const QString rel = QDir::fromNativeSeparators(base.relativeFilePath(fi.absoluteFilePath()));
        if (isExcludedRelativePath(rel)) continue;
        const QString archPath = archivePrefix.isEmpty() ? rel : (archivePrefix + "/" + rel);
        outDiskEntries.push_back({archPath, fi.absoluteFilePath()});
        if (totalBytesOut) *totalBytesOut += fi.size();
    }
    return true;
}

qint64 BackupService::estimateBackupSizeBytes(const BackupCreateRequest& req) const {
    QVector<QPair<QString, QString>> entries;
    qint64 total = 0;
    if (req.scope == BackupScope::World && m_profiles) {
        if (const auto* p = m_profiles->findById(req.targetId)) {
            collectDirectoryFiles(p->gameDir + "/saves/" + req.worldFolderName, "payload/world", entries, &total, nullptr);
        }
    } else if (req.scope == BackupScope::ClientProfile && m_profiles) {
        if (const auto* p = m_profiles->findById(req.targetId)) {
            for (const char* sub : {"mods", "config", "resourcepacks", "shaderpacks", "texturepacks"}) {
                collectDirectoryFiles(p->gameDir + "/" + QLatin1String(sub), QString("payload/%1").arg(QLatin1String(sub)), entries, &total, nullptr);
            }
            if (req.includeWorlds) {
                collectDirectoryFiles(p->gameDir + "/saves", "payload/saves", entries, &total, nullptr);
            }
        }
    } else if ((req.scope == BackupScope::ServerWorld || req.scope == BackupScope::DedicatedServer) && m_servers) {
        if (const auto* s = m_servers->findById(req.targetId)) {
            const QString wName = req.worldFolderName.isEmpty() ? s->worldName : req.worldFolderName;
            if (req.scope == BackupScope::ServerWorld) {
                collectDirectoryFiles(s->runtimeDir + "/" + wName, "payload/world", entries, &total, nullptr);
            } else {
                for (const char* sub : {"mods", "config"}) {
                    collectDirectoryFiles(s->runtimeDir + "/" + QLatin1String(sub), QString("payload/%1").arg(QLatin1String(sub)), entries, &total, nullptr);
                }
                if (req.includeWorlds) {
                    collectDirectoryFiles(s->runtimeDir + "/" + wName, "payload/world", entries, &total, nullptr);
                }
                const QString props = s->runtimeDir + "/server.properties";
                if (QFileInfo::exists(props)) total += QFileInfo(props).size();
            }
        }
    } else if (req.scope == BackupScope::Presets && m_paths) {
        collectDirectoryFiles(m_paths->rootDir() + "/presets", "payload/presets", entries, &total, nullptr);
    } else if (req.scope == BackupScope::LocalSkins && m_paths) {
        QDir sd(m_paths->skinsDir());
        for (const QFileInfo& fi : sd.entryInfoList({"*.png"}, QDir::Files)) {
            if (!fi.isSymLink()) total += fi.size();
        }
    } else if (req.scope == BackupScope::Database && m_db) {
        if (QFileInfo::exists(m_db->databasePath())) total = QFileInfo(m_db->databasePath()).size();
    }
    return total;
}

bool BackupService::coordinateLiveServerSaveOff(const QString& serverId, int timeoutMs, QString* errorOut) {
    if (!m_serverProcMgr) return false;
    bool confirmed = false;
    auto conn = connect(m_serverProcMgr, &ServerProcessManager::consoleLineAdded, this,
                        [&](const QString& sid, const ServerConsoleLine& line) {
                            if (sid != serverId) return;
                            const QString t = line.text.toLower();
                            if (t.contains("automatic saving is now disabled")
                                || t.contains("saving is already turned off")
                                || t.contains("turned off world auto-saving")) {
                                confirmed = true;
                            }
                        });
    QString err;
    if (!m_serverProcMgr->sendCommand(serverId, "save-off", &err)) {
        disconnect(conn);
        if (errorOut) *errorOut = "Failed sending 'save-off' to running server: " + err;
        return false;
    }
    QElapsedTimer t;
    t.start();
    while (!confirmed && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        if (m_cancelRequested.load()) break;
        QEventLoop l; QTimer::singleShot(40, &l, &QEventLoop::quit); l.exec();
    }
    disconnect(conn);
    if (!confirmed) {
        if (errorOut) *errorOut = "Timed out waiting for server 'save-off' confirmation.";
        return false;
    }
    return true;
}

bool BackupService::coordinateLiveServerFlush(const QString& serverId, int timeoutMs, QString* errorOut) {
    if (!m_serverProcMgr) return false;
    bool confirmed = false;
    auto conn = connect(m_serverProcMgr, &ServerProcessManager::consoleLineAdded, this,
                        [&](const QString& sid, const ServerConsoleLine& line) {
                            if (sid != serverId) return;
                            const QString t = line.text.toLower();
                            if (t.contains("saved the game") || t.contains("saved the world")) {
                                confirmed = true;
                            }
                        });
    QString err;
    if (!m_serverProcMgr->sendCommand(serverId, "save-all flush", &err)) {
        disconnect(conn);
        if (errorOut) *errorOut = "Failed sending 'save-all flush' to running server: " + err;
        return false;
    }
    QElapsedTimer t;
    t.start();
    while (!confirmed && t.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        if (m_cancelRequested.load()) break;
        QEventLoop l; QTimer::singleShot(40, &l, &QEventLoop::quit); l.exec();
    }
    disconnect(conn);
    if (!confirmed) {
        if (errorOut) *errorOut = "Timed out waiting for server 'save-all flush' confirmation.";
        return false;
    }
    return true;
}

void BackupService::coordinateLiveServerSaveOn(const QString& serverId) {
    if (!m_serverProcMgr) return;
    if (m_serverProcMgr->serverState(serverId) == DedicatedServerState::Running) {
        m_serverProcMgr->sendCommand(serverId, "save-on");
    }
}

BackupCreateResult BackupService::createDatabaseBackupSync(const QString& reason) {
    BackupCreateRequest req;
    req.scope = BackupScope::Database;
    req.targetId = "hiko.sqlite";
    req.triggerReason = reason;
    return createBackupSync(req);
}

BackupCreateResult BackupService::createBackupSync(const BackupCreateRequest& req) {
    m_cancelRequested.store(false);
    BackupCreateResult res;

    QString taskId;
    if (m_taskManager) {
        QString targetDisplay = req.targetId;
        if ((req.scope == BackupScope::ClientProfile || req.scope == BackupScope::World) && m_profiles) {
            if (const auto* p = m_profiles->findById(req.targetId)) targetDisplay = p->name;
        } else if ((req.scope == BackupScope::DedicatedServer || req.scope == BackupScope::ServerWorld) && m_servers) {
            if (const auto* s = m_servers->findById(req.targetId)) targetDisplay = s->name;
        }
        if (targetDisplay.trimmed().isEmpty()) targetDisplay = backupScopeDisplayName(req.scope);
        taskId = m_taskManager->registerTask(
            QString("Create %1 Backup").arg(backupScopeDisplayName(req.scope)),
            AppTaskType::Backup,
            targetDisplay,
            "Preparing backup...",
            AppTaskState::Running,
            this, [this]() { cancelActiveBackup(); });
    }
    struct BackupTaskGuard {
        TaskManager* tm = nullptr;
        QString tid;
        const BackupCreateResult* res = nullptr;
        ~BackupTaskGuard() {
            if (!tm || tid.isEmpty() || !res) return;
            if (res->ok) {
                tm->finishTask(tid, AppTaskState::Completed,
                               QString("Verified %1 files (%2)")
                                   .arg(res->record.fileCount)
                                   .arg(TaskManager::formatBytes(res->record.sizeBytes)));
            } else if (res->cancelled) {
                tm->finishTask(tid, AppTaskState::Cancelled, "Backup cancelled");
            } else {
                tm->finishTask(tid, AppTaskState::Failed, "Backup failed", res->errorMessage);
            }
        }
    } taskGuard{m_taskManager, taskId, &res};

    const QString destDir = effectiveDestinationDir();
    if (destDir.isEmpty() || !QDir().mkpath(destDir)) {
        res.errorMessage = "Unable to access or create backup destination directory: " + destDir;
        return res;
    }

    const QString backupId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString tsIso = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    const QString tsFile = QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss");
    const QString journalPath = QDir(destDir).filePath(".backup-journal-" + backupId.left(8) + ".json");
    QString tempDbSnapshotPath;

    auto writeBackupJournal = [&](const QString& tmpZip, const QString& finZip, const QString& pausedSid) {
        QJsonObject j;
        j["backupId"] = backupId;
        j["tempZipPath"] = tmpZip;
        j["finalZipPath"] = finZip;
        j["pausedServerId"] = pausedSid;
        j["startedAt"] = tsIso;
        QSaveFile jf(journalPath);
        if (jf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            jf.write(QJsonDocument(j).toJson(QJsonDocument::Compact));
            jf.commit();
        }
    };

    // RAII guard guaranteeing 'save-on' is ALWAYS restored if we paused live server auto-saving
    // AND cleaning up any staged temp DB snapshot (HIKO-SEC-006)!
    bool pausedServerSaving = false;
    QString pausedServerId;
    bool leaveJournalForCrashTest = false;
    struct SaveOnGuard {
        BackupService* self;
        bool& paused;
        QString& sid;
        QString& tmpDb;
        const QString& jPath;
        bool& keepJournal;
        ~SaveOnGuard() {
            if (!keepJournal) {
                if (paused && !sid.isEmpty()) {
                    self->coordinateLiveServerSaveOn(sid);
                }
                if (!jPath.isEmpty()) QFile::remove(jPath);
            }
            if (!tmpDb.isEmpty()) QFile::remove(tmpDb);
        }
    } saveGuard{this, pausedServerSaving, pausedServerId, tempDbSnapshotPath, journalPath, leaveJournalForCrashTest};

    QString targetName;
    QString mcVersion;
    LoaderType loader = LoaderType::Vanilla;
    QString effectiveTargetId = req.targetId;
    bool consistentLive = false;
    QVector<QPair<QString, QString>> diskEntries;
    QVector<QPair<QString, QByteArray>> memEntries;
    qint64 rawBytes = 0;
    QString collectErr;

    if (req.scope == BackupScope::World) {
        const auto* p = m_profiles ? m_profiles->findById(req.targetId) : nullptr;
        if (!p || !DataPaths::isSafeSingleFileName(req.worldFolderName)) {
            res.errorMessage = "Invalid profile or world folder for world backup.";
            return res;
        }
        const QString wDir = p->gameDir + "/saves/" + req.worldFolderName;
        if (!QDir(wDir).exists()) {
            res.errorMessage = "World directory does not exist: " + wDir;
            return res;
        }
        targetName = p->name + " / " + req.worldFolderName;
        effectiveTargetId = p->id + "::" + req.worldFolderName;
        mcVersion = p->mcVersion;
        loader = p->loader;
        if (!collectDirectoryFiles(wDir, "payload/world", diskEntries, &rawBytes, &collectErr)) {
            res.cancelled = m_cancelRequested.load();
            res.errorMessage = collectErr;
            return res;
        }
    } else if (req.scope == BackupScope::ClientProfile) {
        const auto* p = m_profiles ? m_profiles->findById(req.targetId) : nullptr;
        if (!p) {
            res.errorMessage = "Client profile not found.";
            return res;
        }
        targetName = p->name;
        mcVersion = p->mcVersion;
        loader = p->loader;
        QJsonObject meta;
        meta["name"] = p->name;
        meta["mcVersion"] = p->mcVersion;
        meta["loader"] = static_cast<int>(p->loader);
        meta["loaderVersion"] = p->loaderVersion;
        meta["minRamMb"] = p->minRamMb;
        meta["maxRamMb"] = p->maxRamMb;
        memEntries.push_back({"payload/profile-meta.json", QJsonDocument(meta).toJson(QJsonDocument::Indented)});
        for (const char* sub : {"mods", "config", "resourcepacks", "shaderpacks", "texturepacks"}) {
            if (!collectDirectoryFiles(p->gameDir + "/" + QLatin1String(sub), QString("payload/%1").arg(QLatin1String(sub)), diskEntries, &rawBytes, &collectErr)) {
                res.cancelled = m_cancelRequested.load();
                res.errorMessage = collectErr;
                return res;
            }
        }
        if (req.includeWorlds) {
            if (!collectDirectoryFiles(p->gameDir + "/saves", "payload/saves", diskEntries, &rawBytes, &collectErr)) {
                res.cancelled = m_cancelRequested.load();
                res.errorMessage = collectErr;
                return res;
            }
        }
    } else if (req.scope == BackupScope::ServerWorld || req.scope == BackupScope::DedicatedServer) {
        const auto* s = m_servers ? m_servers->findById(req.targetId) : nullptr;
        if (!s) {
            res.errorMessage = "Dedicated server not found.";
            return res;
        }
        const QString wName = req.worldFolderName.isEmpty() ? s->worldName : req.worldFolderName;
        if (!DataPaths::isSafeSingleFileName(wName)) {
            res.errorMessage = "Invalid server world name.";
            return res;
        }
        targetName = (req.scope == BackupScope::ServerWorld) ? (s->name + " / " + wName) : s->name;
        effectiveTargetId = (req.scope == BackupScope::ServerWorld) ? (s->id + "::" + wName) : s->id;
        mcVersion = s->mcVersion;
        loader = s->loader;

        // Safe live-server save coordination (§15)
        const bool isRunning = m_serverProcMgr && (m_serverProcMgr->serverState(s->id) == DedicatedServerState::Running);
        if (isRunning) {
            if (!req.allowLiveServerCoordination) {
                res.errorMessage = "Dedicated server is currently running; stop it gracefully or enable live save coordination.";
                return res;
            }
            QString coordErr;
            // Persist pausedServerId in crash journal BEFORE disabling Minecraft auto-saving (HIKO-SEC-006)
            writeBackupJournal(QString(), QString(), s->id);
            if (!coordinateLiveServerSaveOff(s->id, 10000, &coordErr)) {
                res.errorMessage = coordErr;
                return res;
            }
            pausedServerSaving = true;
            pausedServerId = s->id;
            if (!coordinateLiveServerFlush(s->id, 15000, &coordErr)) {
                res.errorMessage = coordErr;
                return res;
            }
            consistentLive = true;
        }

        if (req.scope == BackupScope::ServerWorld) {
            if (!collectDirectoryFiles(s->runtimeDir + "/" + wName, "payload/world", diskEntries, &rawBytes, &collectErr)) {
                res.cancelled = m_cancelRequested.load();
                res.errorMessage = collectErr;
                return res;
            }
        } else {
            QJsonObject smeta;
            smeta["name"] = s->name;
            smeta["mcVersion"] = s->mcVersion;
            smeta["loader"] = static_cast<int>(s->loader);
            smeta["loaderVersion"] = s->loaderVersion;
            smeta["minRamMb"] = s->minRamMb;
            smeta["maxRamMb"] = s->maxRamMb;
            smeta["worldName"] = wName;
            smeta["port"] = s->port;
            smeta["networkMode"] = static_cast<int>(s->networkMode);
            // Explicitly NEVER export skin_sync_token or credentials in portable server backups (§13)
            memEntries.push_back({"payload/server-meta.json", QJsonDocument(smeta).toJson(QJsonDocument::Indented)});
            const QString propsPath = s->runtimeDir + "/server.properties";
            if (QFileInfo::exists(propsPath)) {
                diskEntries.push_back({"payload/server.properties", propsPath});
                rawBytes += QFileInfo(propsPath).size();
            }
            for (const char* sub : {"mods", "config"}) {
                if (!collectDirectoryFiles(s->runtimeDir + "/" + QLatin1String(sub), QString("payload/%1").arg(QLatin1String(sub)), diskEntries, &rawBytes, &collectErr)) {
                    res.cancelled = m_cancelRequested.load();
                    res.errorMessage = collectErr;
                    return res;
                }
            }
            if (req.includeWorlds) {
                if (!collectDirectoryFiles(s->runtimeDir + "/" + wName, "payload/world", diskEntries, &rawBytes, &collectErr)) {
                    res.cancelled = m_cancelRequested.load();
                    res.errorMessage = collectErr;
                    return res;
                }
            }
        }
    } else if (req.scope == BackupScope::Presets && m_paths) {
        targetName = "Launcher Presets";
        effectiveTargetId = "presets";
        if (!collectDirectoryFiles(m_paths->rootDir() + "/presets", "payload/presets", diskEntries, &rawBytes, &collectErr)) {
            res.cancelled = m_cancelRequested.load();
            res.errorMessage = collectErr;
            return res;
        }
    } else if (req.scope == BackupScope::LocalSkins && m_paths) {
        targetName = "Local Account Skins";
        effectiveTargetId = "skins";
        QDir sd(m_paths->skinsDir());
        for (const QFileInfo& fi : sd.entryInfoList({"*.png"}, QDir::Files)) {
            if (fi.isSymLink()) continue;
            diskEntries.push_back({"payload/skins/" + fi.fileName(), fi.absoluteFilePath()});
            rawBytes += fi.size();
        }
    } else if (req.scope == BackupScope::Settings && m_paths) {
        targetName = "Launcher Settings";
        effectiveTargetId = "settings";
        const QString ini = m_paths->rootDir() + "/settings.ini";
        if (QFileInfo::exists(ini)) {
            QFile f(ini);
            if (f.open(QIODevice::ReadOnly)) {
                // Scrub any key/secret/token/password lines defensively before archiving (HIKO-SEC-014)
                QByteArray sanitized;
                for (const QByteArray& rawLine : f.readAll().split('\n')) {
                    const QByteArray low = rawLine.trimmed().toLower();
                    const int eq = low.indexOf('=');
                    const QByteArray key = (eq > 0) ? low.left(eq).trimmed() : QByteArray();
                    if (!key.isEmpty() && (key.contains("secret") || key.contains("api_key") || key.contains("apikey")
                                           || key.contains("token") || key.contains("password"))) {
                        continue;
                    }
                    sanitized.append(rawLine);
                    sanitized.append('\n');
                }
                memEntries.push_back({"payload/settings.ini", sanitized});
                rawBytes += sanitized.size();
            }
        }
    } else if (req.scope == BackupScope::Database && m_db && m_db->isOpen()) {
        targetName = "SQLite Database";
        effectiveTargetId = "hiko.sqlite";
        // Produce a 100% consistent WAL-safe SQLite snapshot via VACUUM INTO (HIKO-SEC-006)
        tempDbSnapshotPath = QDir(destDir).filePath(".hiko-db-snap-" + backupId.left(8) + ".sqlite");
        QFile::remove(tempDbSnapshotPath);
        QSqlQuery vq(m_db->connection());
        vq.prepare("VACUUM INTO ?");
        vq.addBindValue(tempDbSnapshotPath);
        if (!vq.exec() || !QFileInfo::exists(tempDbSnapshotPath)) {
            res.errorMessage = "Failed creating consistent SQLite WAL snapshot (VACUUM INTO): " + vq.lastError().text();
            return res;
        }
        QFile::setPermissions(tempDbSnapshotPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        diskEntries.push_back({"payload/hiko.sqlite", tempDbSnapshotPath});
        rawBytes += QFileInfo(tempDbSnapshotPath).size();
    } else {
        res.errorMessage = "Unsupported backup scope or missing repository.";
        return res;
    }

    if (m_cancelRequested.load()) {
        res.cancelled = true;
        res.errorMessage = "Backup cancelled by user.";
        return res;
    }

    // Pre-backup available disk space guard (§14)
    const qint64 availBytes = (req.simulatedAvailableBytesOverride >= 0)
                                  ? req.simulatedAvailableBytesOverride
                                  : QStorageInfo(destDir).bytesAvailable();
    const qint64 neededBytes = rawBytes + req.minRequiredFreeSpaceMarginBytes;
    if (availBytes >= 0 && availBytes < neededBytes) {
        res.insufficientSpace = true;
        res.errorMessage = QString("Insufficient disk space at %1: need ~%2 MiB (including safety margin), only %3 MiB available.")
                               .arg(destDir)
                               .arg(QString::number(neededBytes / (1024.0 * 1024.0), 'f', 1))
                               .arg(QString::number(availBytes / (1024.0 * 1024.0), 'f', 1));
        return res;
    }

    const QString fileName = QString("%1_%2_%3_%4.hikobackup.zip")
                                 .arg(backupScopeId(req.scope), sanitizeFileToken(targetName), tsFile, backupId.left(8));
    const QString finalZipPath = QDir(destDir).filePath(fileName);
    const QString tempZipPath = finalZipPath + ".tmp";

    // Update crash-recovery journal with tempZipPath & pausedServerId before writing archive (§17, HIKO-SEC-006)
    writeBackupJournal(tempZipPath, finalZipPath, pausedServerId);

    // Build backup-manifest.json with per-file SHA-256 checksums!
    QJsonArray filesArr;
    for (const auto& me : memEntries) {
        QJsonObject fo;
        fo["path"] = me.first;
        fo["size"] = me.second.size();
        fo["sha256"] = QString::fromLatin1(QCryptographicHash::hash(me.second, QCryptographicHash::Sha256).toHex());
        filesArr.append(fo);
    }
    for (const auto& de : diskEntries) {
        if (m_cancelRequested.load()) {
            QFile::remove(tempZipPath);
            QFile::remove(journalPath);
            res.cancelled = true;
            res.errorMessage = "Backup cancelled by user.";
            return res;
        }
        QJsonObject fo;
        fo["path"] = de.first;
        fo["size"] = QFileInfo(de.second).size();
        fo["sha256"] = sha256FileHex(de.second);
        filesArr.append(fo);
    }

    QJsonObject manifest;
    manifest["formatVersion"] = 1;
    manifest["backupId"] = backupId;
    manifest["scope"] = backupScopeId(req.scope);
    manifest["targetId"] = effectiveTargetId;
    manifest["targetName"] = targetName;
    manifest["mcVersion"] = mcVersion;
    manifest["loader"] = static_cast<int>(loader);
    manifest["createdAt"] = tsIso;
    manifest["triggerReason"] = req.triggerReason;
    manifest["consistentLive"] = consistentLive;
    manifest["excludesCredentials"] = true;
    manifest["excludesSharedBinaries"] = true;
    manifest["files"] = filesArr;
    memEntries.prepend({"backup-manifest.json", QJsonDocument(manifest).toJson(QJsonDocument::Indented)});

    QString zipErr;
    if (!ContentArchiveReader::createZipFromEntries(tempZipPath, memEntries, diskEntries, &zipErr)) {
        QFile::remove(tempZipPath);
        QFile::remove(journalPath);
        res.errorMessage = "Failed creating backup archive: " + zipErr;
        return res;
    }

    if (req.simulateInterruptedCrash) {
        // Leave tempZipPath + journalPath (with pausedServerId if any) on disk to test startup crash recovery deterministically!
        leaveJournalForCrashTest = true;
        res.errorMessage = "Simulated crash before backup finalization.";
        return res;
    }

    QFile::remove(finalZipPath);
    if (!QFile::rename(tempZipPath, finalZipPath)) {
        QFile::remove(tempZipPath);
        QFile::remove(journalPath);
        res.errorMessage = "Failed finalizing backup archive atomically.";
        return res;
    }
    QFile::remove(journalPath);

    BackupRecord rec;
    rec.id = backupId;
    rec.scope = req.scope;
    rec.targetId = effectiveTargetId;
    rec.targetName = targetName;
    rec.mcVersion = mcVersion;
    rec.loader = loader;
    rec.archivePath = finalZipPath;
    rec.sha256 = sha256FileHex(finalZipPath);
    rec.sizeBytes = QFileInfo(finalZipPath).size();
    rec.fileCount = filesArr.size();
    rec.createdAt = tsIso;
    rec.triggerReason = req.triggerReason;
    rec.consistentLive = consistentLive;
    rec.notes = req.notes;

    QString dbErr;
    if (!persistRecord(rec, &dbErr)) {
        res.errorMessage = dbErr;
        return res;
    }

    res.ok = true;
    res.record = rec;
    res.prunedOldBackups = applyRetentionPolicy(rec.scope, rec.targetId);
    emit logMessage(LogSeverity::Info, "Backups",
                    QString("Created verified %1 backup for '%2' (%3 files, %4 KB%5).")
                        .arg(backupScopeDisplayName(rec.scope), rec.targetName)
                        .arg(rec.fileCount)
                        .arg(qMax<qint64>(1, rec.sizeBytes / 1024))
                        .arg(rec.consistentLive ? ", live-server consistent" : ""));
    return res;
}

bool BackupService::persistRecord(const BackupRecord& rec, QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not open.";
        return false;
    }
    auto nn = [](const QString& s) { return s.isNull() ? QStringLiteral("") : s; };
    QSqlQuery q(m_db->connection());
    q.prepare("INSERT INTO backups (id, scope, target_id, target_name, mc_version, loader_type, "
              "archive_path, sha256, size_bytes, file_count, created_at, trigger_reason, consistent_live, notes) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(nn(rec.id));
    q.addBindValue(nn(backupScopeId(rec.scope)));
    q.addBindValue(nn(rec.targetId));
    q.addBindValue(nn(rec.targetName));
    q.addBindValue(nn(rec.mcVersion));
    q.addBindValue(static_cast<int>(rec.loader));
    q.addBindValue(nn(rec.archivePath));
    q.addBindValue(nn(rec.sha256));
    q.addBindValue(rec.sizeBytes);
    q.addBindValue(rec.fileCount);
    q.addBindValue(nn(rec.createdAt));
    q.addBindValue(nn(rec.triggerReason));
    q.addBindValue(rec.consistentLive ? 1 : 0);
    q.addBindValue(nn(rec.notes));
    if (!q.exec()) {
        if (errorOut) *errorOut = "Failed persisting backup record: " + q.lastError().text();
        return false;
    }
    m_backups.prepend(rec);
    emit backupsChanged();
    return true;
}

int BackupService::recoverInterruptedBackups() {
    const QString destDir = effectiveDestinationDir();
    if (destDir.isEmpty() || !QDir(destDir).exists()) return 0;
    int cleaned = 0;
    QDir d(destDir);
    for (const QFileInfo& fi : d.entryInfoList({".backup-journal-*.json"}, QDir::Files | QDir::Hidden)) {
        QFile jf(fi.absoluteFilePath());
        if (jf.open(QIODevice::ReadOnly)) {
            const auto obj = QJsonDocument::fromJson(jf.readAll()).object();
            const QString tmp = obj.value("tempZipPath").toString();
            if (!tmp.isEmpty() && DataPaths::isPathStrictlyInside(destDir, tmp) && QFileInfo::exists(tmp)) {
                QFile::remove(tmp);
            }
            // If process crashed while a running dedicated server had save-off active, restore save-on now (HIKO-SEC-006)!
            const QString pausedSid = obj.value("pausedServerId").toString().trimmed();
            if (!pausedSid.isEmpty() && DataPaths::isValidServerId(pausedSid)) {
                coordinateLiveServerSaveOn(pausedSid);
            }
        }
        QFile::remove(fi.absoluteFilePath());
        ++cleaned;
    }
    for (const QFileInfo& fi : d.entryInfoList({".restore-journal-*.json"}, QDir::Files | QDir::Hidden)) {
        QFile jf(fi.absoluteFilePath());
        if (jf.open(QIODevice::ReadOnly)) {
            const auto obj = QJsonDocument::fromJson(jf.readAll()).object();
            const QString dst = obj.value("destDir").toString();
            const QString rb = obj.value("rollbackDir").toString();
            if (!dst.isEmpty() && !rb.isEmpty() && QDir(rb).exists() && !QFileInfo(rb).isSymLink()) {
                if (m_paths && DataPaths::isPathStrictlyInside(m_paths->rootDir(), dst)
                    && DataPaths::isPathStrictlyInside(m_paths->rootDir(), rb)) {
                    QDir(dst).removeRecursively();
                    QDir().rename(rb, dst);
                }
            }
        }
        QFile::remove(fi.absoluteFilePath());
        ++cleaned;
    }
    for (const QFileInfo& fi : d.entryInfoList({"*.hikobackup.zip.tmp", ".hiko-db-snap-*.sqlite"}, QDir::Files | QDir::Hidden)) {
        QFile::remove(fi.absoluteFilePath());
        ++cleaned;
    }
    if (cleaned > 0) {
        emit logMessage(LogSeverity::Warning, "Backups",
                        QString("Recovered and cleaned %1 interrupted backup/restore temporary file(s).").arg(cleaned));
    }
    return cleaned;
}

int BackupService::applyRetentionPolicy(BackupScope scope, const QString& targetId) {
    if (!m_settings) return 0;
    const int keepN = qMax(1, m_settings->backups.retentionCount);
    const qint64 maxBytes = static_cast<qint64>(qMax(64, m_settings->backups.maxStorageMb)) * 1024LL * 1024LL;

    int pruned = 0;
    // 1. Per-target retention count (m_backups is ordered newest-first)
    int seenForTarget = 0;
    QStringList toDelete;
    for (const auto& b : m_backups) {
        if (b.scope == scope && b.targetId == targetId) {
            ++seenForTarget;
            if (seenForTarget > keepN) toDelete << b.id;
        }
    }
    for (const QString& id : toDelete) {
        if (deleteBackup(id, true)) ++pruned;
    }

    // 2. Global backup storage cap (prune oldest backups beyond cap, never deleting the newest single backup)
    qint64 totalBytes = 0;
    for (const auto& b : m_backups) totalBytes += b.sizeBytes;
    while (totalBytes > maxBytes && m_backups.size() > 1) {
        const auto oldest = m_backups.last();
        totalBytes -= oldest.sizeBytes;
        if (deleteBackup(oldest.id, true)) ++pruned;
        else break;
    }
    return pruned;
}

BackupVerifyReport BackupService::verifyBackupArchive(const QString& archivePath) {
    BackupVerifyReport rep;
    if (!QFileInfo::exists(archivePath)) {
        rep.errorMessage = "Backup archive file does not exist.";
        return rep;
    }
    QVector<ZipEntryInfo> entries;
    QString err;
    if (!ContentArchiveReader::inspectZipEntries(archivePath, &entries, 50000, 2LL * 1024 * 1024 * 1024, &err)) {
        rep.errorMessage = "Corrupt or invalid ZIP archive: " + err;
        return rep;
    }
    for (const auto& e : entries) {
        if (!e.isSafePath || e.isSymlink) {
            rep.hasUnsafeEntries = true;
            rep.errorMessage = "Unsafe archive entry detected (path traversal or symlink): " + e.rawPath;
            return rep;
        }
        rep.totalUncompressedBytes += e.uncompressedSize;
    }

    const auto manRead = ContentArchiveReader::readZipEntry(archivePath, "backup-manifest.json", 16LL * 1024 * 1024);
    if (!manRead.ok) {
        rep.errorMessage = "Missing or unreadable backup-manifest.json: " + manRead.error;
        return rep;
    }
    const auto doc = QJsonDocument::fromJson(manRead.data);
    if (!doc.isObject()) {
        rep.errorMessage = "backup-manifest.json is not valid JSON.";
        return rep;
    }
    const QJsonObject m = doc.object();
    rep.manifestVersion = m.value("formatVersion").toInt();
    if (rep.manifestVersion != 1) {
        rep.errorMessage = QString("Unsupported backup manifest formatVersion %1.").arg(rep.manifestVersion);
        return rep;
    }
    rep.scope = backupScopeFromId(m.value("scope").toString());
    rep.targetName = m.value("targetName").toString();
    rep.mcVersion = m.value("mcVersion").toString();
    rep.loader = static_cast<LoaderType>(m.value("loader").toInt());

    // Build exact set of all non-directory payload entries actually present in the ZIP (HIKO-SEC-004)
    QSet<QString> zipFileEntries;
    for (const auto& e : entries) {
        if (e.isDirectory) continue;
        if (e.normalizedPath == QStringLiteral("backup-manifest.json")) continue;
        if (zipFileEntries.contains(e.normalizedPath)) {
            rep.hasUnsafeEntries = true;
            rep.errorMessage = "Duplicate entry detected inside backup archive: " + e.normalizedPath;
            return rep;
        }
        zipFileEntries.insert(e.normalizedPath);
    }

    static const QRegularExpression shaRx(QStringLiteral("^[0-9a-f]{64}$"));
    QSet<QString> manifestSeen;
    const QJsonArray files = m.value("files").toArray();
    rep.fileCount = files.size();
    for (const auto& fv : files) {
        const auto fo = fv.toObject();
        const QString rawPath = fo.value("path").toString();
        const QString expectedSha = fo.value("sha256").toString().trimmed().toLower();
        QString normPath;
        if (!ContentArchiveReader::isSafeZipEntryPath(rawPath, &normPath)) {
            rep.hasUnsafeEntries = true;
            rep.errorMessage = "Unsafe path inside manifest: " + rawPath;
            return rep;
        }
        if (!shaRx.match(expectedSha).hasMatch()) {
            rep.errorMessage = QString("Missing or invalid SHA-256 checksum in manifest for '%1'.").arg(normPath);
            return rep;
        }
        if (manifestSeen.contains(normPath)) {
            rep.errorMessage = QString("Duplicate manifest file entry '%1'.").arg(normPath);
            return rep;
        }
        manifestSeen.insert(normPath);

        const auto r = ContentArchiveReader::readZipEntry(archivePath, normPath, 512LL * 1024 * 1024);
        if (!r.ok) {
            rep.errorMessage = QString("Missing or corrupt entry '%1': %2").arg(normPath, r.error);
            return rep;
        }
        if (fo.contains("size") && fo.value("size").toVariant().toLongLong() != r.data.size()) {
            rep.errorMessage = QString("Byte size mismatch for '%1' (archive corrupted or tampered).").arg(normPath);
            return rep;
        }
        const QString actualSha = QString::fromLatin1(QCryptographicHash::hash(r.data, QCryptographicHash::Sha256).toHex());
        if (actualSha != expectedSha) {
            rep.errorMessage = QString("SHA-256 checksum mismatch for '%1' (archive corrupted or tampered).").arg(normPath);
            return rep;
        }
        ++rep.verifiedFiles;

        if (normPath.endsWith("/level.dat") || normPath == "payload/world/level.dat") {
            const auto lvl = ContentArchiveReader::parseLevelDatBytes(r.data);
            if (lvl.valid) {
                rep.hasLevelDat = true;
                rep.worldDataVersion = lvl.dataVersion;
                rep.worldVersionName = lvl.versionName;
            }
        }
    }

    // Reject any unlisted extra file present in the ZIP that was not covered by backup-manifest.json!
    for (const QString& zipEntry : zipFileEntries) {
        if (!manifestSeen.contains(zipEntry)) {
            rep.hasUnsafeEntries = true;
            rep.errorMessage = QString("Archive contains unverified file not listed in backup-manifest.json: '%1'.").arg(zipEntry);
            return rep;
        }
    }

    rep.valid = true;
    return rep;
}

BackupRestoreResult BackupService::restoreBackupSync(const QString& backupIdOrArchivePath,
                                                     const BackupRestoreOptions& opts) {
    BackupRestoreResult res;
    QString taskId;
    if (m_taskManager) {
        taskId = m_taskManager->registerTask(
            "Restore Backup Archive",
            AppTaskType::Restore,
            opts.newTargetName.isEmpty() ? QFileInfo(backupIdOrArchivePath).fileName() : opts.newTargetName,
            "Verifying backup integrity...",
            AppTaskState::Running);
    }
    struct RestoreTaskGuard {
        TaskManager* tm = nullptr;
        QString tid;
        const BackupRestoreResult* res = nullptr;
        ~RestoreTaskGuard() {
            if (!tm || tid.isEmpty() || !res) return;
            if (res->ok) {
                tm->finishTask(tid, AppTaskState::Completed,
                               res->summary.isEmpty() ? QStringLiteral("Backup restored") : res->summary);
            } else {
                tm->finishTask(tid, AppTaskState::Failed, "Restore failed", res->errorMessage);
            }
        }
    } taskGuard{m_taskManager, taskId, &res};
    QString archivePath = backupIdOrArchivePath;
    if (const auto* rec = findById(backupIdOrArchivePath)) {
        archivePath = rec->archivePath;
    }

    // 1. Always verify full archive integrity & safety BEFORE touching destination files (§16)!
    const auto ver = verifyBackupArchive(archivePath);
    if (!ver.valid) {
        res.errorMessage = "Backup verification failed before restore: " + ver.errorMessage;
        return res;
    }

    auto extractWithRollback = [&](const QString& destDir, const QString& stripPrefix, bool isOverwrite) -> bool {
        QString rollbackDir;
        QString restoreJournalPath;
        if (isOverwrite && QDir(destDir).exists()) {
            const QString tok = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
            rollbackDir = destDir + ".hiko-rollback-" + tok;
            QString cpErr;
            if (!copyDirectoryRecursiveNoSymlinks(destDir, rollbackDir, &cpErr)) {
                res.errorMessage = "Failed creating pre-restore rollback snapshot: " + cpErr;
                return false;
            }
            const QString bDest = effectiveDestinationDir();
            if (!bDest.isEmpty()) {
                QDir().mkpath(bDest);
                restoreJournalPath = QDir(bDest).filePath(".restore-journal-" + tok + ".json");
                QJsonObject rj;
                rj["destDir"] = destDir;
                rj["rollbackDir"] = rollbackDir;
                QSaveFile rjf(restoreJournalPath);
                if (rjf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    rjf.write(QJsonDocument(rj).toJson(QJsonDocument::Compact));
                    rjf.commit();
                }
            }
            QDir(destDir).removeRecursively();
        }
        QDir().mkpath(destDir);

        QString extErr;
        bool ok = ContentArchiveReader::extractZipSafely(
            archivePath, destDir, stripPrefix, 50000, 2LL * 1024 * 1024 * 1024, &extErr);
        if (ok && opts.simulateMidRestoreFailure) {
            ok = false;
            extErr = "Simulated mid-restore extraction failure.";
        }
        if (!ok) {
            QDir(destDir).removeRecursively();
            if (!rollbackDir.isEmpty() && QDir(rollbackDir).exists()) {
                QDir().rename(rollbackDir, destDir);
                res.rolledBack = true;
            }
            if (!restoreJournalPath.isEmpty()) QFile::remove(restoreJournalPath);
            res.errorMessage = "Restore failed" + QString(res.rolledBack ? " (rolled back original data intact): " : ": ") + extErr;
            return false;
        }
        if (!rollbackDir.isEmpty()) {
            QDir(rollbackDir).removeRecursively();
        }
        if (!restoreJournalPath.isEmpty()) QFile::remove(restoreJournalPath);
        return true;
    };

    // 2. Scope-specific safe restoration
    if (ver.scope == BackupScope::World && m_profiles) {
        const auto* targetProf = m_profiles->findById(opts.targetProfileOrServerId);
        if (!targetProf) {
            res.errorMessage = "Target client profile required to restore Minecraft world.";
            return res;
        }
        // Check unsafe downgrade when restoring a newer world into an older Minecraft version (§16)
        const int worldRank = parseMcMajorMinorRank(ver.worldVersionName.isEmpty() ? ver.mcVersion : ver.worldVersionName);
        const int targetRank = parseMcMajorMinorRank(targetProf->mcVersion);
        if (!opts.allowUnsafeDowngrade && worldRank > 0 && targetRank > 0 && targetRank < worldRank) {
            res.blockedUnsafeDowngrade = true;
            res.errorMessage = QString("Blocked unsafe world downgrade: backup world is Minecraft %1, target profile is %2.")
                                   .arg(ver.worldVersionName.isEmpty() ? ver.mcVersion : ver.worldVersionName, targetProf->mcVersion);
            return res;
        }
        const QString folderName = sanitizeFileToken(
            opts.newTargetName.isEmpty()
                ? (opts.mode == BackupRestoreMode::OverwriteExisting ? ver.targetName.section('/', -1).trimmed()
                                                                     : (ver.targetName.section('/', -1).trimmed() + "_restored"))
                : opts.newTargetName);
        const QString dst = targetProf->gameDir + "/saves/" + folderName;
        const bool isOw = (opts.mode == BackupRestoreMode::OverwriteExisting);
        if (!isOw && QDir(dst).exists()) {
            const QString uniqueDst = dst + "_" + QDateTime::currentDateTimeUtc().toString("HHmmss");
            if (!extractWithRollback(uniqueDst, "payload/world/", false)) return res;
            res.restoredPath = uniqueDst;
        } else {
            if (!extractWithRollback(dst, "payload/world/", isOw)) return res;
            res.restoredPath = dst;
        }
        res.ok = true;
        res.restoredId = targetProf->id;
        res.summary = QString("Restored world into '%1' at %2.").arg(targetProf->name, res.restoredPath);
        return res;
    }

    if (ver.scope == BackupScope::ClientProfile && m_profiles) {
        if (opts.mode == BackupRestoreMode::OverwriteExisting) {
            const auto* existing = m_profiles->findById(opts.targetProfileOrServerId);
            if (!existing) {
                res.errorMessage = "Existing profile not found for overwrite restoration.";
                return res;
            }
            if (m_isProfileRunningFn && m_isProfileRunningFn(existing->id)) {
                res.errorMessage = "Close the running Minecraft session for this profile before overwriting its files.";
                return res;
            }
            if (!extractWithRollback(existing->gameDir, "payload/", true)) return res;
            QFile::remove(existing->gameDir + "/profile-meta.json");
            res.ok = true;
            res.restoredId = existing->id;
            res.restoredPath = existing->gameDir;
            res.summary = QString("Restored profile '%1' cleanly.").arg(existing->name);
            return res;
        } else {
            // Safe non-destructive default: create a brand-new independent profile!
            const auto metaR = ContentArchiveReader::readZipEntry(archivePath, "payload/profile-meta.json", 1024 * 1024);
            const auto meta = metaR.ok ? QJsonDocument::fromJson(metaR.data).object() : QJsonObject{};
            GameProfile np;
            np.name = opts.newTargetName.trimmed().isEmpty()
                          ? (ver.targetName + " (Restored)")
                          : opts.newTargetName.trimmed();
            np.mcVersion = meta.value("mcVersion").toString(ver.mcVersion.isEmpty() ? QStringLiteral("1.21.4") : ver.mcVersion);
            np.loader = static_cast<LoaderType>(meta.value("loader").toInt(static_cast<int>(ver.loader)));
            np.loaderVersion = meta.value("loaderVersion").toString();
            np.minRamMb = meta.value("minRamMb").toInt(1024);
            np.maxRamMb = meta.value("maxRamMb").toInt(2048);
            QString createErr;
            const QString newId = m_profiles->createProfile(np, &createErr);
            if (newId.isEmpty()) {
                res.errorMessage = "Failed creating restored profile: " + createErr;
                return res;
            }
            const auto* created = m_profiles->findById(newId);
            if (!extractWithRollback(created->gameDir, "payload/", false)) {
                m_profiles->deleteProfile(newId, true);
                return res;
            }
            QFile::remove(created->gameDir + "/profile-meta.json");
            res.ok = true;
            res.restoredId = newId;
            res.restoredPath = created->gameDir;
            res.summary = QString("Restored into new independent profile '%1'.").arg(created->name);
            return res;
        }
    }

    if ((ver.scope == BackupScope::DedicatedServer || ver.scope == BackupScope::ServerWorld) && m_servers) {
        if (opts.mode == BackupRestoreMode::OverwriteExisting) {
            const auto* existing = m_servers->findById(opts.targetProfileOrServerId);
            if (!existing) {
                res.errorMessage = "Existing dedicated server not found for overwrite restoration.";
                return res;
            }
            if (m_serverProcMgr && m_serverProcMgr->isServerRunningOrBusy(existing->id)) {
                res.errorMessage = "Stop the running dedicated server before overwriting its files.";
                return res;
            }
            const QString dst = (ver.scope == BackupScope::ServerWorld)
                                    ? (existing->runtimeDir + "/" + existing->worldName)
                                    : existing->runtimeDir;
            const QString prefix = (ver.scope == BackupScope::ServerWorld) ? "payload/world/" : "payload/";
            if (!extractWithRollback(dst, prefix, true)) return res;
            QFile::remove(existing->runtimeDir + "/server-meta.json");
            res.ok = true;
            res.restoredId = existing->id;
            res.restoredPath = dst;
            res.summary = QString("Restored server '%1' cleanly.").arg(existing->name);
            return res;
        } else {
            // Non-destructive default: create a brand-new independent dedicated server!
            const auto metaR = ContentArchiveReader::readZipEntry(archivePath, "payload/server-meta.json", 1024 * 1024);
            const auto meta = metaR.ok ? QJsonDocument::fromJson(metaR.data).object() : QJsonObject{};
            DedicatedServerRecord ns;
            ns.name = opts.newTargetName.trimmed().isEmpty()
                          ? (ver.targetName + " (Restored)")
                          : opts.newTargetName.trimmed();
            ns.mcVersion = meta.value("mcVersion").toString(ver.mcVersion.isEmpty() ? QStringLiteral("1.21.4") : ver.mcVersion);
            ns.loader = static_cast<LoaderType>(meta.value("loader").toInt(static_cast<int>(ver.loader)));
            ns.loaderVersion = meta.value("loaderVersion").toString();
            ns.minRamMb = meta.value("minRamMb").toInt(1024);
            ns.maxRamMb = meta.value("maxRamMb").toInt(2048);
            ns.worldName = meta.value("worldName").toString("world");
            ns.port = meta.value("port").toInt(25565);
            ns.networkMode = ServerNetworkMode::Localhost; // Always restore safely on loopback!
            ns.bindAddress = "127.0.0.1";
            QString createErr;
            const QString newId = m_servers->createServer(ns, &createErr);
            if (newId.isEmpty()) {
                res.errorMessage = "Failed creating restored dedicated server: " + createErr;
                return res;
            }
            const auto* created = m_servers->findById(newId);
            const QString dst = (ver.scope == BackupScope::ServerWorld)
                                    ? (created->runtimeDir + "/" + created->worldName)
                                    : created->runtimeDir;
            const QString prefix = (ver.scope == BackupScope::ServerWorld) ? "payload/world/" : "payload/";
            if (!extractWithRollback(dst, prefix, false)) {
                m_servers->deleteServer(newId, true);
                return res;
            }
            QFile::remove(created->runtimeDir + "/server-meta.json");
            res.ok = true;
            res.restoredId = newId;
            res.restoredPath = dst;
            res.summary = QString("Restored into new independent server '%1'.").arg(created->name);
            return res;
        }
    }

    if (ver.scope == BackupScope::LocalSkins && m_paths) {
        if (!extractWithRollback(m_paths->skinsDir(), "payload/skins/", false)) return res;
        res.ok = true;
        res.restoredPath = m_paths->skinsDir();
        res.summary = "Restored custom local skin PNG files.";
        return res;
    }

    if (ver.scope == BackupScope::Presets && m_paths) {
        const QString pDir = m_paths->rootDir() + "/presets";
        if (!extractWithRollback(pDir, "payload/presets/", false)) return res;
        res.ok = true;
        res.restoredPath = pDir;
        res.summary = "Restored launcher presets.";
        return res;
    }

    res.errorMessage = "Unsupported restore scope.";
    return res;
}

bool BackupService::deleteBackup(const QString& backupId, bool deleteArchiveFile, QString* errorOut) {
    int idx = -1;
    for (int i = 0; i < m_backups.size(); ++i) {
        if (m_backups[i].id == backupId) { idx = i; break; }
    }
    if (idx < 0) {
        if (errorOut) *errorOut = "Backup record not found.";
        return false;
    }
    const QString path = m_backups[idx].archivePath;
    if (m_db && m_db->isOpen()) {
        QSqlQuery q(m_db->connection());
        q.prepare("DELETE FROM backups WHERE id = ?");
        q.addBindValue(backupId);
        if (!q.exec()) {
            if (errorOut) *errorOut = "Failed deleting backup record from SQLite: " + q.lastError().text();
            return false;
        }
    }
    if (deleteArchiveFile && !path.isEmpty() && QFileInfo::exists(path)) {
        // Strictly restrict archive deletion to verified .hikobackup.zip non-symlinks inside effectiveDestinationDir() (HIKO-SEC-005)
        const QString destDir = effectiveDestinationDir();
        const QFileInfo fi(path);
        const bool safeArchive = !fi.isSymLink()
                                 && fi.isFile()
                                 && fi.fileName().endsWith(QStringLiteral(".hikobackup.zip"), Qt::CaseInsensitive)
                                 && !destDir.isEmpty()
                                 && DataPaths::isPathStrictlyInside(destDir, path);
        if (safeArchive) {
            QFile::remove(path);
        } else {
            emit logMessage(LogSeverity::Warning, "Backups",
                            QString("Refused deleting file outside managed backup directory during cleanup: %1").arg(path));
        }
    }
    m_backups.removeAt(idx);
    emit backupsChanged();
    return true;
}

} // namespace hiko
