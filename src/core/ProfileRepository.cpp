#include "ProfileRepository.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace hiko {

static QString nowIsoUtc() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

static QString formatBytes(qint64 bytes) {
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1024LL * 1024 * 1024) return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    return QString("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

ProfileRepository::ProfileRepository(Database* db, const DataPaths* paths, QObject* parent)
    : QObject(parent), m_db(db), m_paths(paths) {}

bool ProfileRepository::loadAll(QString* errorOut) {
    m_profiles.clear();
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not open.";
        return false;
    }

    QSqlQuery q(m_db->connection());
    const QString sql =
        "SELECT id, name, mc_version, loader_type, loader_version, origin, version_category, "
        "icon_key, custom_icon_path, cover_key, custom_cover_path, source_metadata, description, "
        "game_dir, install_state, created_at, updated_at, last_played_at, "
        "use_global_java, java_path, use_global_memory, min_ram_mb, max_ram_mb, custom_jvm_args, "
        "account_override_id, enable_gamemode, enable_mangohud, window_width, window_height, start_maximized, "
        "java_override_mode, use_global_jvm_args, use_global_window, fullscreen, use_global_perf, custom_skin_mode, "
        "cosmetic_sync_enabled, cosmetic_sync_server_url, cosmetic_sync_cert_fp, cosmetic_sync_key_id "
        "FROM profiles ORDER BY updated_at DESC, created_at DESC";

    if (!q.exec(sql)) {
        if (errorOut) *errorOut = "Failed to load profiles: " + q.lastError().text();
        return false;
    }

    while (q.next()) {
        GameProfile p;
        p.id = q.value(0).toString();
        p.name = q.value(1).toString();
        p.mcVersion = q.value(2).toString();
        p.loader = static_cast<LoaderType>(q.value(3).toInt());
        p.loaderVersion = q.value(4).toString();
        p.origin = static_cast<ProfileOrigin>(q.value(5).toInt());
        p.isInstance = (p.origin != ProfileOrigin::StandardVersion);
        p.category = static_cast<VersionCategory>(q.value(6).toInt());
        p.iconKey = q.value(7).toString();
        p.customIconPath = m_paths ? m_paths->resolveManagedPath(q.value(8).toString()) : q.value(8).toString();
        p.coverKey = q.value(9).toString();
        p.coverImagePath = m_paths ? m_paths->resolveManagedPath(q.value(10).toString()) : q.value(10).toString();
        p.sourceMetadata = q.value(11).toString();
        p.description = q.value(12).toString();
        const QString storedGameDir = q.value(13).toString();
        p.gameDir = m_paths ? m_paths->resolveManagedPath(storedGameDir) : storedGameDir;
        p.installPath = m_paths ? m_paths->profileRootDir(p.id) : p.gameDir;
        p.installState = static_cast<ProfileInstallState>(q.value(14).toInt());
        p.installed = (p.installState == ProfileInstallState::Installed);
        p.createdAt = q.value(15).toString();
        p.updatedAt = q.value(16).toString();
        p.lastPlayed = q.value(17).isNull() ? QString() : q.value(17).toString();
        p.useGlobalJava = q.value(18).toInt() != 0;
        p.javaPath = q.value(19).toString();
        p.useGlobalMemory = q.value(20).toInt() != 0;
        p.minRamMb = q.value(21).toInt();
        p.maxRamMb = q.value(22).toInt();
        p.customJvmArgs = q.value(23).toString();
        p.accountOverrideId = q.value(24).toString();
        p.enableGameMode = q.value(25).toInt() != 0;
        p.enableMangoHud = q.value(26).toInt() != 0;
        p.windowWidth = q.value(27).toString();
        p.windowHeight = q.value(28).toString();
        p.startMaximized = q.value(29).toInt() != 0;
        p.javaOverrideMode = static_cast<JavaOverrideMode>(q.value(30).toInt());
        p.useGlobalJava = (p.javaOverrideMode == JavaOverrideMode::InheritGlobal);
        p.useGlobalJvmArgs = q.value(31).toInt() != 0;
        p.useGlobalWindow = q.value(32).toInt() != 0;
        p.fullscreen = q.value(33).toInt() != 0;
        p.useGlobalPerf = q.value(34).toInt() != 0;
        p.customSkinMode = static_cast<CustomSkinProfileMode>(q.value(35).toInt());
        p.cosmeticSyncEnabled = q.value(36).toInt() != 0;
        p.cosmeticSyncServerUrl = q.value(37).toString().trimmed();
        p.cosmeticSyncCertFp = q.value(38).toString().trimmed().toLower();
        p.cosmeticSyncKeyId = q.value(39).toString().trimmed();
        p.sizeText = p.installed ? "Installed" : "Not installed";

        populateDiskContent(p);
        m_profiles.push_back(p);
    }

    emit profilesChanged();
    return true;
}

