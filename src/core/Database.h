#pragma once

#include <QSqlDatabase>
#include <QString>

namespace hiko {

// Versioned SQLite database wrapper for hikoLauncher structured metadata (§6).
// Never silently deletes or recreates a failing/corrupt database.
class Database {
public:
    static constexpr int kCurrentSchemaVersion = 13;

    Database() = default;
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    bool open(const QString& dbFilePath, QString* errorOut = nullptr);
    void close();

    bool isOpen() const { return m_isOpen; }
    QString databasePath() const { return m_dbPath; }
    QString lastError() const { return m_lastError; }
    int schemaVersion() const { return m_schemaVersion; }

    QSqlDatabase connection() const;

    // Transactional helpers
    bool beginTransaction();
    bool commitTransaction();
    void rollbackTransaction();

    // Key-value metadata helpers (metadata_state & app_relations)
    QString getMetadataValue(const QString& key, const QString& fallback = QString()) const;
    bool setMetadataValue(const QString& key, const QString& value);

    QString getRelationValue(const QString& key, const QString& fallback = QString()) const;
    bool setRelationValue(const QString& key, const QString& value);

private:
    bool runMigrations(QString* errorOut);
    bool applyMigrationV1(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV2(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV3(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV4(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV5(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV6(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV7(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV8(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV9(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV10(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV11(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV12(QSqlDatabase& db, QString* errorOut);
    bool applyMigrationV13(QSqlDatabase& db, QString* errorOut);

    QString m_connectionName;
    QString m_dbPath;
    QString m_lastError;
    int m_schemaVersion = 0;
    bool m_isOpen = false;
};

} // namespace hiko
