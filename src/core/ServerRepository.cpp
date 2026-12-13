#include "ServerRepository.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace hiko {

static QString generateSkinSyncToken() {
    QByteArray raw(24, '\0');
    auto* rng = QRandomGenerator::system();
    for (int i = 0; i < raw.size(); i += 4) {
        const quint32 v = rng->generate();
        raw[i] = static_cast<char>((v >> 24) & 0xFF);
        raw[i + 1] = static_cast<char>((v >> 16) & 0xFF);
        raw[i + 2] = static_cast<char>((v >> 8) & 0xFF);
        raw[i + 3] = static_cast<char>(v & 0xFF);
    }
    return QString::fromLatin1(raw.toHex());
}

static QString nowIsoUtc() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

static QString nonNullStr(const QString& s) {
    return s.isNull() ? QStringLiteral("") : s;
}

ServerRepository::ServerRepository(Database* db, const DataPaths* paths, QObject* parent)
    : QObject(parent), m_db(db), m_paths(paths) {}

void ServerRepository::populateDerivedPaths(DedicatedServerRecord& rec) const {
    if (!m_paths) return;
    if (rec.serverDir.isEmpty() && DataPaths::isValidServerId(rec.id)) {
        rec.serverDir = QString("servers/%1").arg(rec.id);
    }
    rec.rootDir = m_paths->resolveManagedPath(rec.serverDir);
    rec.runtimeDir = rec.rootDir.isEmpty() ? QString() : (rec.rootDir + "/server");
}

bool ServerRepository::loadAll(QString* errorOut) {
    m_servers.clear();
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not open.";
        return false;
    }

    QSqlQuery q(m_db->connection());
    const QString sql =
        "SELECT id, name, mc_version, loader_type, loader_version, server_dir, "
        "java_override_mode, java_path, min_ram_mb, max_ram_mb, jvm_args, "
        "bind_address, port, eula_accepted, eula_accepted_at, install_state, world_name, "
        "source_profile_id, source_profile_name, imported_world_source, "
        "created_at, updated_at, last_launched_at, "
        "network_mode, zerotier_network_id, zerotier_interface, "
        "skin_sync_enabled, skin_sync_port, skin_sync_token, skin_sync_tls_enabled, skin_sync_cert_fp "
        "FROM dedicated_servers ORDER BY created_at ASC";
    if (!q.exec(sql)) {
        if (errorOut) *errorOut = "Failed to load dedicated servers: " + q.lastError().text();
        return false;
    }

    while (q.next()) {
        DedicatedServerRecord r;
        r.id = q.value(0).toString();
        r.name = q.value(1).toString();
        r.mcVersion = q.value(2).toString();
        r.loader = static_cast<LoaderType>(q.value(3).toInt());
        r.loaderVersion = q.value(4).toString();
        r.serverDir = q.value(5).toString();
        r.javaOverrideMode = static_cast<JavaOverrideMode>(q.value(6).toInt());
        r.javaPath = q.value(7).toString();
        r.minRamMb = qBound(256, q.value(8).toInt(), 65536);
        r.maxRamMb = qBound(r.minRamMb, q.value(9).toInt(), 65536);
        r.jvmArgs = q.value(10).toString();
        r.bindAddress = q.value(11).toString();
        if (r.bindAddress.isEmpty()) r.bindAddress = "127.0.0.1";
        r.port = qBound(1, q.value(12).toInt(), 65535);
        r.eulaAccepted = q.value(13).toInt() != 0;
        r.eulaAcceptedAt = q.value(14).toString();
        r.installState = static_cast<ServerInstallState>(q.value(15).toInt());
        r.worldName = q.value(16).toString();
        if (r.worldName.isEmpty()) r.worldName = "world";
        r.sourceProfileId = q.value(17).toString();
        r.sourceProfileName = q.value(18).toString();
        r.importedWorldSource = q.value(19).toString();
        r.createdAt = q.value(20).toString();
        r.updatedAt = q.value(21).toString();
        r.lastLaunchedAt = q.value(22).toString();
        r.networkMode = static_cast<ServerNetworkMode>(qBound(0, q.value(23).toInt(), 3));
        r.zeroTierNetworkId = q.value(24).toString();
        r.zeroTierInterface = q.value(25).toString();
        r.skinSyncEnabled = q.value(26).toInt() != 0;
        r.skinSyncPort = qBound(0, q.value(27).toInt(), 65535);
        r.skinSyncToken = q.value(28).toString();
        r.skinSyncTlsEnabled = q.value(29).toInt() != 0;
        r.skinSyncCertFp = q.value(30).toString().trimmed().toLower();
        populateDerivedPaths(r);
        m_servers.push_back(r);
    }

    recoverInterruptedInstallations();
    emit serversChanged();
    return true;
}