GameProfile* ProfileRepository::findById(const QString& id) {
    for (auto& p : m_profiles) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

const GameProfile* ProfileRepository::findById(const QString& id) const {
    for (const auto& p : m_profiles) {
        if (p.id == id) return &p;
    }
    return nullptr;
}

bool ProfileRepository::createProfileDirectories(const QString& profileId, QString* errorOut) {
    if (!m_paths) return true;
    const QString gameDir = m_paths->profileGameDir(profileId);
    if (gameDir.isEmpty()) {
        if (errorOut) *errorOut = "Invalid profile identifier for directory creation.";
        return false;
    }
    const QStringList subdirs = {
        gameDir,
        gameDir + "/mods",
        gameDir + "/saves",
        gameDir + "/config",
        gameDir + "/resourcepacks",
        gameDir + "/shaderpacks"
    };
    QDir d;
    for (const QString& sub : subdirs) {
        if (!d.mkpath(sub)) {
            if (errorOut) *errorOut = "Failed to create profile directory: " + sub;
            return false;
        }
    }
    return true;
}

QString ProfileRepository::createProfile(const GameProfile& input, QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Cannot create profile: database is not available.";
        return {};
    }

    const QString cleanName = input.name.trimmed();
    const QString cleanVer = input.mcVersion.trimmed();
    if (cleanName.isEmpty()) {
        if (errorOut) *errorOut = "Profile name cannot be empty.";
        return {};
    }
    if (cleanName.size() > 100) {
        if (errorOut) *errorOut = "Profile name must be 100 characters or fewer.";
        return {};
    }
    if (cleanVer.isEmpty()) {
        if (errorOut) *errorOut = "A Minecraft version must be selected.";
        return {};
    }

    GameProfile p = input;
    if (p.id.trimmed().isEmpty() || !DataPaths::isValidProfileId(p.id) || findById(p.id) != nullptr) {
        p.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }
    p.name = cleanName;
    p.mcVersion = cleanVer;
    p.isInstance = (p.origin != ProfileOrigin::StandardVersion);
    // Profile creation is NOT equivalent to Minecraft installation (§11)
    p.installState = ProfileInstallState::NotInstalled;
    p.installed = false;
    p.running = false;
    p.lastPlayed.clear();
    p.createdAt = nowIsoUtc();
    p.updatedAt = p.createdAt;
    p.sizeText = "Not installed";

    if (p.iconKey.isEmpty()) {
        p.iconKey = loaderName(p.loader).toLower();
    }
    if (p.coverKey.isEmpty()) {
        if (p.loader == LoaderType::Fabric) p.coverKey = "fabric_loom";
        else if (p.loader == LoaderType::Forge) p.coverKey = "classic_forge";
        else if (p.loader == LoaderType::NeoForge) p.coverKey = "create_gears";
        else p.coverKey = "vanilla_plains";
    }
    if (p.sourceMetadata.isEmpty()) {
        p.sourceMetadata = profileOriginName(p.origin);
    }

    if (!createProfileDirectories(p.id, errorOut)) {
        return {};
    }

    p.installPath = m_paths ? m_paths->profileRootDir(p.id) : QString();
    p.gameDir = m_paths ? m_paths->profileGameDir(p.id) : QString();
    const QString storedGameDir = m_paths ? m_paths->toRelativePath(p.gameDir) : p.gameDir;
    const QString storedIcon = m_paths ? m_paths->toRelativePath(p.customIconPath) : p.customIconPath;
    const QString storedCover = m_paths ? m_paths->toRelativePath(p.coverImagePath) : p.coverImagePath;

    if (!m_db->beginTransaction()) {
        if (errorOut) *errorOut = "Failed to start database transaction.";
        return {};
    }

    p.useGlobalJava = (p.javaOverrideMode == JavaOverrideMode::InheritGlobal);

    QSqlQuery q(m_db->connection());
    q.prepare(
        "INSERT INTO profiles ("
        "id, name, mc_version, loader_type, loader_version, origin, version_category, "
        "icon_key, custom_icon_path, cover_key, custom_cover_path, source_metadata, description, "
        "game_dir, install_state, created_at, updated_at, last_played_at, "
        "use_global_java, java_path, use_global_memory, min_ram_mb, max_ram_mb, custom_jvm_args, "
        "account_override_id, enable_gamemode, enable_mangohud, window_width, window_height, start_maximized, "
        "java_override_mode, use_global_jvm_args, use_global_window, fullscreen, use_global_perf, custom_skin_mode, "
        "cosmetic_sync_enabled, cosmetic_sync_server_url, cosmetic_sync_cert_fp, cosmetic_sync_key_id"
        ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, NULL, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");

    auto nonNull = [](const QString& s) -> QString { return s.isNull() ? QStringLiteral("") : s; };
    q.addBindValue(nonNull(p.id));
    q.addBindValue(nonNull(p.name));
    q.addBindValue(nonNull(p.mcVersion));
    q.addBindValue(static_cast<int>(p.loader));
    q.addBindValue(nonNull(p.loaderVersion));
    q.addBindValue(static_cast<int>(p.origin));
    q.addBindValue(static_cast<int>(p.category));
    q.addBindValue(nonNull(p.iconKey));
    q.addBindValue(nonNull(storedIcon));
    q.addBindValue(nonNull(p.coverKey));
    q.addBindValue(nonNull(storedCover));
    q.addBindValue(nonNull(p.sourceMetadata));
    q.addBindValue(nonNull(p.description));
    q.addBindValue(nonNull(storedGameDir));
    q.addBindValue(static_cast<int>(p.installState));
    q.addBindValue(nonNull(p.createdAt));
    q.addBindValue(nonNull(p.updatedAt));
    q.addBindValue(p.useGlobalJava ? 1 : 0);
    q.addBindValue(nonNull(p.javaPath));
    q.addBindValue(p.useGlobalMemory ? 1 : 0);
    q.addBindValue(p.minRamMb);
    q.addBindValue(p.maxRamMb);
    q.addBindValue(nonNull(p.customJvmArgs));
    q.addBindValue(nonNull(p.accountOverrideId));
    q.addBindValue(p.enableGameMode ? 1 : 0);
    q.addBindValue(p.enableMangoHud ? 1 : 0);
    q.addBindValue(nonNull(p.windowWidth));
    q.addBindValue(nonNull(p.windowHeight));
    q.addBindValue(p.startMaximized ? 1 : 0);
    q.addBindValue(static_cast<int>(p.javaOverrideMode));
    q.addBindValue(p.useGlobalJvmArgs ? 1 : 0);
    q.addBindValue(p.useGlobalWindow ? 1 : 0);
    q.addBindValue(p.fullscreen ? 1 : 0);
    q.addBindValue(p.useGlobalPerf ? 1 : 0);
    q.addBindValue(static_cast<int>(p.customSkinMode));
    q.addBindValue(p.cosmeticSyncEnabled ? 1 : 0);
    q.addBindValue(nonNull(p.cosmeticSyncServerUrl));
    q.addBindValue(nonNull(p.cosmeticSyncCertFp));
    q.addBindValue(nonNull(p.cosmeticSyncKeyId));

    if (!q.exec() || !m_db->commitTransaction()) {
        const QString err = q.lastError().isValid() ? q.lastError().text() : "Failed to commit profile insert.";
        m_db->rollbackTransaction();
        if (m_paths) DataPaths::safeRemoveDirectoryInside(m_paths->profilesDir(), p.installPath);
        if (errorOut) *errorOut = err;
        return {};
    }

    populateDiskContent(p);
    m_profiles.prepend(p);
    emit logMessage(LogSeverity::Info, "Profiles",
                    QString("Created profile '%1' (%2 • %3) [id=%4].")
                        .arg(p.name, p.mcVersion, loaderName(p.loader), p.id.left(8)));
    emit profilesChanged();
    return p.id;
}

bool ProfileRepository::updateProfile(const GameProfile& updated, QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not open.";
        return false;
    }
    auto* existing = findById(updated.id);
    if (!existing) {
        if (errorOut) *errorOut = "Profile not found: " + updated.id;
        return false;
    }

    const QString cleanName = updated.name.trimmed();
    const QString cleanVer = updated.mcVersion.trimmed();
    if (cleanName.isEmpty() || cleanVer.isEmpty()) {
        if (errorOut) *errorOut = "Profile name and Minecraft version are required.";
        return false;
    }

    GameProfile p = updated;
    p.name = cleanName;
    p.mcVersion = cleanVer;
    p.isInstance = (p.origin != ProfileOrigin::StandardVersion);
    p.installed = (p.installState == ProfileInstallState::Installed);
    p.updatedAt = nowIsoUtc();
    p.installPath = existing->installPath;
    p.gameDir = existing->gameDir;
    p.createdAt = existing->createdAt;

    const QString storedIcon = m_paths ? m_paths->toRelativePath(p.customIconPath) : p.customIconPath;
    const QString storedCover = m_paths ? m_paths->toRelativePath(p.coverImagePath) : p.coverImagePath;

    if (!m_db->beginTransaction()) {
        if (errorOut) *errorOut = "Failed to start update transaction.";
        return false;
    }

    p.useGlobalJava = (p.javaOverrideMode == JavaOverrideMode::InheritGlobal);

    QSqlQuery q(m_db->connection());
    q.prepare(
        "UPDATE profiles SET "
        "name=?, mc_version=?, loader_type=?, loader_version=?, origin=?, version_category=?, "
        "icon_key=?, custom_icon_path=?, cover_key=?, custom_cover_path=?, source_metadata=?, description=?, "
        "install_state=?, updated_at=?, "
        "use_global_java=?, java_path=?, use_global_memory=?, min_ram_mb=?, max_ram_mb=?, custom_jvm_args=?, "
        "account_override_id=?, enable_gamemode=?, enable_mangohud=?, window_width=?, window_height=?, start_maximized=?, "
        "java_override_mode=?, use_global_jvm_args=?, use_global_window=?, fullscreen=?, use_global_perf=?, custom_skin_mode=?, "
        "cosmetic_sync_enabled=?, cosmetic_sync_server_url=?, cosmetic_sync_cert_fp=?, cosmetic_sync_key_id=? "
        "WHERE id=?");

    auto nonNull = [](const QString& s) -> QString { return s.isNull() ? QStringLiteral("") : s; };
    q.addBindValue(nonNull(p.name));
    q.addBindValue(nonNull(p.mcVersion));
    q.addBindValue(static_cast<int>(p.loader));
    q.addBindValue(nonNull(p.loaderVersion));
    q.addBindValue(static_cast<int>(p.origin));
    q.addBindValue(static_cast<int>(p.category));
    q.addBindValue(nonNull(p.iconKey));
    q.addBindValue(nonNull(storedIcon));
    q.addBindValue(nonNull(p.coverKey));
    q.addBindValue(nonNull(storedCover));
    q.addBindValue(nonNull(p.sourceMetadata));
    q.addBindValue(nonNull(p.description));
    q.addBindValue(static_cast<int>(p.installState));
    q.addBindValue(nonNull(p.updatedAt));
    q.addBindValue(p.useGlobalJava ? 1 : 0);
    q.addBindValue(nonNull(p.javaPath));
    q.addBindValue(p.useGlobalMemory ? 1 : 0);
    q.addBindValue(p.minRamMb);
    q.addBindValue(p.maxRamMb);
    q.addBindValue(nonNull(p.customJvmArgs));
    q.addBindValue(nonNull(p.accountOverrideId));
    q.addBindValue(p.enableGameMode ? 1 : 0);
    q.addBindValue(p.enableMangoHud ? 1 : 0);
    q.addBindValue(nonNull(p.windowWidth));
    q.addBindValue(nonNull(p.windowHeight));
    q.addBindValue(p.startMaximized ? 1 : 0);
    q.addBindValue(static_cast<int>(p.javaOverrideMode));
    q.addBindValue(p.useGlobalJvmArgs ? 1 : 0);
    q.addBindValue(p.useGlobalWindow ? 1 : 0);
    q.addBindValue(p.fullscreen ? 1 : 0);
    q.addBindValue(p.useGlobalPerf ? 1 : 0);
    q.addBindValue(static_cast<int>(p.customSkinMode));
    q.addBindValue(p.cosmeticSyncEnabled ? 1 : 0);
    q.addBindValue(nonNull(p.cosmeticSyncServerUrl));
    q.addBindValue(nonNull(p.cosmeticSyncCertFp));
    q.addBindValue(nonNull(p.cosmeticSyncKeyId));
    q.addBindValue(nonNull(p.id));

    if (!q.exec() || !m_db->commitTransaction()) {
        const QString err = q.lastError().isValid() ? q.lastError().text() : "Failed to commit profile update.";
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = err;
        return false;
    }

    *existing = p;
    emit profileUpdated(p.id);
    emit profilesChanged();
    return true;
}

