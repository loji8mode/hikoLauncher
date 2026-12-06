#include "ZeroTierService.h"

#include "ServerConfigService.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace hiko {

ZeroTierService::ZeroTierService(QObject* parent) : QObject(parent) {}

bool ZeroTierService::isValidNetworkId(const QString& nwid) {
    static const QRegularExpression rx(QStringLiteral("^[0-9a-fA-F]{16}$"));
    return rx.match(nwid.trimmed()).hasMatch();
}

QString ZeroTierService::stripCidrSuffix(const QString& ipWithMask) {
    const QString t = ipWithMask.trimmed();
    const int slash = t.indexOf('/');
    return (slash > 0) ? t.left(slash).trimmed() : t;
}

QString ZeroTierService::formatHostPort(const QString& host, int port) {
    const QString h = host.trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : host.trimmed();
    if (h.contains(':') && !h.startsWith('[')) {
        return QString("[%1]:%2").arg(h).arg(port);
    }
    return QString("%1:%2").arg(h).arg(port);
}

bool ZeroTierService::parsePublicIdentityNodeId(const QByteArray& identityPublicContent, QString* nodeIdOut) {
    const QString line = QString::fromUtf8(identityPublicContent).trimmed();
    const int colon = line.indexOf(':');
    const QString candidate = (colon > 0) ? line.left(colon).trimmed() : line;
    static const QRegularExpression rx(QStringLiteral("^[0-9a-fA-F]{10}$"));
    if (!rx.match(candidate).hasMatch()) return false;
    if (nodeIdOut) *nodeIdOut = candidate.toLower();
    return true;
}

bool ZeroTierService::isPermissionDeniedCliOutput(const QString& stdoutAndStderr) {
    const QString low = stdoutAndStderr.toLower();
    return low.contains("authtoken.secret")
           || low.contains("permission denied")
           || low.contains("try again as root")
           || low.contains("401 unauthorized")
           || low.contains("403 forbidden");
}

bool ZeroTierService::parseStatusJson(const QByteArray& jsonBytes,
                                      QString* nodeIdOut,
                                      bool* onlineOut,
                                      QString* versionOut,
                                      QString* errorOut) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = "Invalid ZeroTier status JSON: " + pe.errorString();
        return false;
    }
    const QJsonObject o = doc.object();
    const QString addr = o.value("address").toString().trimmed();
    if (addr.isEmpty()) {
        if (errorOut) *errorOut = "Missing node address in ZeroTier status JSON.";
        return false;
    }
    if (nodeIdOut) *nodeIdOut = addr;
    if (onlineOut) *onlineOut = o.value("online").toBool(false);
    if (versionOut) *versionOut = o.value("version").toString();
    return true;
}

bool ZeroTierService::parseNetworksJson(const QByteArray& jsonBytes,
                                        QVector<ZeroTierNetworkInfo>* networksOut,
                                        QString* errorOut) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isArray()) {
        if (errorOut) *errorOut = "Invalid ZeroTier listnetworks JSON: " + pe.errorString();
        return false;
    }
    if (!networksOut) return true;
    networksOut->clear();

    for (const auto& val : doc.array()) {
        if (!val.isObject()) continue;
        const QJsonObject o = val.toObject();
        ZeroTierNetworkInfo n;
        n.networkId = o.value("id").toString().trimmed();
        if (n.networkId.isEmpty()) n.networkId = o.value("nwid").toString().trimmed();
        n.name = o.value("name").toString().trimmed();
        n.interfaceName = o.value("portDeviceName").toString().trimmed();
        n.rawStatus = o.value("status").toString().trimmed().toUpper();
        n.fromCliAuthoritative = true;

        for (const auto& av : o.value("assignedAddresses").toArray()) {
            const QString ip = stripCidrSuffix(av.toString());
            QHostAddress ha;
            if (!ha.setAddress(ip)) continue;
            if (ha.protocol() == QAbstractSocket::IPv4Protocol) {
                if (!n.assignedIpv4.contains(ip)) n.assignedIpv4 << ip;
            } else if (ha.protocol() == QAbstractSocket::IPv6Protocol) {
                if (!ha.isLinkLocal() && !n.assignedIpv6.contains(ip)) n.assignedIpv6 << ip;
            }
        }

        // Do NOT claim Connected unless status == OK AND an assigned IP actually exists (§17)!
        if (n.rawStatus == QStringLiteral("OK")) {
            n.authState = n.hasUsableIp() ? ZeroTierNetworkAuthState::Connected : ZeroTierNetworkAuthState::Joining;
            n.interfaceUp = n.hasUsableIp();
        } else if (n.rawStatus == QStringLiteral("ACCESS_DENIED")) {
            n.authState = ZeroTierNetworkAuthState::WaitingForAuthorization;
        } else if (n.rawStatus == QStringLiteral("REQUESTING_CONFIGURATION")) {
            n.authState = ZeroTierNetworkAuthState::Joining;
        } else if (n.rawStatus == QStringLiteral("NOT_FOUND")) {
            n.authState = ZeroTierNetworkAuthState::NotFound;
        } else if (n.rawStatus == QStringLiteral("PORT_ERROR") || n.rawStatus == QStringLiteral("CLIENT_TOO_OLD")) {
            n.authState = ZeroTierNetworkAuthState::AccessDenied;
        } else {
            n.authState = ZeroTierNetworkAuthState::Unknown;
        }
        networksOut->push_back(n);
    }
    return true;
}

