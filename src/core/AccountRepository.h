#pragma once

#include "DataPaths.h"
#include "Database.h"
#include "Models.h"

#include <QObject>
#include <QVector>

namespace hiko {

// Authoritative persistent local account repository backed by SQLite (schema v2).
// Clearly distinguishes local offline accounts from future Microsoft OAuth accounts.
// Never creates fictional demonstration accounts or fake Microsoft credentials.
class AccountRepository : public QObject {
    Q_OBJECT
public:
    explicit AccountRepository(Database* db, const DataPaths* paths, QObject* parent = nullptr);

    // Minecraft Java Edition username validation: 3..16 ASCII [A-Za-z0-9_]
    static bool validateUsername(const QString& username, QString* errorOut = nullptr);

    bool loadAll(QString* errorOut = nullptr);

    const QVector<Account>& accounts() const { return m_accounts; }
    QVector<Account>& accounts() { return m_accounts; }

    Account* findById(const QString& id);
    const Account* findById(const QString& id) const;

    QString activeAccountId() const { return m_activeAccountId; }
    const Account* activeAccount() const;
    const Account* defaultAccount() const;

    QString createLocalAccount(const QString& username,
                               const QString& avatarColor = QString(),
                               const QString& avatarPath = QString(),
                               QString* errorOut = nullptr);
    // Upsert an authenticated Microsoft / Minecraft Java Edition account (non-secret metadata only;
    // OAuth/Minecraft tokens are strictly stored in SecretStore, NEVER in SQLite!).
    QString upsertMicrosoftAccount(const QString& minecraftUuid,
                                   const QString& username,
                                   const QString& xuid,
                                   MicrosoftAccountAuthState authState,
                                   bool ownsMinecraftJava,
                                   const QString& tokenExpiresAtIso,
                                   const QString& officialSkinUrl,
                                   const QString& officialSkinVariant,
                                   const QString& officialCapeUrl,
                                   const QString& officialCapeAlias,
                                   const QString& credentialStorageMode,
                                   QString* errorOut = nullptr);
    bool updateMicrosoftAccountSession(const QString& id,
                                       MicrosoftAccountAuthState authState,
                                       bool ownsMinecraftJava,
                                       const QString& tokenExpiresAtIso,
                                       const QString& username = QString(),
                                       const QString& credentialStorageMode = QString(),
                                       QString* errorOut = nullptr);
    bool updateOfficialSkinMetadata(const QString& id,
                                    const QString& officialSkinUrl,
                                    const QString& officialSkinVariant,
                                    const QString& officialCapeUrl,
                                    const QString& officialCapeAlias,
                                    QString* errorOut = nullptr);
    Account* findByMinecraftUuid(const QString& minecraftUuid);
    const Account* findByMinecraftUuid(const QString& minecraftUuid) const;
    bool updateLocalAccount(const QString& id,
                            const QString& newUsername,
                            const QString& avatarColor,
                            const QString& avatarPath,
                            QString* errorOut = nullptr);
    bool renameLocalAccount(const QString& id, const QString& newUsername, QString* errorOut = nullptr);
    bool updateAccountSkin(const QString& id,
                           const QString& managedSkinAbsPath,
                           SkinModel model,
                           const QString& sha256,
                           QString* errorOut = nullptr);
    bool updateAccountSkinSelection(const QString& id,
                                    AccountSkinSource source,
                                    const QString& defaultSkinId,
                                    const QString& managedSkinAbsPath,
                                    SkinModel model,
                                    const QString& sha256,
                                    QString* errorOut = nullptr);
    bool setDefaultAccount(const QString& id, QString* errorOut = nullptr);
    bool setActiveAccount(const QString& id);
    bool deleteAccount(const QString& id, QString* errorOut = nullptr);

signals:
    void accountsChanged();
    void activeAccountChanged(const QString& accountId);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    void reconcileActiveAndDefault();

    Database* m_db = nullptr;
    const DataPaths* m_paths = nullptr;
    QVector<Account> m_accounts;
    QString m_activeAccountId;
};

} // namespace hiko