bool ProfileRepository::renameProfile(const QString& id, const QString& newName, QString* errorOut) {
    auto* existing = findById(id);
    if (!existing) {
        if (errorOut) *errorOut = "Profile not found.";
        return false;
    }
    GameProfile copy = *existing;
    copy.name = newName.trimmed();
    const bool ok = updateProfile(copy, errorOut);
    if (ok) {
        emit logMessage(LogSeverity::Info, "Profiles", QString("Renamed profile [%1] to '%2'.").arg(id.left(8), copy.name));
    }
    return ok;
}

QString ProfileRepository::duplicateProfile(const QString& sourceId, const QString& newName, QString* errorOut) {
    const auto* origPtr = findById(sourceId);
    if (!origPtr) {
        if (errorOut) *errorOut = "Source profile not found.";
        return {};
    }

    // Copy by value before createProfile() mutates/reallocates m_profiles
    const GameProfile orig = *origPtr;
    GameProfile copy = orig;
    copy.id.clear();
    copy.name = newName.trimmed().isEmpty() ? (orig.name + " (Copy)") : newName.trimmed();
    if (copy.origin == ProfileOrigin::StandardVersion) {
        copy.origin = ProfileOrigin::CustomProfile;
    }
    copy.sourceMetadata = "Duplicated from " + orig.name;
    copy.customIconPath.clear();
    copy.coverImagePath.clear();

    const QString newId = createProfile(copy, errorOut);
    if (newId.isEmpty()) return {};

    // Safely copy mutable game files into independent directory (skipping symlinks)
    if (m_paths && !orig.gameDir.isEmpty()) {
        QString copyErr;
        if (!DataPaths::safeCopyDirectoryNoSymlinks(orig.gameDir, m_paths->profileGameDir(newId), &copyErr)) {
            emit logMessage(LogSeverity::Warning, "Profiles",
                            QString("Duplicated profile '%1' created, but some game files failed to copy: %2").arg(copy.name, copyErr));
        }
    }

    // Copy managed custom icon / cover into separate files owned by the new profile
    if (m_paths) {
        if (!orig.customIconPath.isEmpty() && QFile::exists(orig.customIconPath)) {
            QDir().mkpath(m_paths->iconsDir());
            const QString dstIcon = m_paths->iconsDir() + "/" + newId + ".png";
            if (QFile::copy(orig.customIconPath, dstIcon)) {
                setProfileIcon(newId, orig.iconKey, dstIcon);
            }
        }
        if (!orig.coverImagePath.isEmpty() && QFile::exists(orig.coverImagePath)) {
            QDir().mkpath(m_paths->coversDir());
            const QString dstCover = m_paths->coversDir() + "/" + newId + ".png";
            if (QFile::copy(orig.coverImagePath, dstCover)) {
                setProfileCover(newId, orig.coverKey, dstCover);
            }
        }
    }

    refreshDiskContent(newId);
    emit logMessage(LogSeverity::Info, "Profiles",
                    QString("Duplicated profile '%1' -> '%2' with independent game directory.").arg(orig.name, copy.name));
    return newId;
}

