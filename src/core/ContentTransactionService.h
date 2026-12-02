#pragma once

#include "ContentInstallService.h"
#include "DependencyModels.h"
#include "DownloadManager.h"

#include <QObject>
#include <QSet>

namespace hiko {

struct ContentTransactionPlan {
    QString profileId;
    QString summaryLabel;
    QVector<PlannedContentAction> actions;
    bool allowReplaceExistingCollision = false;
    QList<QPair<QByteArray, QByteArray>> extraHeaders;
};

struct ContentTransactionResult {
    bool ok = false;
    bool cancelled = false;
    bool rolledBack = false;
    QString transactionId;
    QString profileId;
    int installedCount = 0;
    int updatedCount = 0;
    int enabledCount = 0;
    QStringList installedRelativePaths;
    QStringList replacedOldRelativePaths;
    QStringList notes;
    QString errorMessage;
};

struct TransactionRecoveryReport {
    QString transactionId;
    QString profileId;
    QString previousPhase;
    bool recoveredRollback = false;
    int restoredFiles = 0;
    int removedPartialFiles = 0;
    QString message;
};

// Reusable staged, journaled, rollback-capable multi-file content transaction engine (§11).
// Powers BOTH automatic dependency installation AND individual / bulk content updates.
// Never relies on SQLite transactions for filesystem atomicity; maintains explicit persistent
// journals and backups for deterministic rollback and startup crash recovery.
class ContentTransactionService : public QObject {
    Q_OBJECT
public:
    ContentTransactionService(Database* db,
                              const DataPaths* paths,
                              ProfileRepository* profileRepo,
                              InstalledContentService* contentService,
                              ContentInstallService* installService,
                              QObject* parent = nullptr);

    bool isBusy() const { return m_active; }
    bool isProfileLocked(const QString& profileId) const { return m_lockedProfiles.contains(profileId); }

    // Start async multi-file download -> validate -> revalidate -> journaled commit -> attribute.
    bool startTransaction(const ContentTransactionPlan& plan,
                          bool offlineMode = false,
                          QString* immediateErrorOut = nullptr);

    // Deterministic local-staged transaction entry point (for offline tests & fault-injection verification).
    // stagedFilesByIndex maps action index -> pre-existing local file path to copy into staging.
    bool executeLocalStagedTransaction(const ContentTransactionPlan& plan,
                                       const QHash<int, QString>& stagedSourceFilesByActionIndex,
                                       ContentTransactionResult* resultOut = nullptr);

    void cancelActiveTransaction();

    // Scan <dataRoot>/cache/journals/ on startup and recover any interrupted operations cleanly.
    QVector<TransactionRecoveryReport> recoverInterruptedTransactions();

    // Test-only fault-injection hook: fail filesystem commit right after step N (-1 = disabled).
    void setTestFailAfterStep(int stepIndex) { m_testFailAfterStep = stepIndex; }

signals:
    void transactionStarted(const QString& transactionId, const QString& profileId, const QString& label);
    void transactionProgress(const QString& label, const DownloadBatchProgress& progress);
    void transactionFinished(const ContentTransactionResult& result);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    struct JournalOp {
        QString opKind; // "install_new", "replace_existing", "enable_disabled"
        int actionIndex = -1;
        LocalContentType localType = LocalContentType::Mod;
        QString worldFolder;
        QString fileName;
        QString stagePath;
        QString targetDir;
        QString targetPath;
        QString backupPath;
        QString oldAbsPath;
        QString oldRelativePath;
        QString newRelativePath;
        bool preserveDisabled = false;
        QString expectedSha1;
        QString expectedSha512;
        qint64 expectedSize = -1;
        ProviderId providerId = ProviderId::Modrinth;
        QString projectId;
        QString versionId;
        QString sourceUrl;
        bool movedOldToBackup = false;
        bool publishedNew = false;
        bool enabledRenamed = false;
    };

    struct JournalState {
        QString transactionId;
        QString profileId;
        QString summaryLabel;
        QString phase; // "Staging", "Validated", "Committing", "Committed", "RollingBack", "RolledBack", "Failed"
        QString stagingDir;
        QString backupDir;
        QString journalFilePath;
        bool allowReplaceCollision = false;
        QVector<JournalOp> ops;
    };

    bool prepareJournalOps(const ContentTransactionPlan& plan,
                           JournalState* journalOut,
                           QString* errorOut);
    bool writeJournalFile(const JournalState& j, QString* errorOut = nullptr) const;
    static bool readJournalFile(const QString& path, JournalState* out);
    void onDownloadsFinished(const DownloadBatchResult& dlRes);
    ContentTransactionResult validateAndCommit(JournalState& j);
    bool rollbackJournal(JournalState& j, int* restoredOut = nullptr, int* removedOut = nullptr);
    void cleanupJournalArtifacts(const JournalState& j);
    static bool atomicMoveOrCopyReplace(const QString& src, const QString& dst, QString* errorOut = nullptr);

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    ProfileRepository* m_profileRepo = nullptr;
    InstalledContentService* m_contentService = nullptr;
    ContentInstallService* m_installService = nullptr;
    DownloadManager m_downloader;

    bool m_active = false;
    QSet<QString> m_lockedProfiles;
    JournalState m_activeJournal;
    ContentTransactionPlan m_activePlan;
    int m_testFailAfterStep = -1;
};

} // namespace hiko
