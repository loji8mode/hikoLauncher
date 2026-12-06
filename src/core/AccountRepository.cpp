#include "AccountRepository.h"

#include <QDateTime>
#include <QFile>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace hiko {

static QString nowUtcIso() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

static QString nonNullStr(const QString& s) {
    return s.isNull() ? QStringLiteral("") : s;
}

static QString pickDefaultAvatarColor(int index) {
    static const QStringList palette = {"#72D6A0", "#E99ABB", "#7FB4E8", "#E6B86A", "#B39DDB", "#80CBC4"};
    return palette[index % palette.size()];
}

AccountRepository::AccountRepository(Database* db, const DataPaths* paths, QObject* parent)
    : QObject(parent), m_db(db), m_paths(paths) {}

bool AccountRepository::validateUsername(const QString& username, QString* errorOut) {
    const QString trimmed = username.trimmed();
    if (trimmed.isEmpty()) {
        if (errorOut) *errorOut = "Username cannot be empty.";
        return false;
    }
    if (trimmed.size() < 3 || trimmed.size() > 16) {
        if (errorOut) *errorOut = "Minecraft usernames must be between 3 and 16 characters long.";
        return false;
    }
    static const QRegularExpression validRx(QStringLiteral("^[A-Za-z0-9_]{3,16}$"));
    if (!validRx.match(trimmed).hasMatch()) {
        if (errorOut) *errorOut = "Minecraft usernames may only contain ASCII letters (A-Z, a-z), digits (0-9), and underscores (_).";
        return false;
    }
    return true;
}

bool AccountRepository::loadAll(QString* errorOut) {
    m_accounts.clear();
    m_activeAccountId.clear();

    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not open.";
        return false;
    }

    QSqlQuery q(m_db->connection());
    const QString sql =
        "SELECT id, username, account_type, is_default, avatar_color, avatar_path, created_at, updated_at, last_used_at, "
        "skin_path, skin_model, skin_sha256, skin_updated_at, skin_source, default_skin_id "
        "FROM accounts ORDER BY created_at ASC";
    if (!q.exec(sql)) {
        if (errorOut) *errorOut = "Failed to load accounts: " + q.lastError().text();
        return false;
    }

    while (q.next()) {
        Account a;
        a.id = q.value(0).toString();
        a.username = q.value(1).toString();
        a.type = static_cast<AccountType>(q.value(2).toInt());
        a.isDefault = q.value(3).toInt() != 0;
        a.avatarColor = q.value(4).toString();
        if (a.avatarColor.isEmpty()) a.avatarColor = "#72D6A0";
        const QString storedAvatar = q.value(5).toString();
        a.avatarPath = m_paths ? m_paths->resolveManagedPath(storedAvatar) : storedAvatar;
        a.createdAt = q.value(6).toString();
        a.updatedAt = q.value(7).toString();
        a.lastUsed = q.value(8).isNull() ? QString() : q.value(8).toString();
        const QString storedSkin = q.value(9).toString();
        a.skinPath = storedSkin.isEmpty() ? QString() : (m_paths ? m_paths->resolveManagedPath(storedSkin) : storedSkin);
        a.skinModel = (q.value(10).toInt() == static_cast<int>(SkinModel::Slim)) ? SkinModel::Slim : SkinModel::Classic;
        a.skinSha256 = q.value(11).toString();
        a.skinUpdatedAt = q.value(12).toString();
        a.skinSource = accountSkinSourceFromKey(q.value(13).toString());
        a.defaultSkinId = q.value(14).toString().trimmed().toLower();
        if (a.skinSource == AccountSkinSource::AutoDefault && !a.skinPath.isEmpty()) {
            a.skinSource = AccountSkinSource::Custom;
        }
        a.statusText = (a.type == AccountType::Local)
                           ? "Local offline account (for offline & offline-compatible servers)"
                           : "Microsoft account (authentication pending)";
        m_accounts.push_back(a);
    }

    m_activeAccountId = m_db->getRelationValue("active_account_id");
    reconcileActiveAndDefault();
    emit accountsChanged();
    return true;
}