void ProfileRepository::removeManagedFileIfOwned(const QString& expectedParentDir, const QString& absFilePath) const {
    if (absFilePath.isEmpty() || expectedParentDir.isEmpty()) return;
    if (!DataPaths::isPathStrictlyInside(expectedParentDir, absFilePath)) return;
    QFileInfo fi(absFilePath);
    if (fi.exists() && fi.isFile() && !fi.isSymLink()) {
        QFile::remove(fi.canonicalFilePath());
    }
}

bool ProfileRepository::deleteProfile(const QString& id, bool deleteLocalFiles, QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not open.";
        return false;
    }
    if (!DataPaths::isValidProfileId(id)) {
        if (errorOut) *errorOut = "Invalid profile identifier.";
        return false;
    }

    int idx = -1;
    for (int i = 0; i < m_profiles.size(); ++i) {
        if (m_profiles[i].id == id) { idx = i; break; }
    }
    if (idx < 0) {
        if (errorOut) *errorOut = "Profile not found.";
        return false;
    }

    const GameProfile victim = m_profiles[idx];

    if (!m_db->beginTransaction()) {
        if (errorOut) *errorOut = "Failed to start delete transaction.";
        return false;
    }
    QSqlQuery q(m_db->connection());
    q.prepare("DELETE FROM profiles WHERE id = ?");
    q.addBindValue(id);
    if (!q.exec() || !m_db->commitTransaction()) {
        const QString err = q.lastError().isValid() ? q.lastError().text() : "Failed to commit profile deletion.";
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = err;
        return false;
    }

    if (deleteLocalFiles && m_paths) {
        QString rmErr;
        const QString profRoot = m_paths->profileRootDir(id);
        if (!DataPaths::safeRemoveDirectoryInside(m_paths->profilesDir(), profRoot, &rmErr)) {
            emit logMessage(LogSeverity::Warning, "Profiles",
                            QString("Profile '%1' removed from database, but local directory cleanup reported: %2").arg(victim.name, rmErr));
        }
        removeManagedFileIfOwned(m_paths->iconsDir(), victim.customIconPath);
        removeManagedFileIfOwned(m_paths->coversDir(), victim.coverImagePath);
    }

    m_profiles.removeAt(idx);
    emit logMessage(LogSeverity::Info, "Profiles",
                    QString("Deleted profile '%1' (%2).")
                        .arg(victim.name, deleteLocalFiles ? "launcher record + isolated game directory" : "launcher record only; local files kept"));
    emit profileRemoved(id);
    emit profilesChanged();
    return true;
}