QVector<LocalNetworkInterfaceInfo> ZeroTierService::enumerateLocalInterfaces() {
    QVector<LocalNetworkInterfaceInfo> out;
    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
        const auto flags = iface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning)) {
            continue;
        }
        const QString name = iface.name();
        const bool isLo = flags.testFlag(QNetworkInterface::IsLoopBack) || name == QStringLiteral("lo");
        const bool isZt = name.startsWith(QStringLiteral("zt"));

        for (const QNetworkAddressEntry& entry : iface.addressEntries()) {
            const QHostAddress ip = entry.ip();
            if (ip.isNull() || ip.isLinkLocal() || ip.isMulticast()) continue;
            if (ip.protocol() != QAbstractSocket::IPv4Protocol && ip.protocol() != QAbstractSocket::IPv6Protocol) continue;
            LocalNetworkInterfaceInfo info;
            info.interfaceName = name;
            info.ipAddress = ip.toString();
            info.isIpv6 = (ip.protocol() == QAbstractSocket::IPv6Protocol);
            info.isZeroTier = isZt;
            info.isLoopback = isLo;
            out.push_back(info);
        }
    }
    return out;
}

QString ZeroTierService::detectPrimaryLanIp() {
    const auto ifaces = enumerateLocalInterfaces();
    // Prefer physical LAN interfaces (en*, eth*, wl*) over virtual bridges (docker*, virbr*, br-*)
    for (const auto& i : ifaces) {
        if (i.isLoopback || i.isZeroTier || i.isIpv6) continue;
        if (i.interfaceName.startsWith("en") || i.interfaceName.startsWith("eth") || i.interfaceName.startsWith("wl")) {
            return i.ipAddress;
        }
    }
    for (const auto& i : ifaces) {
        if (i.isLoopback || i.isZeroTier || i.isIpv6) continue;
        if (!i.interfaceName.startsWith("docker") && !i.interfaceName.startsWith("virbr")) {
            return i.ipAddress;
        }
    }
    return QStringLiteral("127.0.0.1");
}

static bool probeZeroTierServiceActive() {
    // 1. Fast non-invasive check via /var/lib/zerotier-one/zerotier-one.pid + /proc/<pid>/comm
    QFile pidFile(QStringLiteral("/var/lib/zerotier-one/zerotier-one.pid"));
    if (pidFile.open(QIODevice::ReadOnly)) {
        bool ok = false;
        const qint64 pid = QString::fromUtf8(pidFile.readAll()).trimmed().toLongLong(&ok);
        if (ok && pid > 0) {
            QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
            if (comm.open(QIODevice::ReadOnly)) {
                const QString name = QString::fromUtf8(comm.readAll()).trimmed();
                if (name.contains("zerotier", Qt::CaseInsensitive)) return true;
            }
        }
    }
    // 2. Fallback: systemctl is-active (read-only, bounded timeout)
    QProcess p;
    p.start(QStringLiteral("systemctl"), {QStringLiteral("is-active"), QStringLiteral("zerotier-one")});
    if (p.waitForFinished(1500)) {
        return QString::fromUtf8(p.readAllStandardOutput()).trimmed() == QStringLiteral("active");
    }
    return false;
}

