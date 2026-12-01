#include "Database.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace hiko {

Database::~Database() {
    close();
}

bool Database::open(const QString& dbFilePath, QString* errorOut) {
    close();
    m_lastError.clear();
    m_dbPath = dbFilePath;

    if (dbFilePath.trimmed().isEmpty()) {
        m_lastError = "Database path is empty.";
        if (errorOut) *errorOut = m_lastError;
        return false;
    }

    const QFileInfo fi(dbFilePath);
    if (fi.exists() && fi.isDir()) {
        m_lastError = "Database path points to a directory instead of a file: " + dbFilePath;
        if (errorOut) *errorOut = m_lastError;
        return false;
    }

    QDir parentDir = fi.dir();
    if (!parentDir.exists() && !QDir().mkpath(parentDir.absolutePath())) {
        m_lastError = "Unable to create database directory: " + parentDir.absolutePath();
        if (errorOut) *errorOut = m_lastError;
        return false;
    }

    m_connectionName = "hiko-db-" + QUuid::createUuid().toString(QUuid::Id128);
    bool openOk = true;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", m_connectionName);
        db.setDatabaseName(dbFilePath);

        if (!db.open()) {
            m_lastError = "Failed to open SQLite database: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            openOk = false;
        } else {
            // Integrity check (never silently deletes or recreates corrupt files)
            QSqlQuery q(db);
            if (!q.exec("PRAGMA quick_check;") || !q.next() ||
                q.value(0).toString().compare("ok", Qt::CaseInsensitive) != 0) {
                const QString checkRes = q.isValid() ? q.value(0).toString() : q.lastError().text();
                m_lastError = QString("SQLite integrity check failed (%1). Existing database file was preserved without modification.").arg(checkRes);
                if (errorOut) *errorOut = m_lastError;
                openOk = false;
            } else {
                q.exec("PRAGMA foreign_keys = ON;");
                q.exec("PRAGMA journal_mode = WAL;");
                q.exec("PRAGMA busy_timeout = 3000;");
            }
        }
    }

    if (!openOk) {
        close();
        return false;
    }

    if (!runMigrations(errorOut)) {
        close();
        return false;
    }

    m_isOpen = true;
    return true;
}

void Database::close() {
    m_isOpen = false;
    if (!m_connectionName.isEmpty()) {
        {
            QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
            if (db.isOpen()) db.close();
        }
        QSqlDatabase::removeDatabase(m_connectionName);
        m_connectionName.clear();
    }
}

QSqlDatabase Database::connection() const {
    if (m_connectionName.isEmpty()) return QSqlDatabase();
    return QSqlDatabase::database(m_connectionName, false);
}

bool Database::beginTransaction() {
    auto db = connection();
    return db.isOpen() && db.transaction();
}

bool Database::commitTransaction() {
    auto db = connection();
    return db.isOpen() && db.commit();
}

void Database::rollbackTransaction() {
    auto db = connection();
    if (db.isOpen()) db.rollback();
}

bool Database::runMigrations(QString* errorOut) {
    QSqlDatabase db = connection();
    QSqlQuery q(db);

    if (!q.exec("CREATE TABLE IF NOT EXISTS schema_migrations ("
                "version INTEGER PRIMARY KEY, "
                "applied_at TEXT NOT NULL)")) {
        m_lastError = "Failed to initialize schema_migrations table: " + q.lastError().text();
        if (errorOut) *errorOut = m_lastError;
        return false;
    }

    int currentVer = 0;
    if (q.exec("SELECT COALESCE(MAX(version), 0) FROM schema_migrations") && q.next()) {
        currentVer = q.value(0).toInt();
    } else {
        m_lastError = "Failed to query schema version: " + q.lastError().text();
        if (errorOut) *errorOut = m_lastError;
        return false;
    }

    if (currentVer > kCurrentSchemaVersion) {
        m_lastError = QString("Database schema version %1 is newer than supported version %2. Refusing to overwrite database.")
                          .arg(currentVer).arg(kCurrentSchemaVersion);
        if (errorOut) *errorOut = m_lastError;
        return false;
    }

    if (currentVer < 1) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v1 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV1(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(1);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v1 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v1 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 1;
    }

    m_schemaVersion = currentVer;
    return true;
}