bool ProfileRepository::setProfileIcon(const QString& id, const QString& iconKey, const QString& managedIconPath, QString* errorOut) {
    auto* existing = findById(id);
    if (!existing) {
        if (errorOut) *errorOut = "Profile not found.";
        return false;
    }
    const QString oldIcon = existing->customIconPath;
    GameProfile copy = *existing;
    if (!iconKey.isEmpty()) copy.iconKey = iconKey;
    copy.customIconPath = managedIconPath;
    const bool ok = updateProfile(copy, errorOut);
    if (ok && m_paths && !oldIcon.isEmpty() && oldIcon != managedIconPath) {
        removeManagedFileIfOwned(m_paths->iconsDir(), oldIcon);
    }
    return ok;
}

bool ProfileRepository::setProfileCover(const QString& id, const QString& coverKey, const QString& managedCoverPath, QString* errorOut) {
    auto* existing = findById(id);
    if (!existing) {
        if (errorOut) *errorOut = "Profile not found.";
        return false;
    }
    const QString oldCover = existing->coverImagePath;
    GameProfile copy = *existing;
    if (!coverKey.isEmpty()) copy.coverKey = coverKey;
    copy.coverImagePath = managedCoverPath;
    const bool ok = updateProfile(copy, errorOut);
    if (ok && m_paths && !oldCover.isEmpty() && oldCover != managedCoverPath) {
        removeManagedFileIfOwned(m_paths->coversDir(), oldCover);
    }
    return ok;
}

