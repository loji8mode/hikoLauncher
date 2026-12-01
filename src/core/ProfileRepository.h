#pragma once

#include "DataPaths.h"
#include "Database.h"
#include "Models.h"

#include <QObject>
#include <QVector>

namespace hiko {

// Authoritative shared persistent profile repository (§5, §6, §11, §12, §13).
// Backed by SQLite (Database) and isolated per-profile game directories (DataPaths).
class ProfileRepository : public QObject {
    Q_OBJECT
public:
    explicit ProfileRepository(Database* db, const DataPaths* paths, QObject* parent = nullptr);

    bool loadAll(QString* errorOut = nullptr);

    const QVector<GameProfile>& profiles() const { return m_profiles; }
    QVector<GameProfile>& profiles() { return m_profiles; }

    GameProfile* findById(const QString& id);
    const GameProfile* findById(const QString& id) const;

    // CRUD operations — transactional SQLite + isolated filesystem
    QString createProfile(const GameProfile& input, QString* errorOut = nullptr);
    bool updateProfile(const GameProfile& updated, QString* errorOut = nullptr);
    bool renameProfile(const QString& id, const QString& newName, QString* errorOut = nullptr);
    QString duplicateProfile(const QString& sourceId, const QString& newName = QString(), QString* errorOut = nullptr);
    bool deleteProfile(const QString& id, bool deleteLocalFiles, QString* errorOut = nullptr);

    // Media path updates (managed images validated & written into DataPaths::iconsDir / coversDir)
    bool setProfileIcon(const QString& id, const QString& iconKey, const QString& managedIconPath, QString* errorOut = nullptr);
    bool setProfileCover(const QString& id, const QString& coverKey, const QString& managedCoverPath, QString* errorOut = nullptr);

    // Safe reference cleanup / queries (Milestone 2.1)
    int clearAccountOverrideReferences(const QString& accountId);
    QStringList profileNamesReferencingAccount(const QString& accountId) const;
    QStringList profileNamesReferencingJavaPath(const QString& executablePath, const QString& canonicalPath = QString()) const;
    int clearJavaPathReferences(const QString& executablePath, const QString& canonicalPath = QString());

    // Real installation state & last-played updates (Milestone 2.2)
    bool setProfileInstallState(const QString& id, ProfileInstallState state, bool persistToDb = true);
    bool markProfileLastPlayed(const QString& id, const QString& isoTimestamp = QString());

    // Refresh real on-disk content listings (mods, saves, resourcepacks, shaderpacks, datapacks)
    void refreshDiskContent(const QString& id);

signals:
    void profilesChanged();
    void profileUpdated(const QString& id);
    void profileRemoved(const QString& id);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    bool createProfileDirectories(const QString& profileId, QString* errorOut);
    void populateDiskContent(GameProfile& profile) const;
    void removeManagedFileIfOwned(const QString& expectedParentDir, const QString& absFilePath) const;

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    QVector<GameProfile> m_profiles;
};

} // namespace hiko
