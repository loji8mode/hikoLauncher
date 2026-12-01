#pragma once

#include "DataPaths.h"
#include "Database.h"
#include "Models.h"

#include <QObject>
#include <QThread>
#include <QVector>
#include <atomic>

namespace hiko {

struct ParsedJavaVersion {
    bool valid = false;
    int major = 0;
    int minor = 0;
    int patch = 0;
    QString raw;
};

// Real Linux Java runtime discovery, executable probing, SQLite caching,
// managed runtime removal, and Minecraft compatibility selection (Milestone 2.1).
// Informed by Prism Launcher's GPL-3.0-only Java detection and compatibility architecture.
class JavaRuntimeService : public QObject {
    Q_OBJECT
public:
    explicit JavaRuntimeService(Database* db, const DataPaths* paths, QObject* parent = nullptr);
    ~JavaRuntimeService() override;

    // Pure parsing & compatibility helpers (unit-tested directly)
    static ParsedJavaVersion parseJavaVersionString(const QString& versionStr);
    static bool parseJavaProbeOutput(const QByteArray& output,
                                     QString* versionOut,
                                     QString* vendorOut,
                                     QString* archOut);
    static JavaRuntime probeExecutable(const QString& executablePath,
                                       JavaOrigin origin = JavaOrigin::SystemDetected,
                                       int timeoutMs = 3000);
    static QVector<JavaRuntime> deduplicateRuntimes(const QVector<JavaRuntime>& input);
    static bool isRuntimeCompatibleWithRequirement(const JavaRuntime& runtime,
                                                   const MinecraftJavaRequirement& req);
    static JavaSelectionResult selectJavaForProfile(const GameProfile& profile,
                                                    const GlobalSettings& settings,
                                                    const QVector<JavaRuntime>& runtimes,
                                                    const MinecraftJavaRequirement& req);

    // Load cached runtimes from SQLite (fast startup without blocking UI)
    bool loadFromDatabase();

    // Non-blocking background discovery & validation on Linux
    void startAsyncScan();
    void cancelScan();
    bool isScanning() const { return m_scanning; }

    // Synchronous scan (used by headless unit tests)
    void scanNow(const QStringList& extraSearchDirs = {});

    const QVector<JavaRuntime>& runtimes() const { return m_runtimes; }
    QVector<JavaRuntime>& runtimes() { return m_runtimes; }
    const JavaRuntime* findById(const QString& id) const;
    const JavaRuntime* findByPath(const QString& path) const;

    // Manual & managed operations
    bool addManualRuntime(const QString& executablePath, QString* errorOut = nullptr);
    bool registerManagedRuntime(const QString& executablePath, QString* errorOut = nullptr);
    bool removeManagedRuntime(const QString& runtimeId, QString* errorOut = nullptr);
    bool removeManualRuntime(const QString& runtimeId, QString* errorOut = nullptr);
    JavaRuntime testRuntime(const QString& executablePath);
    void applyDefaultFlag(const QString& defaultJavaPath);

signals:
    void runtimesChanged();
    void scanStarted();
    void scanFinished(int validCount, int totalCount);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    struct CandidateEntry {
        QString path;
        JavaOrigin origin;
    };

    QVector<CandidateEntry> collectDiscoveryCandidates(const QStringList& extraSearchDirs = {}) const;
    void commitScanResults(const QVector<JavaRuntime>& probed);
    bool saveAllToDatabase();

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    QVector<JavaRuntime> m_runtimes;
    QString m_defaultJavaPath;

    QThread* m_scanThread = nullptr;
    std::atomic<bool> m_cancelFlag{false};
    bool m_scanning = false;
};

} // namespace hiko