ZeroTierSystemStatus ZeroTierService::inspectSystemStatus(bool runCliProbe) const {
    ZeroTierSystemStatus st;
    st.cliInstalled = !QStandardPaths::findExecutable(QStringLiteral("zerotier-cli")).isEmpty();
    st.daemonInstalled = !QStandardPaths::findExecutable(QStringLiteral("zerotier-one")).isEmpty();

    const auto allIfaces = enumerateLocalInterfaces();
    for (const auto& i : allIfaces) {
        if (i.isZeroTier) {
            st.ztInterfaces.push_back(i);
        } else if (!i.isLoopback && !i.isIpv6
                   && !i.interfaceName.startsWith("docker")
                   && !i.interfaceName.startsWith("virbr")) {
            st.lanInterfaces.push_back(i);
        }
    }

    if (!st.cliInstalled && !st.daemonInstalled) {
        st.availability = ZeroTierAvailabilityState::NotInstalled;
        st.statusMessage = "ZeroTier is not installed on this system. Localhost and LAN hosting remain fully available.";
        st.permissionGuidance = "To install ZeroTier on Arch Linux, run: sudo pacman -S zerotier-one && sudo systemctl enable --now zerotier-one";
        return st;
    }

    st.serviceRunning = probeZeroTierServiceActive();

    // Read public node identity from 0644 /var/lib/zerotier-one/identity.public (NEVER touches authtoken.secret!)
    QFile pubId(QStringLiteral("/var/lib/zerotier-one/identity.public"));
    if (pubId.open(QIODevice::ReadOnly)) {
        parsePublicIdentityNodeId(pubId.read(256), &st.nodeId);
    }

    if (!st.serviceRunning) {
        st.availability = ZeroTierAvailabilityState::ServiceStopped;
        st.statusMessage = "ZeroTier is installed, but zerotier-one.service is not currently running.";
        st.permissionGuidance = "Start the service manually if desired: sudo systemctl start zerotier-one";
        return st;
    }

    // Try authoritative zerotier-cli -j status & listnetworks (strictly read-only!)
    bool cliOk = false;
    if (runCliProbe && st.cliInstalled) {
        QProcess pStatus;
        pStatus.start(QStringLiteral("zerotier-cli"), {QStringLiteral("-j"), QStringLiteral("status")});
        if (pStatus.waitForFinished(3000)) {
            const QByteArray out = pStatus.readAllStandardOutput();
            const QByteArray err = pStatus.readAllStandardError();
            const QString combined = QString::fromUtf8(out + err);
            if (pStatus.exitStatus() == QProcess::NormalExit && pStatus.exitCode() == 0) {
                QString parsedId, parsedVer;
                bool online = false;
                if (parseStatusJson(out, &parsedId, &online, &parsedVer)) {
                    cliOk = true;
                    st.nodeId = parsedId;
                    st.nodeOnline = online;
                    st.version = parsedVer;
                    st.availability = online ? ZeroTierAvailabilityState::Online : ZeroTierAvailabilityState::Offline;
                }
            } else if (isPermissionDeniedCliOutput(combined)) {
                st.cliPermissionDenied = true;
            }
        }

        if (cliOk) {
            QProcess pNets;
            pNets.start(QStringLiteral("zerotier-cli"), {QStringLiteral("-j"), QStringLiteral("listnetworks")});
            if (pNets.waitForFinished(3000) && pNets.exitStatus() == QProcess::NormalExit && pNets.exitCode() == 0) {
                parseNetworksJson(pNets.readAllStandardOutput(), &st.networks);
            }
            st.statusMessage = st.nodeOnline
                                   ? QString("ZeroTier %1 online (Node %2 • %3 network(s)).")
                                         .arg(st.version, st.nodeId).arg(st.networks.size())
                                   : QString("ZeroTier service is running, but node %1 is currently offline.").arg(st.nodeId);
            return st;
        }
    }

    // Graceful Arch Linux unprivileged fallback: zero permission weakening, still discover real zt* interfaces & IPs!
    if (st.cliPermissionDenied || !cliOk) {
        st.availability = ZeroTierAvailabilityState::PermissionDenied;
        st.cliPermissionDenied = true;
        st.permissionGuidance =
            "zerotier-one protects /var/lib/zerotier-one/authtoken.secret (0600 zerotier-one). "
            "hikoLauncher never weakens ZeroTier permissions. Local ZeroTier interfaces & assigned IPs are discovered read-only; "
            "explicit Join/Leave actions will ask before running privileged zerotier-cli via pkexec (or you can run zerotier-cli in a terminal).";

        // Group live zt* interfaces discovered via QNetworkInterface
        QHash<QString, ZeroTierNetworkInfo> byIface;
        for (const auto& zti : st.ztInterfaces) {
            auto& n = byIface[zti.interfaceName];
            n.interfaceName = zti.interfaceName;
            n.name = QString("Interface %1").arg(zti.interfaceName);
            n.interfaceUp = true;
            n.fromCliAuthoritative = false;
            if (zti.isIpv6) {
                if (!n.assignedIpv6.contains(zti.ipAddress)) n.assignedIpv6 << zti.ipAddress;
            } else {
                if (!n.assignedIpv4.contains(zti.ipAddress)) n.assignedIpv4 << zti.ipAddress;
            }
            n.authState = n.hasUsableIp() ? ZeroTierNetworkAuthState::Connected : ZeroTierNetworkAuthState::Joining;
            n.rawStatus = n.hasUsableIp() ? QStringLiteral("INTERFACE_UP") : QStringLiteral("NO_IP");
        }
        // Also collect readable 16-hex network IDs from /var/lib/zerotier-one/networks.d/*.conf (0644 filenames)
        QStringList confNwids;
        QDir netDir(QStringLiteral("/var/lib/zerotier-one/networks.d"));
        if (netDir.exists()) {
            for (const QString& fn : netDir.entryList({QStringLiteral("*.conf")}, QDir::Files, QDir::Name)) {
                const QString base = fn.left(fn.size() - 5);
                if (isValidNetworkId(base) && !confNwids.contains(base)) confNwids << base;
            }
        }
        for (auto it = byIface.begin(); it != byIface.end(); ++it) {
            st.networks.push_back(it.value());
        }
        // If there are configured networks without a visible assigned IP, expose them honestly as unconfirmed/unknown
        if (st.networks.isEmpty() && !confNwids.isEmpty()) {
            for (const QString& nwid : confNwids) {
                ZeroTierNetworkInfo n;
                n.networkId = nwid;
                n.name = "Configured network (CLI elevation needed for status)";
                n.authState = ZeroTierNetworkAuthState::Unknown;
                n.rawStatus = "CLI_PERMISSION_REQUIRED";
                st.networks.push_back(n);
            }
        }
        st.nodeOnline = !st.ztInterfaces.isEmpty();
        st.statusMessage = QString("zerotier-one running (Node %1) — discovered %2 active ZeroTier interface(s) read-only; CLI join/leave requires elevation.")
                               .arg(st.nodeId.isEmpty() ? QStringLiteral("unknown") : st.nodeId)
                               .arg(byIface.size());
    }
    return st;
}