bool Database::applyMigrationV1(QSqlDatabase& db, QString* errorOut) {
    const QStringList ddl = {
        R"(
        CREATE TABLE IF NOT EXISTS profiles (
            id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            mc_version TEXT NOT NULL,
            loader_type INTEGER NOT NULL DEFAULT 0,
            loader_version TEXT NOT NULL DEFAULT '',
            origin INTEGER NOT NULL DEFAULT 0,
            version_category INTEGER NOT NULL DEFAULT 0,
            icon_key TEXT NOT NULL DEFAULT 'cube',
            custom_icon_path TEXT NOT NULL DEFAULT '',
            cover_key TEXT NOT NULL DEFAULT 'vanilla_plains',
            custom_cover_path TEXT NOT NULL DEFAULT '',
            source_metadata TEXT NOT NULL DEFAULT '',
            description TEXT NOT NULL DEFAULT '',
            game_dir TEXT NOT NULL,
            install_state INTEGER NOT NULL DEFAULT 0,
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL,
            last_played_at TEXT,
            use_global_java INTEGER NOT NULL DEFAULT 1,
            java_path TEXT NOT NULL DEFAULT '',
            use_global_memory INTEGER NOT NULL DEFAULT 1,
            min_ram_mb INTEGER NOT NULL DEFAULT 1024,
            max_ram_mb INTEGER NOT NULL DEFAULT 4096,
            custom_jvm_args TEXT NOT NULL DEFAULT '',
            account_override_id TEXT NOT NULL DEFAULT '',
            enable_gamemode INTEGER NOT NULL DEFAULT 0,
            enable_mangohud INTEGER NOT NULL DEFAULT 0,
            window_width TEXT NOT NULL DEFAULT '1280',
            window_height TEXT NOT NULL DEFAULT '720',
            start_maximized INTEGER NOT NULL DEFAULT 0
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_profiles_updated ON profiles(updated_at DESC)",
        R"(
        CREATE TABLE IF NOT EXISTS mc_versions (
            id TEXT PRIMARY KEY,
            type TEXT NOT NULL,
            url TEXT NOT NULL,
            release_time TEXT NOT NULL,
            updated_time TEXT NOT NULL,
            sha1 TEXT NOT NULL,
            compliance_level INTEGER NOT NULL DEFAULT 0,
            sort_order INTEGER NOT NULL
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_mc_versions_order ON mc_versions(sort_order ASC)",
        "CREATE TABLE IF NOT EXISTS metadata_state (key TEXT PRIMARY KEY, value TEXT NOT NULL)",
        "CREATE TABLE IF NOT EXISTS app_relations (key TEXT PRIMARY KEY, value TEXT NOT NULL)"
    };

    QSqlQuery q(db);
    for (const QString& sql : ddl) {
        if (!q.exec(sql)) {
            m_lastError = "Schema migration v1 failed: " + q.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
    }
    return true;
}

QString Database::getMetadataValue(const QString& key, const QString& fallback) const {
    if (!m_isOpen) return fallback;
    QSqlQuery q(connection());
    q.prepare("SELECT value FROM metadata_state WHERE key = ?");
    q.addBindValue(key);
    if (q.exec() && q.next()) return q.value(0).toString();
    return fallback;
}

static QString nonNull(const QString& s) {
    return s.isNull() ? QStringLiteral("") : s;
}

bool Database::setMetadataValue(const QString& key, const QString& value) {
    if (!m_isOpen) return false;
    QSqlQuery q(connection());
    q.prepare("INSERT INTO metadata_state(key, value) VALUES (?, ?) "
              "ON CONFLICT(key) DO UPDATE SET value = excluded.value");
    q.addBindValue(nonNull(key));
    q.addBindValue(nonNull(value));
    return q.exec();
}

QString Database::getRelationValue(const QString& key, const QString& fallback) const {
    if (!m_isOpen) return fallback;
    QSqlQuery q(connection());
    q.prepare("SELECT value FROM app_relations WHERE key = ?");
    q.addBindValue(key);
    if (q.exec() && q.next()) return q.value(0).toString();
    return fallback;
}

bool Database::setRelationValue(const QString& key, const QString& value) {
    if (!m_isOpen) return false;
    QSqlQuery q(connection());
    q.prepare("INSERT INTO app_relations(key, value) VALUES (?, ?) "
              "ON CONFLICT(key) DO UPDATE SET value = excluded.value");
    q.addBindValue(nonNull(key));
    q.addBindValue(nonNull(value));
    return q.exec();
}

} // namespace hiko