Account* AccountRepository::findById(const QString& id) {
    for (auto& a : m_accounts) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

const Account* AccountRepository::findById(const QString& id) const {
    for (const auto& a : m_accounts) {
        if (a.id == id) return &a;
    }
    return nullptr;
}

const Account* AccountRepository::activeAccount() const {
    if (const auto* a = findById(m_activeAccountId)) return a;
    if (const auto* d = defaultAccount()) return d;
    return m_accounts.isEmpty() ? nullptr : &m_accounts.first();
}

const Account* AccountRepository::defaultAccount() const {
    for (const auto& a : m_accounts) {
        if (a.isDefault) return &a;
    }
    return nullptr;
}

void AccountRepository::reconcileActiveAndDefault() {
    if (m_accounts.isEmpty()) {
        m_activeAccountId.clear();
        if (m_db && m_db->isOpen()) m_db->setRelationValue("active_account_id", "");
        return;
    }

    // Ensure at least one default account exists when accounts are present
    if (!defaultAccount()) {
        m_accounts.first().isDefault = true;
        if (m_db && m_db->isOpen()) {
            QSqlQuery q(m_db->connection());
            q.prepare("UPDATE accounts SET is_default = 1 WHERE id = ?");
            q.addBindValue(m_accounts.first().id);
            q.exec();
        }
    }

    if (!findById(m_activeAccountId)) {
        const auto* def = defaultAccount();
        m_activeAccountId = def ? def->id : m_accounts.first().id;
        if (m_db && m_db->isOpen()) {
            m_db->setRelationValue("active_account_id", m_activeAccountId);
        }
    }
}

QString AccountRepository::createLocalAccount(const QString& username,
                                              const QString& avatarColor,
                                              const QString& avatarPath,
                                              QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not available.";
        return {};
    }

    const QString trimmed = username.trimmed();
    if (!validateUsername(trimmed, errorOut)) return {};

    Account a;
    a.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    a.username = trimmed;
    a.type = AccountType::Local;
    a.isDefault = m_accounts.isEmpty();
    a.avatarColor = avatarColor.trimmed().isEmpty() ? pickDefaultAvatarColor(m_accounts.size()) : avatarColor.trimmed();
    a.avatarPath = avatarPath;
    a.createdAt = nowUtcIso();
    a.updatedAt = a.createdAt;
    a.statusText = "Local offline account (for offline & offline-compatible servers)";

    const QString storedAvatar = m_paths ? m_paths->toRelativePath(a.avatarPath) : a.avatarPath;

    if (!m_db->beginTransaction()) {
        if (errorOut) *errorOut = "Failed to begin database transaction.";
        return {};
    }

    QSqlQuery q(m_db->connection());
    q.prepare("INSERT INTO accounts(id, username, account_type, is_default, avatar_color, avatar_path, created_at, updated_at, last_used_at) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, NULL)");
    q.addBindValue(nonNullStr(a.id));
    q.addBindValue(nonNullStr(a.username));
    q.addBindValue(static_cast<int>(a.type));
    q.addBindValue(a.isDefault ? 1 : 0);
    q.addBindValue(nonNullStr(a.avatarColor));
    q.addBindValue(nonNullStr(storedAvatar));
    q.addBindValue(nonNullStr(a.createdAt));
    q.addBindValue(nonNullStr(a.updatedAt));

    if (!q.exec()) {
        const QString err = "Failed to create local account: " + q.lastError().text();
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = err;
        return {};
    }

    const bool makeActive = m_activeAccountId.isEmpty() || m_accounts.isEmpty();
    if (makeActive) {
        m_db->setRelationValue("active_account_id", a.id);
    }

    if (!m_db->commitTransaction()) {
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = "Failed to commit local account creation.";
        return {};
    }

    m_accounts.push_back(a);
    if (makeActive) {
        m_activeAccountId = a.id;
        emit activeAccountChanged(m_activeAccountId);
    }

    emit logMessage(LogSeverity::Info, "Accounts",
                    QString("Created local offline account '%1' [id=%2].").arg(a.username, a.id.left(8)));
    emit accountsChanged();
    return a.id;
}

