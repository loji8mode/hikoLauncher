#pragma once

#include "DataPaths.h"
#include "Database.h"
#include "ServerModels.h"

#include <QObject>
#include <QVector>

namespace hiko {

// Authoritative SQLite repository for independent local dedicated servers (Milestone 4.0B, §10).
// Preserves stable server UUIDs so renaming never moves or breaks files on disk.
class ServerRepository : public QObject {
    Q_OBJECT
public:
    explicit ServerRepository(Database* db, const DataPaths* paths, QObject* parent = nullptr);

    bool loadAll(QString* errorOut = nullptr);
    const QVector<DedicatedServerRecord>& servers() const { return m_servers; }
    QVector<DedicatedServerRecord>& servers() { return m_servers; }

    DedicatedServerRecord* findById(const QString& serverId);
    const DedicatedServerRecord* findById(const QString& serverId) const;
    DedicatedServerRecord* findByRuntimeDir(const QString& runtimeDir);

    QString createServer(const DedicatedServerRecord& input, QString* errorOut = nullptr);
    bool updateServer(const DedicatedServerRecord& updated, QString* errorOut = nullptr);
    bool renameServer(const QString& serverId, const QString& newName, QString* errorOut = nullptr);
    bool setInstallState(const QString& serverId, ServerInstallState state, QString* errorOut = nullptr);
    bool markEulaAccepted(const QString& serverId, bool accepted, QString* errorOut = nullptr);
    bool markLastLaunched(const QString& serverId, QString* errorOut = nullptr);
    QString duplicateServer(const QString& serverId, const QString& newName = QString(), QString* errorOut = nullptr);
    bool deleteServer(const QString& serverId, bool deleteLocalFiles, QString* errorOut = nullptr);

    // Recover any interrupted installations from an unexpected shutdown (marks Failed so never falsely usable, §24).
    int recoverInterruptedInstallations();

signals:
    void serversChanged();
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    void populateDerivedPaths(DedicatedServerRecord& rec) const;

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    QVector<DedicatedServerRecord> m_servers;
};

} // namespace hiko
