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

    if (currentVer < 2) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v2 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV2(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(2);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v2 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v2 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 2;
    }

    if (currentVer < 3) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v3 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV3(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(3);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v3 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v3 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 3;
    }

    if (currentVer < 4) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v4 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV4(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(4);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v4 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v4 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 4;
    }

    if (currentVer < 5) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v5 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV5(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(5);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v5 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v5 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 5;
    }

    if (currentVer < 6) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v6 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV6(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(6);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v6 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v6 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 6;
    }

    if (currentVer < 7) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v7 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV7(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(7);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v7 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v7 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 7;
    }

    if (currentVer < 8) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v8 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV8(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(8);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v8 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v8 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 8;
    }

    if (currentVer < 9) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v9 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV9(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(9);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v9 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v9 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 9;
    }

    if (currentVer < 10) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v10 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV10(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(10);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v10 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v10 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 10;
    }

    if (currentVer < 11) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v11 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV11(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(11);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v11 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v11 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 11;
    }

    if (currentVer < 12) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v12 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV12(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(12);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v12 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v12 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 12;
    }

    if (currentVer < 13) {
        if (!db.transaction()) {
            m_lastError = "Failed to start schema v13 migration transaction: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        if (!applyMigrationV13(db, errorOut)) {
            db.rollback();
            return false;
        }
        QSqlQuery mark(db);
        mark.prepare("INSERT INTO schema_migrations(version, applied_at) VALUES (?, ?)");
        mark.addBindValue(13);
        mark.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        if (!mark.exec()) {
            m_lastError = "Failed to record schema v13 migration: " + mark.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            db.rollback();
            return false;
        }
        if (!db.commit()) {
            m_lastError = "Failed to commit schema v13 migration: " + db.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        currentVer = 13;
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

static bool tableHasColumn(QSqlDatabase& db, const QString& tableName, const QString& columnName) {
    QSqlQuery q(db);
    if (!q.exec(QString("PRAGMA table_info(%1)").arg(tableName))) return false;
    while (q.next()) {
        if (q.value(1).toString().compare(columnName, Qt::CaseInsensitive) == 0) return true;
    }
    return false;
}

bool Database::applyMigrationV2(QSqlDatabase& db, QString* errorOut) {
    const QStringList ddl = {
        R"(
        CREATE TABLE IF NOT EXISTS accounts (
            id TEXT PRIMARY KEY,
            username TEXT NOT NULL,
            account_type INTEGER NOT NULL DEFAULT 0,
            is_default INTEGER NOT NULL DEFAULT 0,
            avatar_color TEXT NOT NULL DEFAULT '#72D6A0',
            avatar_path TEXT NOT NULL DEFAULT '',
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL,
            last_used_at TEXT
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_accounts_created ON accounts(created_at ASC)",
        R"(
        CREATE TABLE IF NOT EXISTS java_runtimes (
            id TEXT PRIMARY KEY,
            executable_path TEXT NOT NULL UNIQUE,
            canonical_path TEXT NOT NULL DEFAULT '',
            version_string TEXT NOT NULL DEFAULT '',
            major_version INTEGER NOT NULL DEFAULT 0,
            minor_version INTEGER NOT NULL DEFAULT 0,
            patch_version INTEGER NOT NULL DEFAULT 0,
            vendor TEXT NOT NULL DEFAULT '',
            arch TEXT NOT NULL DEFAULT '',
            origin INTEGER NOT NULL DEFAULT 0,
            validation_status INTEGER NOT NULL DEFAULT 5,
            status_message TEXT NOT NULL DEFAULT '',
            last_checked_at TEXT NOT NULL DEFAULT ''
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_java_major ON java_runtimes(major_version DESC)",
        R"(
        CREATE TABLE IF NOT EXISTS mc_version_java_reqs (
            mc_version_id TEXT PRIMARY KEY,
            required_major INTEGER NOT NULL,
            component TEXT NOT NULL DEFAULT '',
            source TEXT NOT NULL DEFAULT 'mojang_package',
            package_sha1 TEXT NOT NULL DEFAULT '',
            fetched_at TEXT NOT NULL
        )
        )"
    };

    QSqlQuery q(db);
    for (const QString& sql : ddl) {
        if (!q.exec(sql)) {
            m_lastError = "Schema migration v2 failed: " + q.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
    }

    // Safe additive columns on existing v1 profiles table (preserves 100% of existing profiles)
    const QList<QPair<QString, QString>> profileAdditions = {
        {"java_override_mode", "INTEGER NOT NULL DEFAULT 0"},
        {"use_global_jvm_args", "INTEGER NOT NULL DEFAULT 1"},
        {"use_global_window", "INTEGER NOT NULL DEFAULT 1"},
        {"fullscreen", "INTEGER NOT NULL DEFAULT 0"},
        {"use_global_perf", "INTEGER NOT NULL DEFAULT 1"}
    };
    for (const auto& col : profileAdditions) {
        if (!tableHasColumn(db, "profiles", col.first)) {
            const QString alterSql = QString("ALTER TABLE profiles ADD COLUMN %1 %2").arg(col.first, col.second);
            if (!q.exec(alterSql)) {
                m_lastError = QString("Schema migration v2 failed adding column %1: %2").arg(col.first, q.lastError().text());
                if (errorOut) *errorOut = m_lastError;
                return false;
            }
        }
    }

    // Backfill java_override_mode from v1 use_global_java / java_path for migrated profiles
    if (!q.exec("UPDATE profiles SET java_override_mode = CASE WHEN use_global_java = 0 AND length(trim(java_path)) > 0 THEN 2 ELSE 0 END WHERE java_override_mode = 0")) {
        m_lastError = "Schema migration v2 backfill failed: " + q.lastError().text();
        if (errorOut) *errorOut = m_lastError;
        return false;
    }

    // Backfill use_global_jvm_args = 0 if a v1 profile already had custom_jvm_args
    if (!q.exec("UPDATE profiles SET use_global_jvm_args = 0 WHERE length(trim(custom_jvm_args)) > 0")) {
        m_lastError = "Schema migration v2 jvm args backfill failed: " + q.lastError().text();
        if (errorOut) *errorOut = m_lastError;
        return false;
    }

    return true;
}

bool Database::applyMigrationV3(QSqlDatabase& db, QString* errorOut) {
    // Additive migration v2 -> v3: persistent installed-content metadata & fingerprint cache
    // prepared for future online providers (Modrinth, CurseForge, etc.). Filesystem remains authoritative.
    const QStringList ddl = {
        R"(
        CREATE TABLE IF NOT EXISTS content_metadata_cache (
            profile_id TEXT NOT NULL,
            content_type INTEGER NOT NULL,
            relative_path TEXT NOT NULL,
            file_size INTEGER NOT NULL DEFAULT 0,
            mtime_ms INTEGER NOT NULL DEFAULT 0,
            sha1 TEXT NOT NULL DEFAULT '',
            sha512 TEXT NOT NULL DEFAULT '',
            metadata_json TEXT NOT NULL DEFAULT '{}',
            icon_cache_path TEXT NOT NULL DEFAULT '',
            provider_id TEXT NOT NULL DEFAULT '',
            project_id TEXT NOT NULL DEFAULT '',
            version_id TEXT NOT NULL DEFAULT '',
            source_url TEXT NOT NULL DEFAULT '',
            updated_at TEXT NOT NULL,
            PRIMARY KEY (profile_id, content_type, relative_path)
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_content_cache_profile ON content_metadata_cache(profile_id, content_type)",
        "CREATE INDEX IF NOT EXISTS idx_content_cache_sha1 ON content_metadata_cache(sha1)"
    };

    QSqlQuery q(db);
    for (const QString& sql : ddl) {
        if (!q.exec(sql)) {
            m_lastError = "Schema migration v3 failed: " + q.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
    }
    return true;
}

bool Database::applyMigrationV4(QSqlDatabase& db, QString* errorOut) {
    // Additive migration v3 -> v4: persistent online content provider API cache,
    // provider enable/priority config, and conservative verified cross-provider identity links.
    // Never stores authentication secrets in provider_api_cache.
    const QStringList ddl = {
        R"(
        CREATE TABLE IF NOT EXISTS provider_api_cache (
            cache_key TEXT PRIMARY KEY,
            provider_id TEXT NOT NULL,
            kind TEXT NOT NULL,
            payload_json TEXT NOT NULL,
            fetched_at_ms INTEGER NOT NULL,
            expires_at_ms INTEGER NOT NULL,
            size_bytes INTEGER NOT NULL DEFAULT 0
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_provider_cache_provider ON provider_api_cache(provider_id, kind)",
        "CREATE INDEX IF NOT EXISTS idx_provider_cache_fetched ON provider_api_cache(fetched_at_ms ASC)",
        R"(
        CREATE TABLE IF NOT EXISTS provider_configs (
            provider_id TEXT PRIMARY KEY,
            enabled INTEGER NOT NULL DEFAULT 1,
            priority INTEGER NOT NULL DEFAULT 1,
            updated_at TEXT NOT NULL
        )
        )",
        R"(
        CREATE TABLE IF NOT EXISTS project_identity_links (
            canonical_key TEXT NOT NULL,
            provider_id TEXT NOT NULL,
            project_id TEXT NOT NULL,
            evidence_type TEXT NOT NULL,
            evidence_value TEXT NOT NULL DEFAULT '',
            created_at TEXT NOT NULL,
            PRIMARY KEY (provider_id, project_id)
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_identity_canonical ON project_identity_links(canonical_key)"
    };

    QSqlQuery q(db);
    for (const QString& sql : ddl) {
        if (!q.exec(sql)) {
            m_lastError = "Schema migration v4 failed: " + q.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
    }
    return true;
}

bool Database::applyMigrationV5(QSqlDatabase& db, QString* errorOut) {
    const QStringList ddl = {
        R"(
        CREATE TABLE IF NOT EXISTS content_pins (
            profile_id TEXT NOT NULL,
            content_type INTEGER NOT NULL,
            relative_path TEXT NOT NULL,
            provider_id TEXT NOT NULL DEFAULT '',
            project_id TEXT NOT NULL DEFAULT '',
            pinned_version_id TEXT NOT NULL DEFAULT '',
            pinned_version_number TEXT NOT NULL DEFAULT '',
            exclude_from_bulk_updates INTEGER NOT NULL DEFAULT 1,
            allowed_channels INTEGER NOT NULL DEFAULT 1,
            updated_at TEXT NOT NULL,
            PRIMARY KEY (profile_id, content_type, relative_path)
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_content_pins_profile ON content_pins(profile_id)",
        R"(
        CREATE TABLE IF NOT EXISTS content_update_cache (
            profile_id TEXT NOT NULL,
            content_type INTEGER NOT NULL,
            relative_path TEXT NOT NULL,
            provider_id TEXT NOT NULL DEFAULT '',
            project_id TEXT NOT NULL DEFAULT '',
            current_version_id TEXT NOT NULL DEFAULT '',
            latest_version_id TEXT NOT NULL DEFAULT '',
            latest_version_number TEXT NOT NULL DEFAULT '',
            latest_channel INTEGER NOT NULL DEFAULT 0,
            update_status INTEGER NOT NULL DEFAULT 0,
            payload_json TEXT NOT NULL DEFAULT '{}',
            checked_at_ms INTEGER NOT NULL DEFAULT 0,
            PRIMARY KEY (profile_id, content_type, relative_path)
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_content_update_cache_profile ON content_update_cache(profile_id)"
    };

    QSqlQuery q(db);
    for (const QString& sql : ddl) {
        if (!q.exec(sql)) {
            m_lastError = "Schema migration v5 failed: " + q.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
    }
    return true;
}

bool Database::applyMigrationV6(QSqlDatabase& db, QString* errorOut) {
    // Additive migration v5 -> v6: modpack provenance tracking & persistent reusable content presets (§15-§16)
    const QStringList ddl = {
        R"(
        CREATE TABLE IF NOT EXISTS modpack_provenance (
            profile_id TEXT PRIMARY KEY,
            format TEXT NOT NULL DEFAULT '',
            provider_id TEXT NOT NULL DEFAULT '',
            project_id TEXT NOT NULL DEFAULT '',
            release_id TEXT NOT NULL DEFAULT '',
            version_name TEXT NOT NULL DEFAULT '',
            manifest_sha256 TEXT NOT NULL DEFAULT '',
            manifest_json TEXT NOT NULL DEFAULT '',
            managed_files_json TEXT NOT NULL DEFAULT '[]',
            installed_at TEXT NOT NULL
        )
        )",
        R"(
        CREATE TABLE IF NOT EXISTS presets (
            id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            description TEXT NOT NULL DEFAULT '',
            icon_key TEXT NOT NULL DEFAULT 'sakura',
            restricted_mc_version TEXT NOT NULL DEFAULT '',
            restricted_loader INTEGER NOT NULL DEFAULT -1,
            default_policy INTEGER NOT NULL DEFAULT 0,
            default_channels INTEGER NOT NULL DEFAULT 1,
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL
        )
        )",
        R"(
        CREATE TABLE IF NOT EXISTS preset_entries (
            id TEXT PRIMARY KEY,
            preset_id TEXT NOT NULL,
            sort_order INTEGER NOT NULL DEFAULT 0,
            content_type INTEGER NOT NULL DEFAULT 0,
            display_name TEXT NOT NULL DEFAULT '',
            provider_id TEXT NOT NULL DEFAULT '',
            project_id TEXT NOT NULL DEFAULT '',
            preferred_version_id TEXT NOT NULL DEFAULT '',
            preferred_version_number TEXT NOT NULL DEFAULT '',
            file_name TEXT NOT NULL DEFAULT '',
            sha1 TEXT NOT NULL DEFAULT '',
            sha512 TEXT NOT NULL DEFAULT '',
            managed_local_path TEXT NOT NULL DEFAULT '',
            version_policy INTEGER NOT NULL DEFAULT 0,
            required INTEGER NOT NULL DEFAULT 1,
            allowed_channels INTEGER NOT NULL DEFAULT 0,
            config_relative_path TEXT NOT NULL DEFAULT '',
            FOREIGN KEY (preset_id) REFERENCES presets(id) ON DELETE CASCADE
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_preset_entries_preset ON preset_entries(preset_id, sort_order)"
    };

    QSqlQuery q(db);
    for (const QString& sql : ddl) {
        if (!q.exec(sql)) {
            m_lastError = "Schema migration v6 failed: " + q.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
    }
    return true;
}

bool Database::applyMigrationV7(QSqlDatabase& db, QString* errorOut) {
    // Additive migration v6 -> v7 (Milestone 3.3C):
    // Custom local account skin metadata (stored as managed PNG files on disk, never BLOBs in SQLite!)
    // and per-profile custom skin integration mode. Preserves all existing accounts & profiles intact.
    auto addColumnIfMissing = [&](const QString& table, const QString& col, const QString& defSql) -> bool {
        QSqlQuery info(db);
        if (!info.exec(QString("PRAGMA table_info(%1)").arg(table))) {
            m_lastError = QString("Schema v7 failed inspecting %1: %2").arg(table, info.lastError().text());
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        while (info.next()) {
            if (info.value(1).toString().compare(col, Qt::CaseInsensitive) == 0) return true;
        }
        QSqlQuery alt(db);
        if (!alt.exec(QString("ALTER TABLE %1 ADD COLUMN %2 %3").arg(table, col, defSql))) {
            m_lastError = QString("Schema v7 failed adding %1.%2: %3").arg(table, col, alt.lastError().text());
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        return true;
    };

    if (!addColumnIfMissing("accounts", "skin_path", "TEXT NOT NULL DEFAULT ''")) return false;
    if (!addColumnIfMissing("accounts", "skin_model", "INTEGER NOT NULL DEFAULT 0")) return false;
    if (!addColumnIfMissing("accounts", "skin_sha256", "TEXT NOT NULL DEFAULT ''")) return false;
    if (!addColumnIfMissing("accounts", "skin_updated_at", "TEXT NOT NULL DEFAULT ''")) return false;
    if (!addColumnIfMissing("profiles", "custom_skin_mode", "INTEGER NOT NULL DEFAULT 0")) return false;
    return true;
}

bool Database::applyMigrationV8(QSqlDatabase& db, QString* errorOut) {
    // Additive migration v7 -> v8 (v0.3.4):
    // Persist explicit default Minecraft character selection alongside automatic UUID default & custom PNG skins.
    auto addColumnIfMissing = [&](const QString& table, const QString& col, const QString& defSql) -> bool {
        QSqlQuery info(db);
        if (!info.exec(QString("PRAGMA table_info(%1)").arg(table))) {
            m_lastError = QString("Schema v8 failed inspecting %1: %2").arg(table, info.lastError().text());
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        while (info.next()) {
            if (info.value(1).toString().compare(col, Qt::CaseInsensitive) == 0) return true;
        }
        QSqlQuery alt(db);
        if (!alt.exec(QString("ALTER TABLE %1 ADD COLUMN %2 %3").arg(table, col, defSql))) {
            m_lastError = QString("Schema v8 failed adding %1.%2: %3").arg(table, col, alt.lastError().text());
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
        return true;
    };

    if (!addColumnIfMissing("accounts", "skin_source", "TEXT NOT NULL DEFAULT 'auto_default'")) return false;
    if (!addColumnIfMissing("accounts", "default_skin_id", "TEXT NOT NULL DEFAULT ''")) return false;

    // Preserve all existing v7 custom skins cleanly as skin_source = 'custom'
    QSqlQuery upd(db);
    if (!upd.exec("UPDATE accounts SET skin_source = 'custom' WHERE TRIM(skin_path) != '' AND skin_source = 'auto_default'")) {
        m_lastError = "Schema v8 failed migrating existing custom skins: " + upd.lastError().text();
        if (errorOut) *errorOut = m_lastError;
        return false;
    }
    return true;
}

bool Database::applyMigrationV9(QSqlDatabase& db, QString* errorOut) {
    // Additive migration v8 -> v9 (Milestone 4.0B):
    // Dedicated local Minecraft servers persisted independently from client profiles.
    // Never stores stale 'Running' state across unexpected restarts.
    const QStringList ddl = {
        R"(
        CREATE TABLE IF NOT EXISTS dedicated_servers (
            id TEXT PRIMARY KEY,
            name TEXT NOT NULL,
            mc_version TEXT NOT NULL,
            loader_type INTEGER NOT NULL DEFAULT 0,
            loader_version TEXT NOT NULL DEFAULT '',
            server_dir TEXT NOT NULL,
            java_override_mode INTEGER NOT NULL DEFAULT 0,
            java_path TEXT NOT NULL DEFAULT '',
            min_ram_mb INTEGER NOT NULL DEFAULT 1024,
            max_ram_mb INTEGER NOT NULL DEFAULT 2048,
            jvm_args TEXT NOT NULL DEFAULT '',
            bind_address TEXT NOT NULL DEFAULT '127.0.0.1',
            port INTEGER NOT NULL DEFAULT 25565,
            eula_accepted INTEGER NOT NULL DEFAULT 0,
            eula_accepted_at TEXT NOT NULL DEFAULT '',
            install_state INTEGER NOT NULL DEFAULT 0,
            world_name TEXT NOT NULL DEFAULT 'world',
            source_profile_id TEXT NOT NULL DEFAULT '',
            source_profile_name TEXT NOT NULL DEFAULT '',
            imported_world_source TEXT NOT NULL DEFAULT '',
            created_at TEXT NOT NULL,
            updated_at TEXT NOT NULL,
            last_launched_at TEXT NOT NULL DEFAULT ''
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_dedicated_servers_created ON dedicated_servers(created_at)"
    };

    QSqlQuery q(db);
    for (const QString& sql : ddl) {
        if (!q.exec(sql)) {
            m_lastError = "Schema migration v9 failed: " + q.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
    }
    return true;
}

bool Database::applyMigrationV10(QSqlDatabase& db, QString* errorOut) {
    // Additive migration v9 -> v10 (Milestone 4.2C):
    // Explicit server network mode (Localhost/LAN/ZeroTier/Manual) & ZeroTier network/interface association.
    // Preserves safe Localhost default (0) for all existing dedicated servers.
    QSet<QString> existingCols;
    {
        QSqlQuery info(db);
        if (info.exec("PRAGMA table_info(dedicated_servers)")) {
            while (info.next()) existingCols.insert(info.value(1).toString());
        }
    }
    const QVector<QPair<QString, QString>> cols = {
        {"network_mode", "ALTER TABLE dedicated_servers ADD COLUMN network_mode INTEGER NOT NULL DEFAULT 0"},
        {"zerotier_network_id", "ALTER TABLE dedicated_servers ADD COLUMN zerotier_network_id TEXT NOT NULL DEFAULT ''"},
        {"zerotier_interface", "ALTER TABLE dedicated_servers ADD COLUMN zerotier_interface TEXT NOT NULL DEFAULT ''"}
    };
    QSqlQuery q(db);
    for (const auto& c : cols) {
        if (existingCols.contains(c.first)) continue;
        if (!q.exec(c.second)) {
            m_lastError = "Schema migration v10 failed: " + q.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
    }
    return true;
}

bool Database::applyMigrationV11(QSqlDatabase& db, QString* errorOut) {
    // Additive migration v10 -> v11 (Milestone 5.0A):
    // Optional per-server multiplayer local-account skin synchronization (CustomSkinAPI).
    // Preserves disabled default (0) for existing dedicated servers.
    QSet<QString> existingCols;
    {
        QSqlQuery info(db);
        if (info.exec("PRAGMA table_info(dedicated_servers)")) {
            while (info.next()) existingCols.insert(info.value(1).toString());
        }
    }
    const QVector<QPair<QString, QString>> cols = {
        {"skin_sync_enabled", "ALTER TABLE dedicated_servers ADD COLUMN skin_sync_enabled INTEGER NOT NULL DEFAULT 0"},
        {"skin_sync_port", "ALTER TABLE dedicated_servers ADD COLUMN skin_sync_port INTEGER NOT NULL DEFAULT 0"},
        {"skin_sync_token", "ALTER TABLE dedicated_servers ADD COLUMN skin_sync_token TEXT NOT NULL DEFAULT ''"}
    };
    QSqlQuery q(db);
    for (const auto& c : cols) {
        if (existingCols.contains(c.first)) continue;
        if (!q.exec(c.second)) {
            m_lastError = "Schema migration v11 failed: " + q.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
    }
    return true;
}

bool Database::applyMigrationV12(QSqlDatabase& db, QString* errorOut) {
    // Additive migration v11 -> v12 (Milestone 5.0B):
    // Native backup catalog persisting verified manual, scheduled, and pre-operation backups.
    const QStringList ddl = {
        R"(
        CREATE TABLE IF NOT EXISTS backups (
            id TEXT PRIMARY KEY,
            scope TEXT NOT NULL,
            target_id TEXT NOT NULL DEFAULT '',
            target_name TEXT NOT NULL DEFAULT '',
            mc_version TEXT NOT NULL DEFAULT '',
            loader_type INTEGER NOT NULL DEFAULT 0,
            archive_path TEXT NOT NULL,
            sha256 TEXT NOT NULL,
            size_bytes INTEGER NOT NULL DEFAULT 0,
            file_count INTEGER NOT NULL DEFAULT 0,
            created_at TEXT NOT NULL,
            trigger_reason TEXT NOT NULL DEFAULT 'manual',
            consistent_live INTEGER NOT NULL DEFAULT 0,
            notes TEXT NOT NULL DEFAULT ''
        )
        )",
        "CREATE INDEX IF NOT EXISTS idx_backups_created ON backups(created_at DESC)",
        "CREATE INDEX IF NOT EXISTS idx_backups_target ON backups(scope, target_id, created_at DESC)"
    };
    QSqlQuery q(db);
    for (const QString& sql : ddl) {
        if (!q.exec(sql)) {
            m_lastError = "Schema migration v12 failed: " + q.lastError().text();
            if (errorOut) *errorOut = m_lastError;
            return false;
        }
    }
    return true;
}

bool Database::applyMigrationV13(QSqlDatabase& db, QString* errorOut) {
    // Additive migration v12 -> v13 (Milestone 6.0):
    // 1. Non-secret Microsoft / Minecraft Java Edition account metadata on `accounts` (ZERO tokens stored here!).
    // 2. Explicit opt-in Vanilla + hiko Cosmetic Sync peer settings on `profiles` (HMAC secrets live in SecretStore!).
    // 3. TLS certificate pinning metadata on `dedicated_servers` for ZeroTier encrypted skin sync.
    auto addMissingCols = [&](const QString& table, const QVector<QPair<QString, QString>>& cols) -> bool {
        QSet<QString> existing;
        {
            QSqlQuery info(db);
            if (info.exec(QString("PRAGMA table_info(%1)").arg(table))) {
                while (info.next()) existing.insert(info.value(1).toString());
            }
        }
        QSqlQuery q(db);
        for (const auto& c : cols) {
            if (existing.contains(c.first)) continue;
            if (!q.exec(c.second)) {
                m_lastError = QString("Schema migration v13 failed (%1.%2): %3")
                                  .arg(table, c.first, q.lastError().text());
                if (errorOut) *errorOut = m_lastError;
                return false;
            }
        }
        return true;
    };

    if (!addMissingCols("accounts", {
            {"minecraft_uuid", "ALTER TABLE accounts ADD COLUMN minecraft_uuid TEXT NOT NULL DEFAULT ''"},
            {"xuid", "ALTER TABLE accounts ADD COLUMN xuid TEXT NOT NULL DEFAULT ''"},
            {"auth_state", "ALTER TABLE accounts ADD COLUMN auth_state INTEGER NOT NULL DEFAULT 0"},
            {"owns_mc_java", "ALTER TABLE accounts ADD COLUMN owns_mc_java INTEGER NOT NULL DEFAULT 0"},
            {"token_expires_at", "ALTER TABLE accounts ADD COLUMN token_expires_at TEXT NOT NULL DEFAULT ''"},
            {"official_skin_url", "ALTER TABLE accounts ADD COLUMN official_skin_url TEXT NOT NULL DEFAULT ''"},
            {"official_skin_variant", "ALTER TABLE accounts ADD COLUMN official_skin_variant TEXT NOT NULL DEFAULT 'classic'"},
            {"official_cape_url", "ALTER TABLE accounts ADD COLUMN official_cape_url TEXT NOT NULL DEFAULT ''"},
            {"official_cape_alias", "ALTER TABLE accounts ADD COLUMN official_cape_alias TEXT NOT NULL DEFAULT ''"},
            {"credential_storage_mode", "ALTER TABLE accounts ADD COLUMN credential_storage_mode TEXT NOT NULL DEFAULT ''"}
        })) {
        return false;
    }

    if (!addMissingCols("profiles", {
            {"cosmetic_sync_enabled", "ALTER TABLE profiles ADD COLUMN cosmetic_sync_enabled INTEGER NOT NULL DEFAULT 0"},
            {"cosmetic_sync_server_url", "ALTER TABLE profiles ADD COLUMN cosmetic_sync_server_url TEXT NOT NULL DEFAULT ''"},
            {"cosmetic_sync_cert_fp", "ALTER TABLE profiles ADD COLUMN cosmetic_sync_cert_fp TEXT NOT NULL DEFAULT ''"},
            {"cosmetic_sync_key_id", "ALTER TABLE profiles ADD COLUMN cosmetic_sync_key_id TEXT NOT NULL DEFAULT ''"}
        })) {
        return false;
    }

    if (!addMissingCols("dedicated_servers", {
            {"skin_sync_tls_enabled", "ALTER TABLE dedicated_servers ADD COLUMN skin_sync_tls_enabled INTEGER NOT NULL DEFAULT 1"},
            {"skin_sync_cert_fp", "ALTER TABLE dedicated_servers ADD COLUMN skin_sync_cert_fp TEXT NOT NULL DEFAULT ''"}
        })) {
        return false;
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
