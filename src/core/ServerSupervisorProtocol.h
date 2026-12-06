#pragma once

#include "DataPaths.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

namespace hiko {

// Versioned, bounded, same-user authenticated local Unix-domain socket IPC protocol
// for hikoServerSupervisor (Milestone 4.2B, §§10-14).
class ServerSupervisorProtocol {
public:
    static constexpr int kProtocolVersion = 1;
    static constexpr quint32 kMaxFrameBytes = 1024u * 1024u; // 1 MiB strict upper bound
    static constexpr int kMaxCommandLength = 2048;

    // Deterministic, owner-only (0700) runtime directory & socket path for a given DataPaths root.
    static QString runtimeDirForDataRoot(const QString& dataRootDir);
    static QString socketPathForDataRoot(const QString& dataRootDir);
    static QString lockFilePathForDataRoot(const QString& dataRootDir);
    static QString metadataFilePathForDataRoot(const QString& dataRootDir);

    // Ensure runtime directory exists with strict 0700 permissions (owner only).
    static bool ensureSecureRuntimeDir(const QString& runtimeDir, QString* errorOut = nullptr);
    // Restrict socket file permissions to 0600 (owner read/write only).
    static bool enforceSocketPermissions(const QString& socketPath, QString* errorOut = nullptr);

    // Linux SO_PEERCRED same-user verification on an accepted Unix-domain socket FD (§14).
    static bool verifyUnixPeerSameUser(qintptr socketDescriptor,
                                       quint32* peerUidOut = nullptr,
                                       qint64* peerPidOut = nullptr,
                                       QString* errorOut = nullptr);

    // Read/write supervisor identity metadata (PID + /proc startTimeTicks) for stale-socket validation (§13-14).
    struct SupervisorIdentity {
        bool valid = false;
        qint64 pid = 0;
        quint64 startTimeTicks = 0;
        int protocolVersion = 0;
        QString startedAtUtc;
        QString dataRoot;
    };
    static bool writeSupervisorMetadata(const QString& metaPath, const SupervisorIdentity& id, QString* errorOut = nullptr);
    static SupervisorIdentity readSupervisorMetadata(const QString& metaPath);
    static bool isSupervisorIdentityAlive(const SupervisorIdentity& id);
    static bool cleanupStaleSocketIfDead(const QString& dataRootDir, QString* noteOut = nullptr);

    // Length-prefixed JSON framing (4-byte BE uint32 length + UTF-8 JSON object)
    static QByteArray encodeFrame(const QJsonObject& obj);
    static bool extractFrames(QByteArray& buffer,
                              QVector<QJsonObject>& outFrames,
                              QString* errorOut = nullptr);

    // Strict allowlisted request validation (ZERO arbitrary shell execution, paths, or raw PIDs!)
    static bool isAllowedCommand(const QString& cmd);
    static bool validateRequest(const QJsonObject& req, QString* errorOut = nullptr);

    // Convenience builders
    static QJsonObject makeRequest(const QString& reqId,
                                   const QString& cmd,
                                   const QJsonObject& params = {});
    static QJsonObject makeResponse(const QString& reqId,
                                    bool ok,
                                    const QJsonObject& data = {},
                                    const QString& errorMessage = QString());
    static QJsonObject makeEvent(const QString& eventName, const QJsonObject& payload);
};

} // namespace hiko
