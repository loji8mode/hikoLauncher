#include "ServerSupervisorProtocol.h"

#include "ServerMetricsService.h"
#include "ServerProcessManager.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QtEndian>

#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace hiko {

static QString hashDataRootShort(const QString& dataRootDir) {
    const QString canon = QDir::cleanPath(QFileInfo(dataRootDir).absoluteFilePath());
    return QString::fromLatin1(
        QCryptographicHash::hash(canon.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
}

QString ServerSupervisorProtocol::runtimeDirForDataRoot(const QString& dataRootDir) {
    const QString tag = hashDataRootShort(dataRootDir);
    const QString xdgRuntime = qEnvironmentVariable("XDG_RUNTIME_DIR").trimmed();
    if (!xdgRuntime.isEmpty() && QFileInfo(xdgRuntime).isDir() && QFileInfo(xdgRuntime).isWritable()) {
        return QDir::cleanPath(xdgRuntime + "/hikoLauncher-" + tag);
    }
    return QDir::cleanPath(QString("/tmp/hikoLauncher-%1-%2").arg(static_cast<quint64>(::geteuid())).arg(tag));
}

QString ServerSupervisorProtocol::socketPathForDataRoot(const QString& dataRootDir) {
    return runtimeDirForDataRoot(dataRootDir) + "/supervisor.sock";
}

QString ServerSupervisorProtocol::lockFilePathForDataRoot(const QString& dataRootDir) {
    return runtimeDirForDataRoot(dataRootDir) + "/supervisor.lock";
}

QString ServerSupervisorProtocol::metadataFilePathForDataRoot(const QString& dataRootDir) {
    return runtimeDirForDataRoot(dataRootDir) + "/supervisor.meta.json";
}

bool ServerSupervisorProtocol::ensureSecureRuntimeDir(const QString& runtimeDir, QString* errorOut) {
    const QByteArray native = QFile::encodeName(runtimeDir);
    struct stat st{};
    if (::lstat(native.constData(), &st) != 0) {
        const QString parentDir = QFileInfo(runtimeDir).absolutePath();
        if (!parentDir.isEmpty() && !QDir(parentDir).exists() && !QDir().mkpath(parentDir)) {
            if (errorOut) *errorOut = "Failed to create parent runtime directory: " + parentDir;
            return false;
        }
        // Atomic 0700 leaf creation avoids any temporary world-readable window in /tmp fallback
        if (::mkdir(native.constData(), 0700) != 0 && errno != EEXIST) {
            if (errorOut) *errorOut = QString("Failed to create secure supervisor runtime directory '%1': %2")
                                          .arg(runtimeDir, QString::fromLocal8Bit(std::strerror(errno)));
            return false;
        }
        if (::lstat(native.constData(), &st) != 0) {
            if (errorOut) *errorOut = "Failed to inspect runtime directory permissions.";
            return false;
        }
    }
    if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) {
        if (errorOut) *errorOut = "Refusing to use symlink or non-directory as supervisor runtime directory.";
        return false;
    }
    if (st.st_uid != ::geteuid()) {
        if (errorOut) *errorOut = "Supervisor runtime directory is not owned by the current user.";
        return false;
    }
    if (::chmod(native.constData(), 0700) != 0) {
        if (errorOut) *errorOut = QString("Failed to enforce 0700 permissions on runtime directory: %1").arg(std::strerror(errno));
        return false;
    }
    return true;
}

bool ServerSupervisorProtocol::enforceSocketPermissions(const QString& socketPath, QString* errorOut) {
    const QByteArray native = QFile::encodeName(socketPath);
    if (::chmod(native.constData(), 0600) != 0) {
        if (errorOut) *errorOut = QString("Failed to enforce 0600 permissions on supervisor socket: %1").arg(std::strerror(errno));
        return false;
    }
    return true;
}

bool ServerSupervisorProtocol::verifyUnixPeerSameUser(qintptr socketDescriptor,
                                                      quint32* peerUidOut,
                                                      qint64* peerPidOut,
                                                      QString* errorOut) {
    if (socketDescriptor < 0) {
        if (errorOut) *errorOut = "Invalid socket descriptor.";
        return false;
    }
    struct ucred cred{};
    socklen_t len = sizeof(cred);
    if (::getsockopt(static_cast<int>(socketDescriptor), SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) {
        if (errorOut) *errorOut = QString("SO_PEERCRED verification failed: %1").arg(std::strerror(errno));
        return false;
    }
    if (peerUidOut) *peerUidOut = static_cast<quint32>(cred.uid);
    if (peerPidOut) *peerPidOut = static_cast<qint64>(cred.pid);
    if (cred.uid != ::geteuid()) {
        if (errorOut) *errorOut = QString("Rejected IPC peer with mismatched UID %1 (expected %2).")
                                      .arg(cred.uid).arg(::geteuid());
        return false;
    }
    return true;
}

bool ServerSupervisorProtocol::writeSupervisorMetadata(const QString& metaPath,
                                                       const SupervisorIdentity& id,
                                                       QString* errorOut) {
    QJsonObject o;
    o["pid"] = id.pid;
    o["startTimeTicks"] = QString::number(id.startTimeTicks);
    o["protocolVersion"] = id.protocolVersion;
    o["startedAtUtc"] = id.startedAtUtc;
    o["dataRoot"] = id.dataRoot;

    QSaveFile f(metaPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = "Failed writing supervisor metadata: " + f.errorString();
        return false;
    }
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    if (!f.commit()) {
        if (errorOut) *errorOut = "Failed committing supervisor metadata: " + f.errorString();
        return false;
    }
    ::chmod(QFile::encodeName(metaPath).constData(), 0600);
    return true;
}

ServerSupervisorProtocol::SupervisorIdentity ServerSupervisorProtocol::readSupervisorMetadata(const QString& metaPath) {
    SupervisorIdentity id;
    QFile f(metaPath);
    if (!f.open(QIODevice::ReadOnly)) return id;
    const QJsonDocument doc = QJsonDocument::fromJson(f.read(16384));
    if (!doc.isObject()) return id;
    const QJsonObject o = doc.object();
    id.pid = o.value("pid").toVariant().toLongLong();
    id.startTimeTicks = o.value("startTimeTicks").toString().toULongLong();
    id.protocolVersion = o.value("protocolVersion").toInt();
    id.startedAtUtc = o.value("startedAtUtc").toString();
    id.dataRoot = o.value("dataRoot").toString();
    id.valid = (id.pid > 0 && id.startTimeTicks > 0);
    return id;
}

bool ServerSupervisorProtocol::isSupervisorIdentityAlive(const SupervisorIdentity& id) {
    if (!id.valid || id.pid <= 0 || id.startTimeTicks == 0) return false;
    bool reused = false;
    const auto rd = ServerMetricsService::readLinuxProcessMetrics(id.pid, false, id.startTimeTicks, &reused);
    return rd.valid && !reused;
}

bool ServerSupervisorProtocol::cleanupStaleSocketIfDead(const QString& dataRootDir, QString* noteOut) {
    const QString sockPath = socketPathForDataRoot(dataRootDir);
    const QString metaPath = metadataFilePathForDataRoot(dataRootDir);
    const QString lockPath = lockFilePathForDataRoot(dataRootDir);
    if (!QFileInfo::exists(sockPath) && !QFileInfo::exists(metaPath)) return false;

    const auto id = readSupervisorMetadata(metaPath);
    if (isSupervisorIdentityAlive(id)) {
        return false; // Live supervisor — NEVER touch its socket!
    }

    QLockFile probeLock(lockPath);
    probeLock.setStaleLockTime(0);
    if (!probeLock.tryLock(50)) {
        return false; // Another process holds the supervisor lock right now
    }
    bool cleaned = false;
    if (QFileInfo::exists(sockPath)) {
        cleaned |= QFile::remove(sockPath);
    }
    if (QFileInfo::exists(metaPath)) {
        cleaned |= QFile::remove(metaPath);
    }
    probeLock.unlock();
    if (cleaned && noteOut) {
        *noteOut = "Cleaned stale supervisor socket from an exited previous supervisor process.";
    }
    return cleaned;
}

QByteArray ServerSupervisorProtocol::encodeFrame(const QJsonObject& obj) {
    const QByteArray payload = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    const quint32 len = static_cast<quint32>(payload.size());
    QByteArray out(4 + payload.size(), Qt::Uninitialized);
    qToBigEndian(len, reinterpret_cast<uchar*>(out.data()));
    std::memcpy(out.data() + 4, payload.constData(), static_cast<size_t>(payload.size()));
    return out;
}

bool ServerSupervisorProtocol::extractFrames(QByteArray& buffer,
                                             QVector<QJsonObject>& outFrames,
                                             QString* errorOut) {
    while (buffer.size() >= 4) {
        const quint32 len = qFromBigEndian<quint32>(reinterpret_cast<const uchar*>(buffer.constData()));
        if (len == 0 || len > kMaxFrameBytes) {
            if (errorOut) *errorOut = QString("Rejected invalid IPC frame length (%1 bytes; max %2).")
                                          .arg(len).arg(kMaxFrameBytes);
            buffer.clear();
            return false;
        }
        if (static_cast<quint32>(buffer.size() - 4) < len) {
            return true; // Wait for remaining bytes
        }
        const QByteArray payload = buffer.mid(4, static_cast<int>(len));
        buffer.remove(0, 4 + static_cast<int>(len));

        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(payload, &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            if (errorOut) *errorOut = "Rejected malformed JSON IPC frame: " + pe.errorString();
            return false;
        }
        const QJsonObject obj = doc.object();
        const int ver = obj.value("v").toInt(-1);
        if (ver != kProtocolVersion) {
            if (errorOut) *errorOut = QString("Rejected unsupported IPC protocol version %1 (expected %2).")
                                          .arg(ver).arg(kProtocolVersion);
            return false;
        }
        outFrames.push_back(obj);
    }
    return true;
}

bool ServerSupervisorProtocol::isAllowedCommand(const QString& cmd) {
    static const QSet<QString> kAllowed = {
        QStringLiteral("ping"),
        QStringLiteral("list_servers"),
        QStringLiteral("start_server"),
        QStringLiteral("stop_server"),
        QStringLiteral("force_stop_server"),
        QStringLiteral("restart_server"),
        QStringLiteral("send_command"),
        QStringLiteral("sample_tps"),
        QStringLiteral("get_console"),
        QStringLiteral("get_metrics"),
        QStringLiteral("stop_all_servers"),
        QStringLiteral("shutdown_supervisor")
    };
    return kAllowed.contains(cmd);
}

bool ServerSupervisorProtocol::validateRequest(const QJsonObject& req, QString* errorOut) {
    if (req.value("v").toInt(-1) != kProtocolVersion) {
        if (errorOut) *errorOut = "Invalid protocol version.";
        return false;
    }
    if (req.value("type").toString() != QStringLiteral("req")) {
        if (errorOut) *errorOut = "Expected message type 'req'.";
        return false;
    }
    const QString reqId = req.value("id").toString().trimmed();
    if (reqId.isEmpty() || reqId.size() > 64) {
        if (errorOut) *errorOut = "Missing or invalid request ID.";
        return false;
    }
    const QString cmd = req.value("cmd").toString().trimmed();
    if (!isAllowedCommand(cmd)) {
        if (errorOut) *errorOut = QString("Unsupported or disallowed supervisor command '%1'.").arg(cmd);
        return false;
    }
    const QJsonObject params = req.value("params").toObject();
    // Reject arbitrary filesystem paths or raw PIDs passed by untrusted callers (§14)
    if (params.contains("path") || params.contains("executable") || params.contains("shell") || params.contains("pid")) {
        if (errorOut) *errorOut = "Disallowed parameter in supervisor IPC request.";
        return false;
    }

    static const QSet<QString> kNeedsServerId = {
        QStringLiteral("start_server"), QStringLiteral("stop_server"),
        QStringLiteral("force_stop_server"), QStringLiteral("restart_server"),
        QStringLiteral("send_command"), QStringLiteral("sample_tps"),
        QStringLiteral("get_console"), QStringLiteral("get_metrics")
    };
    if (kNeedsServerId.contains(cmd)) {
        const QString sid = params.value("serverId").toString().trimmed();
        if (!DataPaths::isValidServerId(sid)) {
            if (errorOut) *errorOut = "Invalid serverId in supervisor request.";
            return false;
        }
    }
    if (cmd == QStringLiteral("send_command")) {
        const QString rawCmd = params.value("command").toString();
        if (rawCmd.size() > kMaxCommandLength) {
            if (errorOut) *errorOut = "Console command exceeds maximum allowed length.";
            return false;
        }
        QString cleaned;
        if (!ServerProcessManager::sanitizeConsoleCommand(rawCmd, &cleaned, errorOut)) {
            return false;
        }
    }
    return true;
}

QJsonObject ServerSupervisorProtocol::makeRequest(const QString& reqId,
                                                  const QString& cmd,
                                                  const QJsonObject& params) {
    QJsonObject o;
    o["v"] = kProtocolVersion;
    o["type"] = "req";
    o["id"] = reqId;
    o["cmd"] = cmd;
    if (!params.isEmpty()) o["params"] = params;
    return o;
}

QJsonObject ServerSupervisorProtocol::makeResponse(const QString& reqId,
                                                   bool ok,
                                                   const QJsonObject& data,
                                                   const QString& errorMessage) {
    QJsonObject o;
    o["v"] = kProtocolVersion;
    o["type"] = "res";
    o["id"] = reqId;
    o["ok"] = ok;
    if (!data.isEmpty()) o["data"] = data;
    if (!errorMessage.isEmpty()) o["error"] = errorMessage;
    return o;
}

QJsonObject ServerSupervisorProtocol::makeEvent(const QString& eventName, const QJsonObject& payload) {
    QJsonObject o;
    o["v"] = kProtocolVersion;
    o["type"] = "evt";
    o["event"] = eventName;
    o["data"] = payload;
    return o;
}

} // namespace hiko