bool AccountRepository::updateLocalAccount(const QString& id,
                                           const QString& newUsername,
                                           const QString& avatarColor,
                                           const QString& avatarPath,
                                           QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not available.";
        return false;
    }

    auto* acc = findById(id);
    if (!acc) {
        if (errorOut) *errorOut = "Account not found.";
        return false;
    }
    if (acc->type != AccountType::Local) {
        if (errorOut) *errorOut = "Only local accounts can be edited directly.";
        return false;
    }

    const QString trimmed = newUsername.trimmed();
    if (!validateUsername(trimmed, errorOut)) return false;

    const QString color = avatarColor.trimmed().isEmpty() ? acc->avatarColor : avatarColor.trimmed();
    const QString storedAvatar = m_paths ? m_paths->toRelativePath(avatarPath) : avatarPath;
    const QString ts = nowUtcIso();

    if (!m_db->beginTransaction()) {
        if (errorOut) *errorOut = "Failed to begin account update transaction.";
        return false;
    }

    QSqlQuery q(m_db->connection());
    q.prepare("UPDATE accounts SET username = ?, avatar_color = ?, avatar_path = ?, updated_at = ? WHERE id = ?");
    q.addBindValue(nonNullStr(trimmed));
    q.addBindValue(nonNullStr(color));
    q.addBindValue(nonNullStr(storedAvatar));
    q.addBindValue(nonNullStr(ts));
    q.addBindValue(nonNullStr(id));

    if (!q.exec() || !m_db->commitTransaction()) {
        const QString err = q.lastError().isValid() ? q.lastError().text() : "Failed to commit account update.";
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = err;
        return false;
    }

    acc->username = trimmed;
    acc->avatarColor = color;
    acc->avatarPath = avatarPath;
    acc->updatedAt = ts;

    emit logMessage(LogSeverity::Info, "Accounts",
                    QString("Updated local account [%1] -> '%2'.").arg(id.left(8), acc->username));
    emit accountsChanged();
    return true;
}

bool AccountRepository::renameLocalAccount(const QString& id, const QString& newUsername, QString* errorOut) {
    const auto* acc = findById(id);
    if (!acc) {
        if (errorOut) *errorOut = "Account not found.";
        return false;
    }
    return updateLocalAccount(id, newUsername, acc->avatarColor, acc->avatarPath, errorOut);
}

bool AccountRepository::updateAccountSkin(const QString& id,
                                          const QString& managedSkinAbsPath,
                                          SkinModel model,
                                          const QString& sha256,
                                          QString* errorOut) {
    const auto* acc = findById(id);
    AccountSkinSource src = AccountSkinSource::AutoDefault;
    QString defId;
    if (!managedSkinAbsPath.trimmed().isEmpty()) {
        src = AccountSkinSource::Custom;
    } else if (acc && acc->skinSource == AccountSkinSource::StandardDefault && !acc->defaultSkinId.isEmpty()) {
        src = AccountSkinSource::StandardDefault;
        defId = acc->defaultSkinId;
    }
    return updateAccountSkinSelection(id, src, defId, managedSkinAbsPath, model, sha256, errorOut);
}

bool AccountRepository::updateAccountSkinSelection(const QString& id,
                                                   AccountSkinSource source,
                                                   const QString& defaultSkinId,
                                                   const QString& managedSkinAbsPath,
                                                   SkinModel model,
                                                   const QString& sha256,
                                                   QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not available.";
        return false;
    }
    auto* acc = findById(id);
    if (!acc) {
        if (errorOut) *errorOut = "Account not found.";
        return false;
    }
    const QString normDefId = (source == AccountSkinSource::StandardDefault)
                                  ? defaultSkinId.trimmed().toLower()
                                  : QString();
    const QString cleanSkinPath = (source == AccountSkinSource::Custom)
                                      ? managedSkinAbsPath.trimmed()
                                      : QString();
    const QString storedSkin = cleanSkinPath.isEmpty()
                                   ? QString()
                                   : (m_paths ? m_paths->toRelativePath(cleanSkinPath) : cleanSkinPath);
    const QString cleanSha = (source == AccountSkinSource::Custom) ? sha256 : QString();
    const QString ts = nowUtcIso();

    if (!m_db->beginTransaction()) {
        if (errorOut) *errorOut = "Failed to begin skin update transaction.";
        return false;
    }
    QSqlQuery q(m_db->connection());
    q.prepare("UPDATE accounts SET skin_source = ?, default_skin_id = ?, skin_path = ?, skin_model = ?, "
              "skin_sha256 = ?, skin_updated_at = ?, updated_at = ? WHERE id = ?");
    q.addBindValue(nonNullStr(accountSkinSourceKey(source)));
    q.addBindValue(nonNullStr(normDefId));
    q.addBindValue(nonNullStr(storedSkin));
    q.addBindValue(static_cast<int>(model));
    q.addBindValue(nonNullStr(cleanSha));
    q.addBindValue(nonNullStr((source == AccountSkinSource::AutoDefault) ? QString() : ts));
    q.addBindValue(nonNullStr(ts));
    q.addBindValue(nonNullStr(id));

    if (!q.exec() || !m_db->commitTransaction()) {
        const QString err = q.lastError().isValid() ? q.lastError().text() : "Failed to persist account skin.";
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = err;
        return false;
    }

    acc->skinSource = source;
    acc->defaultSkinId = normDefId;
    acc->skinPath = cleanSkinPath;
    acc->skinModel = model;
    acc->skinSha256 = cleanSha;
    acc->skinUpdatedAt = (source == AccountSkinSource::AutoDefault) ? QString() : ts;
    acc->updatedAt = ts;

    QString msg;
    if (source == AccountSkinSource::Custom) {
        msg = QString("Updated local account '%1' [id=%2] custom skin (%3).")
                  .arg(acc->username, id.left(8), skinModelName(model));
    } else if (source == AccountSkinSource::StandardDefault) {
        msg = QString("Set local account '%1' [id=%2] default skin to '%3' (%4).")
                  .arg(acc->username, id.left(8), normDefId, skinModelName(model));
    } else {
        msg = QString("Reset local account '%1' [id=%2] to automatic Minecraft default skin.")
                  .arg(acc->username, id.left(8));
    }
    emit logMessage(LogSeverity::Info, "Accounts", msg);
    emit accountsChanged();
    return true;
}