void ProfileRepository::refreshDiskContent(const QString& id) {
    if (auto* p = findById(id)) {
        populateDiskContent(*p);
        emit profileUpdated(id);
    }
}

void ProfileRepository::populateDiskContent(GameProfile& p) const {
    p.mods.clear();
    p.worlds.clear();
    p.resourcePacks.clear();
    p.shaderPacks.clear();
    p.dataPacks.clear();
    p.texturePacks.clear();

    if (p.gameDir.isEmpty()) return;

    // Read-only scan of isolated profile game subdirectories
    {
        QDir modsDir(p.gameDir + "/mods");
        if (modsDir.exists()) {
            const auto entries = modsDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
            for (const auto& fi : entries) {
                const QString fname = fi.fileName();
                if (!fname.endsWith(".jar", Qt::CaseInsensitive) && !fname.endsWith(".jar.disabled", Qt::CaseInsensitive)) continue;
                const bool enabled = !fname.endsWith(".disabled", Qt::CaseInsensitive);
                QString base = fname;
                if (base.endsWith(".disabled", Qt::CaseInsensitive)) base.chop(9);
                if (base.endsWith(".jar", Qt::CaseInsensitive)) base.chop(4);
                ModItem m;
                m.id = "disk-" + fname;
                m.name = base;
                m.fileName = fname;
                m.version = "Local file";
                m.latestVersion = "Local file";
                m.author = "Local";
                m.source = "Local JAR";
                m.enabled = enabled;
                m.side = ModSide::Unknown;
                m.compat = CompatState::UnknownCompatibility;
                m.sizeText = formatBytes(fi.size());
                m.iconColor = "#72D6A0";
                p.mods.push_back(m);
            }
        }
    }

    auto scanPacks = [&](const QString& subdir, const QString& typeLabel, QVector<PackItem>& dest) {
        QDir dir(p.gameDir + "/" + subdir);
        if (!dir.exists()) return;
        const auto entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const auto& fi : entries) {
            PackItem item;
            item.id = "disk-" + subdir + "-" + fi.fileName();
            item.name = fi.fileName();
            item.version = "Local";
            item.latestVersion = "Local";
            item.author = "Local";
            item.type = typeLabel;
            item.source = "Local";
            item.enabled = !fi.fileName().endsWith(".disabled", Qt::CaseInsensitive);
            item.compat = CompatState::Compatible;
            item.sizeText = fi.isDir() ? "Folder" : formatBytes(fi.size());
            item.compatNote = "Local file";
            dest.push_back(item);
        }
    };

    scanPacks("resourcepacks", "ResourcePack", p.resourcePacks);
    scanPacks("shaderpacks", "ShaderPack", p.shaderPacks);
    scanPacks("datapacks", "DataPack", p.dataPacks);

    {
        QDir savesDir(p.gameDir + "/saves");
        if (savesDir.exists()) {
            const auto entries = savesDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
            for (const auto& fi : entries) {
                WorldItem w;
                w.id = "disk-world-" + fi.fileName();
                w.name = fi.fileName();
                w.folderName = fi.fileName();
                w.mcVersion = p.mcVersion;
                w.lastModified = fi.lastModified().toString("yyyy-MM-dd HH:mm");
                w.sizeText = "Folder";
                w.gameMode = "Local Save";
                w.compatibilityNote = "Isolated profile save";
                p.worlds.push_back(w);
            }
        }
    }
}