ServerBindValidationResult ZeroTierService::validateServerNetworkBinding(
    const DedicatedServerRecord& server,
    const QVector<LocalNetworkInterfaceInfo>& liveInterfaces,
    bool checkPortBind) {
    ServerBindValidationResult res;
    const int port = server.port;

    if (server.networkMode == ServerNetworkMode::Localhost) {
        res.effectiveBindIp = QStringLiteral("127.0.0.1");
        res.effectiveConnectHost = QStringLiteral("127.0.0.1");
        res.valid = true;
    } else if (server.networkMode == ServerNetworkMode::Lan) {
        const QString ip = server.bindAddress.trimmed();
        if (ip.isEmpty() || ip == QStringLiteral("0.0.0.0")) {
            res.effectiveBindIp = QStringLiteral("0.0.0.0");
            QString firstLan;
            for (const auto& i : liveInterfaces) {
                if (!i.isLoopback && !i.isZeroTier && !i.isIpv6) { firstLan = i.ipAddress; break; }
            }
            res.effectiveConnectHost = firstLan.isEmpty() ? QStringLiteral("127.0.0.1") : firstLan;
            res.warningMessage = "Binding to 0.0.0.0 listens on all local interfaces. Prefer selecting a specific LAN IP.";
            res.valid = true;
        } else {
            bool foundOnMachine = false;
            for (const auto& i : liveInterfaces) {
                if (i.ipAddress == ip) { foundOnMachine = true; break; }
            }
            if (!foundOnMachine) {
                res.valid = false;
                res.addressDisappeared = true;
                res.errorMessage = QString("Selected LAN IP '%1' is not currently assigned to any active local interface. "
                                           "hikoLauncher will NOT silently fall back to 0.0.0.0 — please select a valid interface.")
                                       .arg(ip);
                return res;
            }
            res.effectiveBindIp = ip;
            res.effectiveConnectHost = ip;
            res.valid = true;
        }
    } else if (server.networkMode == ServerNetworkMode::ZeroTier) {
        const QString ip = server.bindAddress.trimmed();
        QHostAddress ha;
        if (ip.isEmpty() || !ha.setAddress(ip) || ip == QStringLiteral("0.0.0.0") || ip == QStringLiteral("::")) {
            res.valid = false;
            res.errorMessage = "ZeroTier hosting mode requires a specific assigned ZeroTier IP address (never 0.0.0.0).";
            return res;
        }
        bool matchedZt = false;
        for (const auto& i : liveInterfaces) {
            if (i.isZeroTier && i.ipAddress == ip) {
                if (server.zeroTierInterface.isEmpty() || i.interfaceName == server.zeroTierInterface) {
                    matchedZt = true;
                    break;
                }
            }
        }
        if (!matchedZt) {
            res.valid = false;
            res.addressDisappeared = true;
            res.errorMessage = QString("Configured ZeroTier address '%1'%2 is no longer present on this machine. "
                                       "hikoLauncher refuses to fall back to 0.0.0.0 — reconnect ZeroTier or select a valid network address.")
                                   .arg(ip, server.zeroTierInterface.isEmpty()
                                                ? QString()
                                                : QString(" (interface %1)").arg(server.zeroTierInterface));
            return res;
        }
        res.effectiveBindIp = ip;
        res.effectiveConnectHost = ip;
        res.valid = true;
    } else {
        // Advanced Manual
        const QString ip = server.bindAddress.trimmed();
        QHostAddress ha;
        if (ip.isEmpty() || !ha.setAddress(ip)) {
            res.valid = false;
            res.errorMessage = QString("Invalid manual bind IP address '%1'.").arg(ip);
            return res;
        }
        if (ip != QStringLiteral("0.0.0.0") && ip != QStringLiteral("::") && ip != QStringLiteral("127.0.0.1") && ip != QStringLiteral("::1")) {
            bool foundLocal = false;
            for (const auto& i : liveInterfaces) {
                if (i.ipAddress == ip) { foundLocal = true; break; }
            }
            if (!foundLocal) {
                res.valid = false;
                res.addressDisappeared = true;
                res.errorMessage = QString("Manual bind IP '%1' does not belong to any active interface on this machine.").arg(ip);
                return res;
            }
        }
        res.effectiveBindIp = ip;
        res.effectiveConnectHost = (ip == QStringLiteral("0.0.0.0") || ip == QStringLiteral("::"))
                                       ? QStringLiteral("127.0.0.1")
                                       : ip;
        res.valid = true;
    }

    if (res.valid && checkPortBind) {
        QString portErr;
        if (!ServerConfigService::checkPortAvailable(res.effectiveBindIp, port, &portErr)) {
            res.valid = false;
            res.portConflict = true;
            res.errorMessage = portErr;
        }
    }
    return res;
}