int ServerRepository::recoverInterruptedInstallations() {
    int recovered = 0;
    for (auto& s : m_servers) {
        bool interrupted = (s.installState == ServerInstallState::Installing);
        const QString journalPath = s.rootDir + "/install-journal.json";
        if (QFileInfo::exists(journalPath)) {
            interrupted = true;
            QFile::remove(journalPath);
        }
        if (interrupted) {
            s.installState = ServerInstallState::Failed;
            if (m_db && m_db->isOpen()) {
                QSqlQuery upd(m_db->connection());
                upd.prepare("UPDATE dedicated_servers SET install_state = ?, updated_at = ? WHERE id = ?");
                upd.addBindValue(static_cast<int>(ServerInstallState::Failed));
                upd.addBindValue(nowIsoUtc());
                upd.addBindValue(s.id);
                upd.exec();
            }
            emit logMessage(LogSeverity::Warning, "Servers",
                            QString("Recovered interrupted server installation for '%1' — marked Failed for safe retry.").arg(s.name));
            ++recovered;
        }
    }
    return recovered;
}

DedicatedServerRecord* ServerRepository::findById(const QString& serverId) {
    for (auto& s : m_servers) {
        if (s.id == serverId) return &s;
    }
    return nullptr;
}

const DedicatedServerRecord* ServerRepository::findById(const QString& serverId) const {
    for (const auto& s : m_servers) {
        if (s.id == serverId) return &s;
    }
    return nullptr;
}

DedicatedServerRecord* ServerRepository::findByRuntimeDir(const QString& runtimeDir) {
    const QString norm = QDir::cleanPath(runtimeDir);
    for (auto& s : m_servers) {
        if (QDir::cleanPath(s.runtimeDir) == norm) return &s;
    }
    return nullptr;
}