QStringList ProfileRepository::profileNamesReferencingAccount(const QString& accountId) const {
    QStringList names;
    if (accountId.isEmpty()) return names;
    for (const auto& p : m_profiles) {
        if (p.accountOverrideId == accountId) names.push_back(p.name);
    }
    return names;
}

int ProfileRepository::clearAccountOverrideReferences(const QString& accountId) {
    if (accountId.isEmpty() || !m_db || !m_db->isOpen()) return 0;
    int affected = 0;
    for (const auto& p : m_profiles) {
        if (p.accountOverrideId == accountId) ++affected;
    }
    if (affected == 0) return 0;

    QSqlQuery q(m_db->connection());
    q.prepare("UPDATE profiles SET account_override_id = '' WHERE account_override_id = ?");
    q.addBindValue(accountId);
    if (!q.exec()) return 0;

    for (auto& p : m_profiles) {
        if (p.accountOverrideId == accountId) {
            p.accountOverrideId.clear();
            emit profileUpdated(p.id);
        }
    }
    emit profilesChanged();
    return affected;
}

static bool javaPathMatches(const QString& profileJavaPath, const QString& exePath, const QString& canonPath) {
    if (profileJavaPath.isEmpty()) return false;
    if (profileJavaPath == exePath) return true;
    if (!canonPath.isEmpty() && profileJavaPath == canonPath) return true;
    const QString profCanon = QFileInfo(profileJavaPath).canonicalFilePath();
    if (!profCanon.isEmpty() && (profCanon == exePath || (!canonPath.isEmpty() && profCanon == canonPath))) {
        return true;
    }
    return false;
}

