#pragma once

#include "Models.h"

#include <QString>

namespace hiko {

// Authoritative Linux XDG directory layout & path-safety utilities for hikoLauncher.
// Strictly isolated from ~/.minecraft, ~/.tlauncher, and Prism Launcher data.
class DataPaths {
public:
    explicit DataPaths(const QString& customRootDir = QString());

    static QString defaultProductionDataRoot(const QString& xdgDataBase = QString());
    static QString defaultDevDataRoot(const QString& xdgDataBase = QString());
    static QString resolveDefaultDataRoot(const QString& xdgDataBase = QString());
    bool isUsingLegacyDevRoot() const;

    QString rootDir() const { return m_rootDir; }
    QString databaseDir() const;
    QString databaseFilePath() const;
    QString profilesDir() const;
    QString profileRootDir(const QString& profileId) const;
    QString profileGameDir(const QString& profileId) const;
    QString profileNativesDir(const QString& profileId) const;
    QString profileLogsDir(const QString& profileId) const;
    QString sharedDir() const;
    QString sharedAssetsDir() const;
    QString sharedAssetsIndexesDir() const;
    QString sharedAssetsObjectsDir() const;
    QString sharedAssetsVirtualDir() const;
    QString sharedLibrariesDir() const;
    QString sharedVersionsDir() const;
    QString sharedVersionDir(const QString& versionId) const;
    QString sharedVersionJsonPath(const QString& versionId) const;
    QString sharedVersionJarPath(const QString& versionId) const;
    QString sharedVersionServerJarPath(const QString& versionId) const;
    QString sharedLogConfigsDir() const;
    QString sharedJavaDir() const;
    QString sharedLoadersDir() const;
    QString sharedLoaderDir(LoaderType loader) const;
    QString sharedLoaderCacheDir(LoaderType loader) const;
    QString sharedLoaderProfileJsonPath(LoaderType loader, const QString& mcVersion, const QString& loaderVersion) const;
    QString sharedLoaderInstallersDir(LoaderType loader) const;
    QString sharedLoaderGeneratedDir(LoaderType loader, const QString& mcVersion, const QString& loaderVersion) const;
    QString mediaDir() const;
    QString iconsDir() const;
    QString coversDir() const;
    QString cacheDir() const;
    QString contentIconsCacheDir() const;
    QString remoteMediaCacheDir() const;
    QString contentStagingDir() const;
    QString contentJournalsDir() const;
    QString modpackStagingDir() const;
    QString presetsStorageDir() const;
    QString skinsDir() const;
    QString defaultSkinsDir() const;
    QString providerSecretsFilePath() const;
    QString manifestCacheFilePath() const;
    QString logsDir() const;
    QString serversDir() const;
    QString serverRootDir(const QString& serverId) const;
    QString serverRuntimeDir(const QString& serverId) const;
    QString serverModsDir(const QString& serverId) const;
    QString serverConfigDir(const QString& serverId) const;
    QString serverLogsDir(const QString& serverId) const;
    QString serverStagingDir() const;
    QString backupsDir() const;

    // Resolve a relative path stored in SQLite (e.g., "media/covers/<id>.png") to absolute path
    QString resolveManagedPath(const QString& storedPath) const;
    // Convert an absolute path inside rootDir() into a portable relative path
    QString toRelativePath(const QString& absolutePath) const;

    // Security & path safety validators (§12)
    static bool isValidProfileId(const QString& profileId);
    static bool isValidServerId(const QString& serverId) { return isValidProfileId(serverId); }
    static bool isValidVersionId(const QString& versionId);
    static bool isValidLoaderVersion(const QString& loaderVersion);
    static bool isSafeSingleFileName(const QString& fileName);
    static bool isSafeRelativePath(const QString& relPath);
    static bool isPathStrictlyInside(const QString& parentDir, const QString& candidatePath);
    static bool isPublicRemoteHttpsUrl(const QString& rawUrl, QString* reasonOut = nullptr);
    static bool safeRemoveDirectoryInside(const QString& expectedParentDir,
                                          const QString& targetDir,
                                          QString* errorOut = nullptr);
    static bool safeCopyDirectoryNoSymlinks(const QString& sourceDir,
                                            const QString& destinationDir,
                                            QString* errorOut = nullptr);

private:
    QString m_rootDir;
};

} // namespace hiko
