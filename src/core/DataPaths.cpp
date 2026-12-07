#include "DataPaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

namespace hiko {

DataPaths::DataPaths(const QString& customRootDir) {
    if (!customRootDir.trimmed().isEmpty()) {
        m_rootDir = QDir::cleanPath(QDir(customRootDir.trimmed()).absolutePath());
    } else {
        m_rootDir = resolveDefaultDataRoot();
    }
}

static QString effectiveXdgDataBase(const QString& overrideBase) {
    if (!overrideBase.trimmed().isEmpty()) {
        return QDir::cleanPath(overrideBase.trimmed());
    }
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (base.isEmpty()) {
        base = QDir::homePath() + "/.local/share";
    }
    return QDir::cleanPath(base);
}

QString DataPaths::defaultProductionDataRoot(const QString& xdgDataBase) {
    return QDir::cleanPath(effectiveXdgDataBase(xdgDataBase) + "/hikoLauncher");
}

QString DataPaths::defaultDevDataRoot(const QString& xdgDataBase) {
    return QDir::cleanPath(effectiveXdgDataBase(xdgDataBase) + "/hikoLauncher-dev");
}

QString DataPaths::resolveDefaultDataRoot(const QString& xdgDataBase) {
    const QString prod = defaultProductionDataRoot(xdgDataBase);
    const QString dev = defaultDevDataRoot(xdgDataBase);
    if (QFileInfo::exists(prod + "/database/hiko.sqlite")) {
        return prod;
    }
    // Non-destructive legacy continuity: if a pre-release hikoLauncher-dev database already exists
    // and no production database has been created yet, continue using it without moving or deleting files.
    if (QFileInfo::exists(dev + "/database/hiko.sqlite")) {
        return dev;
    }
    return prod;
}

bool DataPaths::isUsingLegacyDevRoot() const {
    return QDir::cleanPath(m_rootDir) == defaultDevDataRoot();
}

QString DataPaths::databaseDir() const { return m_rootDir + "/database"; }
QString DataPaths::databaseFilePath() const { return databaseDir() + "/hiko.sqlite"; }
QString DataPaths::profilesDir() const { return m_rootDir + "/profiles"; }

QString DataPaths::profileRootDir(const QString& profileId) const {
    if (!isValidProfileId(profileId)) return {};
    return profilesDir() + "/" + profileId;
}

QString DataPaths::profileGameDir(const QString& profileId) const {
    const QString root = profileRootDir(profileId);
    return root.isEmpty() ? QString() : (root + "/game");
}

QString DataPaths::profileNativesDir(const QString& profileId) const {
    const QString root = profileRootDir(profileId);
    return root.isEmpty() ? QString() : (root + "/natives");
}

QString DataPaths::profileLogsDir(const QString& profileId) const {
    const QString root = profileRootDir(profileId);
    return root.isEmpty() ? QString() : (root + "/logs");
}

QString DataPaths::sharedDir() const { return m_rootDir + "/shared"; }
QString DataPaths::sharedAssetsDir() const { return sharedDir() + "/assets"; }
QString DataPaths::sharedAssetsIndexesDir() const { return sharedAssetsDir() + "/indexes"; }
QString DataPaths::sharedAssetsObjectsDir() const { return sharedAssetsDir() + "/objects"; }
QString DataPaths::sharedAssetsVirtualDir() const { return sharedAssetsDir() + "/virtual"; }
QString DataPaths::sharedLibrariesDir() const { return sharedDir() + "/libraries"; }
QString DataPaths::sharedVersionsDir() const { return sharedDir() + "/versions"; }

QString DataPaths::sharedVersionDir(const QString& versionId) const {
    if (!isValidVersionId(versionId)) return {};
    return sharedVersionsDir() + "/" + versionId;
}

QString DataPaths::sharedVersionJsonPath(const QString& versionId) const {
    const QString dir = sharedVersionDir(versionId);
    return dir.isEmpty() ? QString() : (dir + "/" + versionId + ".json");
}

QString DataPaths::sharedVersionJarPath(const QString& versionId) const {
    const QString dir = sharedVersionDir(versionId);
    return dir.isEmpty() ? QString() : (dir + "/" + versionId + ".jar");
}

QString DataPaths::sharedVersionServerJarPath(const QString& versionId) const {
    const QString dir = sharedVersionDir(versionId);
    return dir.isEmpty() ? QString() : (dir + "/server.jar");
}

QString DataPaths::sharedLogConfigsDir() const { return sharedAssetsDir() + "/log_configs"; }
QString DataPaths::sharedJavaDir() const { return sharedDir() + "/java"; }
QString DataPaths::sharedLoadersDir() const { return sharedDir() + "/loaders"; }

static QString loaderFolderKey(LoaderType loader) {
    switch (loader) {
        case LoaderType::Fabric: return "fabric";
        case LoaderType::Forge: return "forge";
        case LoaderType::NeoForge: return "neoforge";
        case LoaderType::Vanilla: return "vanilla";
    }
    return "vanilla";
}

QString DataPaths::sharedLoaderDir(LoaderType loader) const {
    return sharedLoadersDir() + "/" + loaderFolderKey(loader);
}

QString DataPaths::sharedLoaderCacheDir(LoaderType loader) const {
    return sharedLoaderDir(loader) + "/meta";
}

QString DataPaths::sharedLoaderProfileJsonPath(LoaderType loader,
                                               const QString& mcVersion,
                                               const QString& loaderVersion) const {
    if (!isValidVersionId(mcVersion) || !isValidLoaderVersion(loaderVersion)) return {};
    return sharedLoaderDir(loader) + "/profiles/" + mcVersion + "__" + loaderVersion + ".json";
}

QString DataPaths::sharedLoaderInstallersDir(LoaderType loader) const {
    return sharedLoaderDir(loader) + "/installers";
}

QString DataPaths::sharedLoaderGeneratedDir(LoaderType loader,
                                            const QString& mcVersion,
                                            const QString& loaderVersion) const {
    if (!isValidVersionId(mcVersion) || !isValidLoaderVersion(loaderVersion)) return {};
    return sharedLoaderDir(loader) + "/generated/" + mcVersion + "__" + loaderVersion;
}

QString DataPaths::mediaDir() const { return m_rootDir + "/media"; }
QString DataPaths::iconsDir() const { return mediaDir() + "/icons"; }
QString DataPaths::coversDir() const { return mediaDir() + "/covers"; }
QString DataPaths::cacheDir() const { return m_rootDir + "/cache"; }
QString DataPaths::contentIconsCacheDir() const { return cacheDir() + "/content_icons"; }
QString DataPaths::remoteMediaCacheDir() const { return cacheDir() + "/remote_media"; }
QString DataPaths::contentStagingDir() const { return cacheDir() + "/staging"; }
QString DataPaths::contentJournalsDir() const { return cacheDir() + "/journals"; }
QString DataPaths::modpackStagingDir() const { return cacheDir() + "/modpack_staging"; }
QString DataPaths::presetsStorageDir() const { return m_rootDir + "/presets"; }
QString DataPaths::skinsDir() const { return m_rootDir + "/skins"; }
QString DataPaths::defaultSkinsDir() const { return skinsDir() + "/defaults"; }
QString DataPaths::providerSecretsFilePath() const { return databaseDir() + "/provider_secrets.ini"; }
QString DataPaths::manifestCacheFilePath() const { return cacheDir() + "/mojang_version_manifest_v2.json"; }
QString DataPaths::logsDir() const { return m_rootDir + "/logs"; }
QString DataPaths::serversDir() const { return m_rootDir + "/servers"; }

QString DataPaths::serverRootDir(const QString& serverId) const {
    if (!isValidServerId(serverId)) return {};
    return serversDir() + "/" + serverId;
}

QString DataPaths::serverRuntimeDir(const QString& serverId) const {
    const QString root = serverRootDir(serverId);
    return root.isEmpty() ? QString() : (root + "/server");
}

QString DataPaths::serverModsDir(const QString& serverId) const {
    const QString rt = serverRuntimeDir(serverId);
    return rt.isEmpty() ? QString() : (rt + "/mods");
}

QString DataPaths::serverConfigDir(const QString& serverId) const {
    const QString rt = serverRuntimeDir(serverId);
    return rt.isEmpty() ? QString() : (rt + "/config");
}

QString DataPaths::serverLogsDir(const QString& serverId) const {
    const QString rt = serverRuntimeDir(serverId);
    return rt.isEmpty() ? QString() : (rt + "/logs");
}

QString DataPaths::serverStagingDir() const { return cacheDir() + "/server_staging"; }

QString DataPaths::backupsDir() const { return m_rootDir + "/backups"; }

QString DataPaths::resolveManagedPath(const QString& storedPath) const {
    const QString trimmed = storedPath.trimmed();
    if (trimmed.isEmpty()) return {};
    if (QDir::isAbsolutePath(trimmed)) return QDir::cleanPath(trimmed);
    return QDir::cleanPath(m_rootDir + "/" + trimmed);
}

QString DataPaths::toRelativePath(const QString& absolutePath) const {
    if (absolutePath.trimmed().isEmpty()) return {};
    const QDir root(m_rootDir);
    const QString rel = root.relativeFilePath(QDir::cleanPath(absolutePath));
    if (rel.startsWith("..")) return QDir::cleanPath(absolutePath);
    return rel;
}

bool DataPaths::isValidProfileId(const QString& profileId) {
    if (profileId.isEmpty() || profileId.size() > 64) return false;
    static const QRegularExpression re("^[A-Za-z0-9][A-Za-z0-9_-]{3,63}$");
    return re.match(profileId).hasMatch();
}

bool DataPaths::isValidVersionId(const QString& versionId) {
    if (versionId.isEmpty() || versionId.size() > 96) return false;
    if (versionId.contains("..") || versionId.contains('/') || versionId.contains('\\')) return false;
    static const QRegularExpression rx("^[A-Za-z0-9._ +-]+$");
    return rx.match(versionId).hasMatch();
}

bool DataPaths::isValidLoaderVersion(const QString& loaderVersion) {
    if (loaderVersion.isEmpty() || loaderVersion.size() > 96) return false;
    if (loaderVersion.contains("..") || loaderVersion.contains('/') || loaderVersion.contains('\\')) return false;
    static const QRegularExpression rx("^[A-Za-z0-9._+-]+$");
    return rx.match(loaderVersion).hasMatch();
}

bool DataPaths::isSafeSingleFileName(const QString& fileName) {
    if (fileName.isEmpty() || fileName.size() > 200) return false;
    if (fileName == "." || fileName == "..") return false;
    if (fileName.contains('/') || fileName.contains('\\')) return false;
    for (const QChar& ch : fileName) {
        if (ch.unicode() < 32 || ch.unicode() == 127) return false;
    }
    return true;
}

bool DataPaths::isSafeRelativePath(const QString& relPath) {
    if (relPath.isEmpty()) return false;
    if (relPath.startsWith('/') || relPath.startsWith('\\')) return false;
    if (relPath.contains('\\')) return false;
    const QStringList parts = relPath.split('/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;
    for (const QString& p : parts) {
        if (p == "." || p == "..") return false;
    }
    return true;
}

bool DataPaths::isPathStrictlyInside(const QString& parentDir, const QString& candidatePath) {
    if (parentDir.isEmpty() || candidatePath.isEmpty()) return false;

    QFileInfo parentInfo(parentDir);
    QFileInfo candInfo(candidatePath);

    // Reject symlinks on the target path itself to prevent symlink deletion/write escapes
    if (candInfo.isSymLink()) return false;

    const QString parentCanon = parentInfo.exists() ? parentInfo.canonicalFilePath()
                                                    : QDir::cleanPath(parentInfo.absoluteFilePath());
    if (parentCanon.isEmpty()) return false;

    QString candCheck;
    if (candInfo.exists()) {
        candCheck = candInfo.canonicalFilePath();
    } else {
        // Walk upward to the deepest existing ancestor so intermediate symlinks in non-existent
        // multi-level paths (e.g. <parent>/symlink/newdir/file) cannot bypass containment!
        const QString cleanAbs = QDir::cleanPath(candInfo.absoluteFilePath());
        QString probe = cleanAbs;
        QStringList tailParts;
        while (!probe.isEmpty()) {
            QFileInfo pInfo(probe);
            if (pInfo.isSymLink()) return false;
            if (pInfo.exists()) {
                const QString baseCanon = pInfo.canonicalFilePath();
                if (baseCanon.isEmpty()) return false;
                candCheck = tailParts.isEmpty() ? baseCanon : QDir::cleanPath(baseCanon + "/" + tailParts.join('/'));
                break;
            }
            const QString parent = pInfo.absolutePath();
            if (parent == probe) {
                candCheck = cleanAbs;
                break;
            }
            tailParts.prepend(pInfo.fileName());
            probe = parent;
        }
    }
    if (candCheck.isEmpty()) return false;

    const QString prefix = parentCanon.endsWith('/') ? parentCanon : (parentCanon + "/");
    return candCheck.startsWith(prefix) && candCheck.size() > prefix.size();
}

bool DataPaths::isPublicRemoteHttpsUrl(const QString& rawUrl, QString* reasonOut) {
    const QUrl u(rawUrl.trimmed());
    if (!u.isValid() || u.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0) {
        if (reasonOut) *reasonOut = "URL must be a valid https:// address.";
        return false;
    }
    if (!u.userInfo().isEmpty()) {
        if (reasonOut) *reasonOut = "URL must not contain embedded user credentials.";
        return false;
    }
    const QString host = u.host().trimmed().toLower();
    if (host.isEmpty() || host == QStringLiteral("localhost") || host.endsWith(QStringLiteral(".local"))
        || host.endsWith(QStringLiteral(".internal")) || host.endsWith(QStringLiteral(".localhost"))) {
        if (reasonOut) *reasonOut = "Refused local or private hostname in remote HTTPS URL.";
        return false;
    }
    QHostAddress addr;
    if (addr.setAddress(host)) {
        if (addr.isLoopback() || addr.isLinkLocal() || addr.isMulticast() || addr.isNull()) {
            if (reasonOut) *reasonOut = "Refused loopback, link-local, or multicast IP address in remote URL.";
            return false;
        }
        if (addr.protocol() == QAbstractSocket::IPv4Protocol) {
            const quint32 ip4 = addr.toIPv4Address();
            const quint8 a = static_cast<quint8>((ip4 >> 24) & 0xFFu);
            const quint8 b = static_cast<quint8>((ip4 >> 16) & 0xFFu);
            // Block 0.0.0.0/8, 10.0.0.0/8, 100.64.0.0/10 (CGNAT), 127.0.0.0/8, 169.254.0.0/16,
            // 172.16.0.0/12, 192.168.0.0/16
            if (a == 0 || a == 10 || a == 127 || (a == 100 && b >= 64 && b <= 127)
                || (a == 169 && b == 254) || (a == 172 && b >= 16 && b <= 31)
                || (a == 192 && b == 168)) {
                if (reasonOut) *reasonOut = "Refused private/reserved IPv4 address in remote URL.";
                return false;
            }
        } else if (addr.protocol() == QAbstractSocket::IPv6Protocol) {
            const Q_IPV6ADDR v6 = addr.toIPv6Address();
            // Block Unique Local Addresses fc00::/7 and site-local fec0::/10
            if ((v6[0] & 0xFEu) == 0xFCu || (v6[0] == 0xFEu && (v6[1] & 0xC0u) == 0xC0u)) {
                if (reasonOut) *reasonOut = "Refused private IPv6 address in remote URL.";
                return false;
            }
        }
    }
    return true;
}

static bool removeDirWithoutFollowingSymlinks(const QString& dirPath, QString* errorOut) {
    QFileInfo info(dirPath);
    if (!info.exists() && !info.isSymLink()) return true;
    if (info.isSymLink()) {
        // Remove the symlink itself without recursing into its target
        if (!QFile::remove(dirPath)) {
            if (errorOut) *errorOut = "Failed to remove symbolic link: " + dirPath;
            return false;
        }
        return true;
    }
    if (!info.isDir()) {
        if (!QFile::remove(dirPath)) {
            if (errorOut) *errorOut = "Failed to remove file: " + dirPath;
            return false;
        }
        return true;
    }

    QDir dir(dirPath);
    const auto entries = dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const auto& entry : entries) {
        if (!removeDirWithoutFollowingSymlinks(entry.absoluteFilePath(), errorOut)) {
            return false;
        }
    }
    if (!dir.rmdir(dirPath)) {
        if (errorOut) *errorOut = "Failed to remove directory: " + dirPath;
        return false;
    }
    return true;
}

bool DataPaths::safeRemoveDirectoryInside(const QString& expectedParentDir,
                                          const QString& targetDir,
                                          QString* errorOut) {
    if (!isPathStrictlyInside(expectedParentDir, targetDir)) {
        if (errorOut) *errorOut = "Refused to delete path outside expected managed directory: " + targetDir;
        return false;
    }
    QFileInfo targetInfo(targetDir);
    if (targetInfo.isSymLink()) {
        if (errorOut) *errorOut = "Refused to delete symbolic link profile directory: " + targetDir;
        return false;
    }
    if (!targetInfo.exists()) return true;
    return removeDirWithoutFollowingSymlinks(targetInfo.canonicalFilePath(), errorOut);
}

bool DataPaths::safeCopyDirectoryNoSymlinks(const QString& sourceDir,
                                            const QString& destinationDir,
                                            QString* errorOut) {
    QFileInfo srcInfo(sourceDir);
    if (!srcInfo.exists() || !srcInfo.isDir() || srcInfo.isSymLink()) {
        return true; // Nothing to copy or symlink refused safely
    }
    QDir dstDir(destinationDir);
    if (!dstDir.exists() && !QDir().mkpath(destinationDir)) {
        if (errorOut) *errorOut = "Failed to create destination directory: " + destinationDir;
        return false;
    }

    QDir src(sourceDir);
    const auto entries = src.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const auto& entry : entries) {
        // Never follow symbolic links during duplication to prevent copying external files
        if (entry.isSymLink()) continue;
        const QString destPath = destinationDir + "/" + entry.fileName();
        if (entry.isDir()) {
            if (!safeCopyDirectoryNoSymlinks(entry.absoluteFilePath(), destPath, errorOut)) {
                return false;
            }
        } else if (entry.isFile()) {
            if (QFile::exists(destPath)) QFile::remove(destPath);
            if (!QFile::copy(entry.absoluteFilePath(), destPath)) {
                if (errorOut) *errorOut = "Failed to copy file: " + entry.fileName();
                return false;
            }
        }
    }
    return true;
}

} // namespace hiko