ZeroTierService::NetworkActionResult ZeroTierService::joinNetwork(const QString& networkId, bool usePkexec) {
    NetworkActionResult r;
    const QString nwid = networkId.trimmed().toLower();
    if (!isValidNetworkId(nwid)) {
        r.message = "Invalid ZeroTier Network ID (must be exactly 16 hexadecimal characters).";
        return r;
    }
    r.manualCommand = QString("sudo zerotier-cli join %1").arg(nwid);

    QProcess p;
    if (usePkexec) {
        const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
        const QString zt = QStandardPaths::findExecutable(QStringLiteral("zerotier-cli"));
        if (pkexec.isEmpty() || zt.isEmpty()) {
            r.message = "pkexec or zerotier-cli not found. Run manually: " + r.manualCommand;
            return r;
        }
        p.start(pkexec, {zt, QStringLiteral("join"), nwid});
    } else {
        p.start(QStringLiteral("zerotier-cli"), {QStringLiteral("join"), nwid});
    }
    if (!p.waitForFinished(15000)) {
        p.kill();
        r.message = "Timed out waiting for zerotier-cli join.";
        return r;
    }
    const QString out = QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError()).trimmed();
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
        r.ok = true;
        r.message = QString("Join request sent for ZeroTier network %1.\n"
                            "Note: Private networks still require member authorization in ZeroTier Central (%2) before an IP is assigned.")
                        .arg(nwid, QString::fromLatin1(kZeroTierCentralUrl));
        return r;
    }
    r.permissionDenied = isPermissionDeniedCliOutput(out);
    r.message = out.isEmpty() ? "zerotier-cli join failed." : out;
    return r;
}