QStringList ProfileRepository::profileNamesReferencingJavaPath(const QString& executablePath,
                                                               const QString& canonicalPath) const {
    QStringList names;
    if (executablePath.isEmpty() && canonicalPath.isEmpty()) return names;
    for (const auto& p : m_profiles) {
        if (p.javaOverrideMode == JavaOverrideMode::ManualPath &&
            javaPathMatches(p.javaPath, executablePath, canonicalPath)) {
            names.push_back(p.name);
        }
    }
    return names;
}

int ProfileRepository::clearJavaPathReferences(const QString& executablePath, const QString& canonicalPath) {
    if ((executablePath.isEmpty() && canonicalPath.isEmpty()) || !m_db || !m_db->isOpen()) return 0;
    int affected = 0;
    if (!m_db->beginTransaction()) return 0;

    for (auto& p : m_profiles) {
        if (p.javaOverrideMode == JavaOverrideMode::ManualPath &&
            javaPathMatches(p.javaPath, executablePath, canonicalPath)) {
            QSqlQuery q(m_db->connection());
            q.prepare("UPDATE profiles SET use_global_java = 1, java_override_mode = 0, java_path = '' WHERE id = ?");
            q.addBindValue(p.id);
            if (q.exec()) {
                p.useGlobalJava = true;
                p.javaOverrideMode = JavaOverrideMode::InheritGlobal;
                p.javaPath.clear();
                ++affected;
            }
        }
    }

    if (!m_db->commitTransaction()) {
        m_db->rollbackTransaction();
        return 0;
    }
    if (affected > 0) emit profilesChanged();
    return affected;
}

bool ProfileRepository::setProfileInstallState(const QString& id, ProfileInstallState state, bool persistToDb) {
    auto* p = findById(id);
    if (!p) return false;
    if (p->installState == state && !persistToDb) return true;

    p->installState = state;
    p->installed = (state == ProfileInstallState::Installed);
    p->sizeText = profileInstallStateName(state);

    // Only persist stable states to SQLite (never persist transient Checking/Downloading/Verifying states)
    const bool isStableState = (state == ProfileInstallState::NotInstalled ||
                                state == ProfileInstallState::Installed ||
                                state == ProfileInstallState::Corrupted ||
                                state == ProfileInstallState::Failed);
    if (persistToDb && isStableState && m_db && m_db->isOpen()) {
        QSqlQuery q(m_db->connection());
        q.prepare("UPDATE profiles SET install_state = ?, updated_at = ? WHERE id = ?");
        q.addBindValue(static_cast<int>(state));
        q.addBindValue(nowIsoUtc());
        q.addBindValue(id);
        q.exec();
    }

    emit profileUpdated(id);
    emit profilesChanged();
    return true;
}

bool ProfileRepository::markProfileLastPlayed(const QString& id, const QString& isoTimestamp) {
    auto* p = findById(id);
    if (!p) return false;
    const QString ts = isoTimestamp.trimmed().isEmpty() ? nowIsoUtc() : isoTimestamp.trimmed();
    p->lastPlayed = ts;
    p->updatedAt = ts;

    if (m_db && m_db->isOpen()) {
        QSqlQuery q(m_db->connection());
        q.prepare("UPDATE profiles SET last_played_at = ?, updated_at = ? WHERE id = ?");
        q.addBindValue(ts);
        q.addBindValue(ts);
        q.addBindValue(id);
        q.exec();
    }
    emit profileUpdated(id);
    emit profilesChanged();
    return true;
}

} // namespace hiko