QString ServerRepository::createServer(const DedicatedServerRecord& input, QString* errorOut) {
    if (!m_db || !m_db->isOpen() || !m_paths) {
        if (errorOut) *errorOut = "Database or data paths unavailable.";
        return {};
    }

    DedicatedServerRecord rec = input;
    rec.name = rec.name.trimmed();
    if (rec.name.isEmpty()) {
        if (errorOut) *errorOut = "Server name cannot be empty.";
        return {};
    }
    if (!DataPaths::isValidVersionId(rec.mcVersion)) {
        if (errorOut) *errorOut = "Invalid Minecraft version ID.";
        return {};
    }
    if (rec.loader != LoaderType::Vanilla && !rec.loaderVersion.isEmpty()
        && !DataPaths::isValidLoaderVersion(rec.loaderVersion)) {
        if (errorOut) *errorOut = "Invalid loader version string.";
        return {};
    }
    if (rec.id.isEmpty()) {
        rec.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    if (!DataPaths::isValidServerId(rec.id)) {
        if (errorOut) *errorOut = "Invalid server UUID.";
        return {};
    }
    if (rec.bindAddress.trimmed().isEmpty()) rec.bindAddress = "127.0.0.1";
    rec.port = qBound(1, rec.port, 65535);
    rec.minRamMb = qBound(256, rec.minRamMb, 65536);
    rec.maxRamMb = qBound(rec.minRamMb, rec.maxRamMb, 65536);
    if (rec.worldName.trimmed().isEmpty() || !DataPaths::isSafeSingleFileName(rec.worldName.trimmed())) {
        rec.worldName = "world";
    }
    rec.serverDir = QString("servers/%1").arg(rec.id);
    populateDerivedPaths(rec);

    const QString ts = nowIsoUtc();
    rec.createdAt = ts;
    rec.updatedAt = ts;
    if (rec.eulaAccepted && rec.eulaAcceptedAt.isEmpty()) rec.eulaAcceptedAt = ts;

    // Create independent isolated server directories on disk
    if (!QDir().mkpath(rec.runtimeDir + "/mods")
        || !QDir().mkpath(rec.runtimeDir + "/config")
        || !QDir().mkpath(rec.runtimeDir + "/logs")
        || !QDir().mkpath(rec.rootDir + "/logs")) {
        if (errorOut) *errorOut = "Failed creating independent server directories at " + rec.rootDir;
        return {};
    }

    if (rec.skinSyncEnabled && rec.skinSyncToken.trimmed().isEmpty()) {
        rec.skinSyncToken = generateSkinSyncToken();
    }
    rec.skinSyncPort = qBound(0, rec.skinSyncPort, 65535);

    QSqlQuery q(m_db->connection());
    q.prepare(
        "INSERT INTO dedicated_servers ("
        "id, name, mc_version, loader_type, loader_version, server_dir, "
        "java_override_mode, java_path, min_ram_mb, max_ram_mb, jvm_args, "
        "bind_address, port, eula_accepted, eula_accepted_at, install_state, world_name, "
        "source_profile_id, source_profile_name, imported_world_source, "
        "created_at, updated_at, last_launched_at, "
        "network_mode, zerotier_network_id, zerotier_interface, "
        "skin_sync_enabled, skin_sync_port, skin_sync_token, skin_sync_tls_enabled, skin_sync_cert_fp) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    q.addBindValue(nonNullStr(rec.id));
    q.addBindValue(nonNullStr(rec.name));
    q.addBindValue(nonNullStr(rec.mcVersion));
    q.addBindValue(static_cast<int>(rec.loader));
    q.addBindValue(nonNullStr(rec.loaderVersion));
    q.addBindValue(nonNullStr(rec.serverDir));
    q.addBindValue(static_cast<int>(rec.javaOverrideMode));
    q.addBindValue(nonNullStr(rec.javaPath));
    q.addBindValue(rec.minRamMb);
    q.addBindValue(rec.maxRamMb);
    q.addBindValue(nonNullStr(rec.jvmArgs));
    q.addBindValue(nonNullStr(rec.bindAddress));
    q.addBindValue(rec.port);
    q.addBindValue(rec.eulaAccepted ? 1 : 0);
    q.addBindValue(nonNullStr(rec.eulaAcceptedAt));
    q.addBindValue(static_cast<int>(rec.installState));
    q.addBindValue(nonNullStr(rec.worldName));
    q.addBindValue(nonNullStr(rec.sourceProfileId));
    q.addBindValue(nonNullStr(rec.sourceProfileName));
    q.addBindValue(nonNullStr(rec.importedWorldSource));
    q.addBindValue(nonNullStr(rec.createdAt));
    q.addBindValue(nonNullStr(rec.updatedAt));
    q.addBindValue(nonNullStr(rec.lastLaunchedAt));
    q.addBindValue(static_cast<int>(rec.networkMode));
    q.addBindValue(nonNullStr(rec.zeroTierNetworkId));
    q.addBindValue(nonNullStr(rec.zeroTierInterface));
    q.addBindValue(rec.skinSyncEnabled ? 1 : 0);
    q.addBindValue(rec.skinSyncPort);
    q.addBindValue(nonNullStr(rec.skinSyncToken));
    q.addBindValue(rec.skinSyncTlsEnabled ? 1 : 0);
    q.addBindValue(nonNullStr(rec.skinSyncCertFp));

    if (!q.exec()) {
        if (errorOut) *errorOut = "Failed inserting dedicated server into SQLite: " + q.lastError().text();
        DataPaths::safeRemoveDirectoryInside(m_paths->serversDir(), rec.rootDir);
        return {};
    }

    m_servers.push_back(rec);
    emit serversChanged();
    return rec.id;
}

bool ServerRepository::updateServer(const DedicatedServerRecord& updated, QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not open.";
        return false;
    }
    DedicatedServerRecord* existing = findById(updated.id);
    if (!existing) {
        if (errorOut) *errorOut = "Dedicated server not found.";
        return false;
    }

    DedicatedServerRecord rec = updated;
    rec.name = rec.name.trimmed();
    if (rec.name.isEmpty()) {
        if (errorOut) *errorOut = "Server name cannot be empty.";
        return false;
    }
    // Preserve stable UUID and on-disk directory regardless of rename (§10)
    rec.serverDir = existing->serverDir;
    rec.createdAt = existing->createdAt;
    rec.updatedAt = nowIsoUtc();
    if (rec.bindAddress.trimmed().isEmpty()) rec.bindAddress = "127.0.0.1";
    rec.port = qBound(1, rec.port, 65535);
    rec.minRamMb = qBound(256, rec.minRamMb, 65536);
    rec.maxRamMb = qBound(rec.minRamMb, rec.maxRamMb, 65536);
    populateDerivedPaths(rec);

    if (rec.skinSyncEnabled && rec.skinSyncToken.trimmed().isEmpty()) {
        rec.skinSyncToken = existing->skinSyncToken.isEmpty() ? generateSkinSyncToken() : existing->skinSyncToken;
    }
    rec.skinSyncPort = qBound(0, rec.skinSyncPort, 65535);

    QSqlQuery q(m_db->connection());
    q.prepare(
        "UPDATE dedicated_servers SET "
        "name=?, mc_version=?, loader_type=?, loader_version=?, "
        "java_override_mode=?, java_path=?, min_ram_mb=?, max_ram_mb=?, jvm_args=?, "
        "bind_address=?, port=?, eula_accepted=?, eula_accepted_at=?, install_state=?, world_name=?, "
        "source_profile_id=?, source_profile_name=?, imported_world_source=?, "
        "updated_at=?, last_launched_at=?, "
        "network_mode=?, zerotier_network_id=?, zerotier_interface=?, "
        "skin_sync_enabled=?, skin_sync_port=?, skin_sync_token=?, skin_sync_tls_enabled=?, skin_sync_cert_fp=? WHERE id=?");
    q.addBindValue(nonNullStr(rec.name));
    q.addBindValue(nonNullStr(rec.mcVersion));
    q.addBindValue(static_cast<int>(rec.loader));
    q.addBindValue(nonNullStr(rec.loaderVersion));
    q.addBindValue(static_cast<int>(rec.javaOverrideMode));
    q.addBindValue(nonNullStr(rec.javaPath));
    q.addBindValue(rec.minRamMb);
    q.addBindValue(rec.maxRamMb);
    q.addBindValue(nonNullStr(rec.jvmArgs));
    q.addBindValue(nonNullStr(rec.bindAddress));
    q.addBindValue(rec.port);
    q.addBindValue(rec.eulaAccepted ? 1 : 0);
    q.addBindValue(nonNullStr(rec.eulaAcceptedAt));
    q.addBindValue(static_cast<int>(rec.installState));
    q.addBindValue(nonNullStr(rec.worldName));
    q.addBindValue(nonNullStr(rec.sourceProfileId));
    q.addBindValue(nonNullStr(rec.sourceProfileName));
    q.addBindValue(nonNullStr(rec.importedWorldSource));
    q.addBindValue(nonNullStr(rec.updatedAt));
    q.addBindValue(nonNullStr(rec.lastLaunchedAt));
    q.addBindValue(static_cast<int>(rec.networkMode));
    q.addBindValue(nonNullStr(rec.zeroTierNetworkId));
    q.addBindValue(nonNullStr(rec.zeroTierInterface));
    q.addBindValue(rec.skinSyncEnabled ? 1 : 0);
    q.addBindValue(rec.skinSyncPort);
    q.addBindValue(nonNullStr(rec.skinSyncToken));
    q.addBindValue(rec.skinSyncTlsEnabled ? 1 : 0);
    q.addBindValue(nonNullStr(rec.skinSyncCertFp));
    q.addBindValue(nonNullStr(rec.id));

    if (!q.exec()) {
        if (errorOut) *errorOut = "Failed updating dedicated server: " + q.lastError().text();
        return false;
    }

    *existing = rec;
    emit serversChanged();
    return true;
}

bool ServerRepository::renameServer(const QString& serverId, const QString& newName, QString* errorOut) {
    auto* existing = findById(serverId);
    if (!existing) {
        if (errorOut) *errorOut = "Server not found.";
        return false;
    }
    DedicatedServerRecord copy = *existing;
    copy.name = newName.trimmed();
    return updateServer(copy, errorOut);
}

bool ServerRepository::setInstallState(const QString& serverId, ServerInstallState state, QString* errorOut) {
    auto* existing = findById(serverId);
    if (!existing) {
        if (errorOut) *errorOut = "Server not found.";
        return false;
    }
    DedicatedServerRecord copy = *existing;
    copy.installState = state;
    return updateServer(copy, errorOut);
}

bool ServerRepository::markEulaAccepted(const QString& serverId, bool accepted, QString* errorOut) {
    auto* existing = findById(serverId);
    if (!existing) {
        if (errorOut) *errorOut = "Server not found.";
        return false;
    }
    DedicatedServerRecord copy = *existing;
    copy.eulaAccepted = accepted;
    copy.eulaAcceptedAt = accepted ? nowIsoUtc() : QString();
    return updateServer(copy, errorOut);
}

bool ServerRepository::markLastLaunched(const QString& serverId, QString* errorOut) {
    auto* existing = findById(serverId);
    if (!existing) {
        if (errorOut) *errorOut = "Server not found.";
        return false;
    }
    DedicatedServerRecord copy = *existing;
    copy.lastLaunchedAt = nowIsoUtc();
    return updateServer(copy, errorOut);
}

QString ServerRepository::duplicateServer(const QString& serverId, const QString& newName, QString* errorOut) {
    const auto* src = findById(serverId);
    if (!src || !m_paths) {
        if (errorOut) *errorOut = "Source server not found.";
        return {};
    }

    const QString srcRuntimeDir = src->runtimeDir;
    DedicatedServerRecord copy = *src;
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    copy.name = newName.trimmed().isEmpty() ? (src->name + " (Copy)") : newName.trimmed();
    copy.serverDir.clear();
    copy.rootDir.clear();
    copy.runtimeDir.clear();
    copy.lastLaunchedAt.clear();
    if (copy.port < 65535) copy.port += 1; // Avoid port collision on duplicate by default

    const QString newId = createServer(copy, errorOut);
    if (newId.isEmpty()) return {};

    const auto* created = findById(newId);
    if (created && QDir(srcRuntimeDir).exists()) {
        QString cpErr;
        if (!DataPaths::safeCopyDirectoryNoSymlinks(srcRuntimeDir, created->runtimeDir, &cpErr)) {
            deleteServer(newId, true);
            if (errorOut) *errorOut = "Failed duplicating server files: " + cpErr;
            return {};
        }
    }
    return newId;
}

bool ServerRepository::deleteServer(const QString& serverId, bool deleteLocalFiles, QString* errorOut) {
    if (!m_db || !m_db->isOpen() || !m_paths) {
        if (errorOut) *errorOut = "Database or data paths unavailable.";
        return false;
    }
    const auto* existing = findById(serverId);
    if (!existing) {
        if (errorOut) *errorOut = "Dedicated server not found.";
        return false;
    }
    const QString targetRoot = existing->rootDir;

    QSqlQuery q(m_db->connection());
    q.prepare("DELETE FROM dedicated_servers WHERE id = ?");
    q.addBindValue(serverId);
    if (!q.exec()) {
        if (errorOut) *errorOut = "Failed deleting server metadata: " + q.lastError().text();
        return false;
    }

    if (deleteLocalFiles && !targetRoot.isEmpty() && QDir(targetRoot).exists()) {
        QString rmErr;
        if (!DataPaths::safeRemoveDirectoryInside(m_paths->serversDir(), targetRoot, &rmErr)) {
            emit logMessage(LogSeverity::Warning, "Servers",
                            QString("Metadata removed, but server files could not be deleted safely: %1").arg(rmErr));
        }
    }

    for (int i = 0; i < m_servers.size(); ++i) {
        if (m_servers[i].id == serverId) {
            m_servers.removeAt(i);
            break;
        }
    }
    emit serversChanged();
    return true;
}

} // namespace hiko