ZeroTierService::NetworkActionResult ZeroTierService::leaveNetwork(const QString& networkId, bool usePkexec) {
    NetworkActionResult r;
    const QString nwid = networkId.trimmed().toLower();
    if (!isValidNetworkId(nwid)) {
        r.message = "Invalid ZeroTier Network ID.";
        return r;
    }
    r.manualCommand = QString("sudo zerotier-cli leave %1").arg(nwid);

    QProcess p;
    if (usePkexec) {
        const QString pkexec = QStandardPaths::findExecutable(QStringLiteral("pkexec"));
        const QString zt = QStandardPaths::findExecutable(QStringLiteral("zerotier-cli"));
        if (pkexec.isEmpty() || zt.isEmpty()) {
            r.message = "pkexec or zerotier-cli not found. Run manually: " + r.manualCommand;
            return r;
        }
        p.start(pkexec, {zt, QStringLiteral("leave"), nwid});
    } else {
        p.start(QStringLiteral("zerotier-cli"), {QStringLiteral("leave"), nwid});
    }
    if (!p.waitForFinished(15000)) {
        p.kill();
        r.message = "Timed out waiting for zerotier-cli leave.";
        return r;
    }
    const QString out = QString::fromUtf8(p.readAllStandardOutput() + p.readAllStandardError()).trimmed();
    if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
        r.ok = true;
        r.message = QString("Left ZeroTier network %1.").arg(nwid);
        return r;
    }
    r.permissionDenied = isPermissionDeniedCliOutput(out);
    r.message = out.isEmpty() ? "zerotier-cli leave failed." : out;
    return r;
}

MultiplayerInvitationOutput ZeroTierService::buildMultiplayerInvitation(const MultiplayerInvitationInput& input) {
    MultiplayerInvitationOutput out;
    const QString host = input.effectiveConnectHost.trimmed().isEmpty()
                             ? input.server.bindAddress
                             : input.effectiveConnectHost.trimmed();
    out.connectAddress = formatHostPort(host, input.server.port);
    out.hasOfflineModeWarning = !input.onlineMode;

    // Strictly construct clean invitation using ONLY approved public server fields —
    // NEVER includes ZeroTier auth tokens, API keys, credentials, local paths, or supervisor IPC paths (§22)!
    QStringList lines;
    lines << QString("Minecraft Server Invitation — %1").arg(input.server.name);
    lines << QString("Minecraft Version: %1").arg(input.server.mcVersion);
    lines << QString("Loader: %1%2")
                 .arg(loaderName(input.server.loader),
                      input.server.loaderVersion.isEmpty() ? QString() : (" " + input.server.loaderVersion));
    lines << QString("Network Mode: %1").arg(serverNetworkModeName(input.server.networkMode));
    if (input.server.networkMode == ServerNetworkMode::ZeroTier && isValidNetworkId(input.server.zeroTierNetworkId)) {
        lines << QString("ZeroTier Network ID: %1").arg(input.server.zeroTierNetworkId.trimmed().toLower());
    }
    lines << QString("Connection Address: %1").arg(out.connectAddress);
    lines << QString("Server Port: %1").arg(input.server.port);
    if (input.onlineMode) {
        lines << QStringLiteral("Authentication: Online Mode (official Minecraft account authentication required)");
    } else {
        lines << QStringLiteral("Authentication: Offline Mode (unauthenticated player names — use ONLY on a private authorized ZeroTier/LAN network)");
    }
    if (!input.requiredClientModNames.isEmpty()) {
        lines << QString("Required Client Mods (%1): %2")
                     .arg(input.requiredClientModNames.size())
                     .arg(input.requiredClientModNames.join(", "));
    } else if (input.server.loader == LoaderType::Vanilla) {
        lines << QStringLiteral("Required Client Mods: None (Vanilla)");
    } else {
        lines << QStringLiteral("Required Client Mods: None detected (server-optional / vanilla-compatible mods only)");
    }
    out.invitationText = lines.join('\n');
    return out;
}

QString ZeroTierService::redactSensitiveIdentifiersForDisplay(const QString& text) {
    QString out = text;
    // Mask 16-hex ZeroTier Network IDs as xxxx...xxxx when preparing publication-ready captures (§34)
    static const QRegularExpression nwidRx(QStringLiteral("\\b([0-9a-fA-F]{4})[0-9a-fA-F]{8}([0-9a-fA-F]{4})\\b"));
    out.replace(nwidRx, QStringLiteral("\\1••••••••\\2"));
    return out;
}

} // namespace hiko