bool AccountRepository::setDefaultAccount(const QString& id, QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not available.";
        return false;
    }
    if (!findById(id)) {
        if (errorOut) *errorOut = "Account not found.";
        return false;
    }

    if (!m_db->beginTransaction()) {
        if (errorOut) *errorOut = "Failed to begin transaction.";
        return false;
    }

    QSqlQuery clearQ(m_db->connection());
    QSqlQuery setQ(m_db->connection());
    setQ.prepare("UPDATE accounts SET is_default = 1 WHERE id = ?");
    setQ.addBindValue(id);

    if (!clearQ.exec("UPDATE accounts SET is_default = 0") || !setQ.exec() || !m_db->commitTransaction()) {
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = "Failed to update default account.";
        return false;
    }

    for (auto& a : m_accounts) a.isDefault = (a.id == id);
    emit accountsChanged();
    return true;
}

bool AccountRepository::setActiveAccount(const QString& id) {
    if (!findById(id)) return false;
    if (m_activeAccountId == id) return true;
    m_activeAccountId = id;
    if (m_db && m_db->isOpen()) {
        m_db->setRelationValue("active_account_id", id);
    }
    emit activeAccountChanged(id);
    emit accountsChanged();
    return true;
}

bool AccountRepository::deleteAccount(const QString& id, QString* errorOut) {
    if (!m_db || !m_db->isOpen()) {
        if (errorOut) *errorOut = "Database is not available.";
        return false;
    }
    int idx = -1;
    for (int i = 0; i < m_accounts.size(); ++i) {
        if (m_accounts[i].id == id) { idx = i; break; }
    }
    if (idx < 0) {
        if (errorOut) *errorOut = "Account not found.";
        return false;
    }

    const QString deletedName = m_accounts[idx].username;
    const QString deletedSkinPath = m_accounts[idx].skinPath;

    if (!m_db->beginTransaction()) {
        if (errorOut) *errorOut = "Failed to start delete transaction.";
        return false;
    }

    QSqlQuery q(m_db->connection());
    q.prepare("DELETE FROM accounts WHERE id = ?");
    q.addBindValue(id);
    if (!q.exec() || !m_db->commitTransaction()) {
        const QString err = q.lastError().isValid() ? q.lastError().text() : "Failed to delete account.";
        m_db->rollbackTransaction();
        if (errorOut) *errorOut = err;
        return false;
    }

    // Safely remove managed skin file strictly inside skinsDir() after DB commit (§17)
    if (!deletedSkinPath.isEmpty() && m_paths && DataPaths::isPathStrictlyInside(m_paths->skinsDir(), deletedSkinPath)) {
        QFile::remove(deletedSkinPath);
    }

    m_accounts.removeAt(idx);
    const QString prevActive = m_activeAccountId;
    reconcileActiveAndDefault();
    if (prevActive != m_activeAccountId) {
        emit activeAccountChanged(m_activeAccountId);
    }
    emit logMessage(LogSeverity::Info, "Accounts",
                    QString("Deleted local account '%1' [id=%2].").arg(deletedName, id.left(8)));
    emit accountsChanged();
    return true;
}

} // namespace hiko
