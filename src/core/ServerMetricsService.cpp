#include "ServerMetricsService.h"

#include "ServerConfigService.h"
#include "ServerProcessManager.h"
#include "ServerRepository.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTcpSocket>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <unistd.h>

namespace hiko {

static long linuxClockTicksPerSec() {
    static const long ticks = []() {
        const long v = ::sysconf(_SC_CLK_TCK);
        return v > 0 ? v : 100L;
    }();
    return ticks;
}

static void appendVarInt(QByteArray& out, int value) {
    quint32 v = static_cast<quint32>(value);
    while (true) {
        if ((v & ~0x7Fu) == 0) {
            out.append(static_cast<char>(v));
            return;
        }
        out.append(static_cast<char>((v & 0x7Fu) | 0x80u));
        v >>= 7;
    }
}

static bool readVarInt(const QByteArray& buf, int& pos, int& outVal) {
    int numRead = 0;
    int result = 0;
    while (pos < buf.size()) {
        const quint8 read = static_cast<quint8>(buf[pos++]);
        result |= (read & 0x7F) << (7 * numRead);
        ++numRead;
        if (numRead > 5) return false;
        if ((read & 0x80) == 0) {
            outVal = result;
            return true;
        }
    }
    return false;
}

QJsonObject ServerMetricPoint::toJson() const {
    QJsonObject o;
    o["ts"] = timestampMs;
    o["cpuCore"] = processCpuCorePercent;
    o["cpuHost"] = hostCpuPercent;
    o["rssMb"] = rssMb;
    o["hasHeap"] = hasJvmHeap;
    o["heapMb"] = jvmHeapUsedMb;
    o["hasTps"] = hasTps;
    o["tps"] = tps;
    o["hasMspt"] = hasMspt;
    o["mspt"] = mspt;
    o["hasPlayers"] = hasPlayerCount;
    o["players"] = playerCount;
    o["threads"] = threadCount;
    return o;
}

ServerMetricPoint ServerMetricPoint::fromJson(const QJsonObject& o) {
    ServerMetricPoint p;
    p.timestampMs = o.value("ts").toVariant().toLongLong();
    p.processCpuCorePercent = o.value("cpuCore").toDouble();
    p.hostCpuPercent = o.value("cpuHost").toDouble();
    p.rssMb = o.value("rssMb").toDouble();
    p.hasJvmHeap = o.value("hasHeap").toBool();
    p.jvmHeapUsedMb = o.value("heapMb").toDouble();
    p.hasTps = o.value("hasTps").toBool();
    p.tps = o.value("tps").toDouble();
    p.hasMspt = o.value("hasMspt").toBool();
    p.mspt = o.value("mspt").toDouble();
    p.hasPlayerCount = o.value("hasPlayers").toBool();
    p.playerCount = o.value("players").toInt();
    p.threadCount = o.value("threads").toInt();
    return p;
}

QJsonObject ServerResourceWarning::toJson() const {
    QJsonObject o;
    o["kind"] = static_cast<int>(kind);
    o["severity"] = static_cast<int>(severity);
    o["title"] = title;
    o["detail"] = detail;
    o["raisedAtMs"] = raisedAtMs;
    return o;
}

ServerResourceWarning ServerResourceWarning::fromJson(const QJsonObject& o) {
    ServerResourceWarning w;
    w.kind = static_cast<ResourceWarningKind>(o.value("kind").toInt());
    w.severity = static_cast<LogSeverity>(o.value("severity").toInt());
    w.title = o.value("title").toString();
    w.detail = o.value("detail").toString();
    w.raisedAtMs = o.value("raisedAtMs").toVariant().toLongLong();
    return w;
}

QJsonObject ServerMetricsSnapshot::toJson() const {
    QJsonObject o;
    o["serverId"] = serverId;
    o["state"] = static_cast<int>(state);
    o["hostedInBackground"] = hostedInBackground;
    o["pid"] = pid;
    o["startTimeTicks"] = QString::number(startTimeTicks);
    o["processIdentityVerified"] = processIdentityVerified;
    o["pidReuseDetected"] = pidReuseDetected;
    o["hasCpuMetrics"] = hasCpuMetrics;
    o["processCpuCorePercent"] = processCpuCorePercent;
    o["hostCpuPercent"] = hostCpuPercent;
    o["hostCpuCores"] = hostCpuCores;
    o["hasRssMetrics"] = hasRssMetrics;
    o["rssMb"] = rssMb;
    o["configuredMinHeapMb"] = configuredMinHeapMb;
    o["configuredMaxHeapMb"] = configuredMaxHeapMb;
    o["hasJvmHeap"] = hasJvmHeap;
    o["jvmHeapUsedMb"] = jvmHeapUsedMb;
    o["jvmHeapUnavailableReason"] = jvmHeapUnavailableReason;
    o["uptimeSeconds"] = uptimeSeconds;
    o["threadCount"] = threadCount;
    o["childProcessCount"] = childProcessCount;
    o["hasPlayerCount"] = hasPlayerCount;
    o["playerCount"] = playerCount;
    o["maxPlayers"] = maxPlayers;
    QJsonArray plArr;
    for (const QString& pl : onlinePlayers) plArr.append(pl);
    o["onlinePlayers"] = plArr;
    o["hasTps"] = hasTps;
    o["tps"] = tps;
    o["hasMspt"] = hasMspt;
    o["mspt"] = mspt;
    o["msptP95"] = msptP95;
    o["hasMsptP95"] = hasMsptP95;
    o["lastTickSampleAtMs"] = lastTickSampleAtMs;
    o["tpsSource"] = tpsSource;
    o["tpsUnavailableReason"] = tpsUnavailableReason;
    o["serverOverloadedRecent"] = serverOverloadedRecent;
    o["overloadNote"] = overloadNote;
    o["diskFreeMb"] = diskFreeMb;
    o["systemTotalRamMb"] = systemTotalRamMb;
    o["systemAvailableRamMb"] = systemAvailableRamMb;
    o["sampledAtMs"] = sampledAtMs;
    QJsonArray wArr;
    for (const auto& w : warnings) wArr.append(w.toJson());
    o["warnings"] = wArr;
    return o;
}

ServerMetricsSnapshot ServerMetricsSnapshot::fromJson(const QJsonObject& o) {
    ServerMetricsSnapshot s;
    s.serverId = o.value("serverId").toString();
    s.state = static_cast<DedicatedServerState>(o.value("state").toInt());
    s.hostedInBackground = o.value("hostedInBackground").toBool();
    s.pid = o.value("pid").toVariant().toLongLong();
    s.startTimeTicks = o.value("startTimeTicks").toString().toULongLong();
    s.processIdentityVerified = o.value("processIdentityVerified").toBool();
    s.pidReuseDetected = o.value("pidReuseDetected").toBool();
    s.hasCpuMetrics = o.value("hasCpuMetrics").toBool();
    s.processCpuCorePercent = o.value("processCpuCorePercent").toDouble();
    s.hostCpuPercent = o.value("hostCpuPercent").toDouble();
    s.hostCpuCores = qMax(1, o.value("hostCpuCores").toInt(4));
    s.hasRssMetrics = o.value("hasRssMetrics").toBool();
    s.rssMb = o.value("rssMb").toDouble();
    s.configuredMinHeapMb = o.value("configuredMinHeapMb").toInt();
    s.configuredMaxHeapMb = o.value("configuredMaxHeapMb").toInt();
    s.hasJvmHeap = o.value("hasJvmHeap").toBool();
    s.jvmHeapUsedMb = o.value("jvmHeapUsedMb").toDouble();
    if (o.contains("jvmHeapUnavailableReason")) s.jvmHeapUnavailableReason = o.value("jvmHeapUnavailableReason").toString();
    s.uptimeSeconds = o.value("uptimeSeconds").toVariant().toLongLong();
    s.threadCount = o.value("threadCount").toInt();
    s.childProcessCount = o.value("childProcessCount").toInt();
    s.hasPlayerCount = o.value("hasPlayerCount").toBool();
    s.playerCount = o.value("playerCount").toInt();
    s.maxPlayers = o.value("maxPlayers").toInt();
    for (const auto& v : o.value("onlinePlayers").toArray()) s.onlinePlayers << v.toString();
    s.hasTps = o.value("hasTps").toBool();
    s.tps = o.value("tps").toDouble();
    s.hasMspt = o.value("hasMspt").toBool();
    s.mspt = o.value("mspt").toDouble();
    s.msptP95 = o.value("msptP95").toDouble();
    s.hasMsptP95 = o.value("hasMsptP95").toBool();
    s.lastTickSampleAtMs = o.value("lastTickSampleAtMs").toVariant().toLongLong();
    s.tpsSource = o.value("tpsSource").toString();
    if (o.contains("tpsUnavailableReason")) s.tpsUnavailableReason = o.value("tpsUnavailableReason").toString();
    s.serverOverloadedRecent = o.value("serverOverloadedRecent").toBool();
    s.overloadNote = o.value("overloadNote").toString();
    s.diskFreeMb = o.value("diskFreeMb").toVariant().toLongLong();
    s.systemTotalRamMb = o.value("systemTotalRamMb").toVariant().toLongLong();
    s.systemAvailableRamMb = o.value("systemAvailableRamMb").toVariant().toLongLong();
    s.sampledAtMs = o.value("sampledAtMs").toVariant().toLongLong();
    for (const auto& v : o.value("warnings").toArray()) s.warnings.push_back(ServerResourceWarning::fromJson(v.toObject()));
    return s;
}

// ================= PURE LINUX /proc PARSERS (§6) =================

bool ServerMetricsService::parseProcStatContent(const QByteArray& statContent,
                                                long clkTck,
                                                double systemUptimeSec,
                                                ProcProcessReading* out) {
    if (!out) return false;
    *out = {};
    const QString line = QString::fromUtf8(statContent).trimmed();
    const int lparen = line.indexOf('(');
    const int rparen = line.lastIndexOf(')');
    if (lparen <= 0 || rparen <= lparen) return false;

    bool pidOk = false;
    const qint64 pid = line.left(lparen).trimmed().toLongLong(&pidOk);
    if (!pidOk || pid <= 0) return false;

    const QStringList fields = line.mid(rparen + 2).split(' ', Qt::SkipEmptyParts);
    // After ')': index 0=state(3), 11=utime(14), 12=stime(15), 17=num_threads(20), 19=starttime(22)
    if (fields.size() <= 19) return false;

    bool ok1 = false, ok2 = false, ok3 = false, ok4 = false;
    const quint64 utime = fields[11].toULongLong(&ok1);
    const quint64 stime = fields[12].toULongLong(&ok2);
    const int threads = fields[17].toInt(&ok3);
    const quint64 startTicks = fields[19].toULongLong(&ok4);
    if (!ok1 || !ok2 || !ok4) return false;

    out->valid = true;
    out->pid = pid;
    out->totalCpuTicks = utime + stime;
    out->threadCount = ok3 ? qMax(1, threads) : 1;
    out->startTimeTicks = startTicks;
    if (clkTck > 0 && systemUptimeSec > 0.0) {
        const double procStartSec = static_cast<double>(startTicks) / static_cast<double>(clkTck);
        out->uptimeSeconds = static_cast<qint64>(std::max(0.0, systemUptimeSec - procStartSec));
    }
    return true;
}

bool ServerMetricsService::parseProcStatusContent(const QByteArray& statusContent,
                                                  qint64* rssKbOut,
                                                  int* threadsOut) {
    bool foundRss = false;
    bool foundThreads = false;
    const QString text = QString::fromUtf8(statusContent);
    for (const QString& line : text.split('\n')) {
        if (line.startsWith(QStringLiteral("VmRSS:"))) {
            const auto parts = line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            if (parts.size() >= 2) {
                bool ok = false;
                const qint64 kb = parts[1].toLongLong(&ok);
                if (ok && kb >= 0) {
                    if (rssKbOut) *rssKbOut = kb;
                    foundRss = true;
                }
            }
        } else if (line.startsWith(QStringLiteral("Threads:"))) {
            const auto parts = line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            if (parts.size() >= 2) {
                bool ok = false;
                const int t = parts[1].toInt(&ok);
                if (ok && t > 0) {
                    if (threadsOut) *threadsOut = t;
                    foundThreads = true;
                }
            }
        }
        if (foundRss && foundThreads) break;
    }
    return foundRss || foundThreads;
}

bool ServerMetricsService::parseProcMeminfoContent(const QByteArray& meminfoContent,
                                                   qint64* totalRamMbOut,
                                                   qint64* availRamMbOut) {
    bool foundTotal = false;
    bool foundAvail = false;
    const QString text = QString::fromUtf8(meminfoContent);
    for (const QString& line : text.split('\n')) {
        if (line.startsWith(QStringLiteral("MemTotal:"))) {
            const auto parts = line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            if (parts.size() >= 2) {
                if (totalRamMbOut) *totalRamMbOut = parts[1].toLongLong() / 1024;
                foundTotal = true;
            }
        } else if (line.startsWith(QStringLiteral("MemAvailable:"))) {
            const auto parts = line.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            if (parts.size() >= 2) {
                if (availRamMbOut) *availRamMbOut = parts[1].toLongLong() / 1024;
                foundAvail = true;
            }
        }
        if (foundTotal && foundAvail) break;
    }
    return foundTotal;
}

HostSystemSnapshot ServerMetricsService::probeLinuxHostSystem() {
    HostSystemSnapshot host;
    host.cpuCores = qMax(1, QThread::idealThreadCount());

    QFile memFile(QStringLiteral("/proc/meminfo"));
    if (memFile.open(QIODevice::ReadOnly)) {
        parseProcMeminfoContent(memFile.readAll(), &host.totalRamMb, &host.availableRamMb);
    }

    QFile upFile(QStringLiteral("/proc/uptime"));
    if (upFile.open(QIODevice::ReadOnly)) {
        const auto parts = QString::fromUtf8(upFile.readAll()).trimmed().split(' ', Qt::SkipEmptyParts);
        if (!parts.isEmpty()) host.systemUptimeSec = parts[0].toDouble();
    }
    return host;
}

static QVector<qint64> findDirectChildPids(qint64 pid) {
    QVector<qint64> out;
    QDir taskDir(QStringLiteral("/proc/%1/task").arg(pid));
    if (!taskDir.exists()) return out;
    QSet<qint64> seen;
    for (const QString& tid : taskDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile cf(QStringLiteral("/proc/%1/task/%2/children").arg(pid).arg(tid));
        if (!cf.open(QIODevice::ReadOnly)) continue;
        const auto parts = QString::fromUtf8(cf.readAll()).trimmed().split(' ', Qt::SkipEmptyParts);
        for (const QString& p : parts) {
            bool ok = false;
            const qint64 cpid = p.toLongLong(&ok);
            if (ok && cpid > 0 && cpid != pid && !seen.contains(cpid)) {
                seen.insert(cpid);
                out.push_back(cpid);
                if (out.size() >= 16) return out; // Bounded
            }
        }
    }
    return out;
}

ProcProcessReading ServerMetricsService::readLinuxProcessMetrics(qint64 pid,
                                                                 bool includeChildren,
                                                                 quint64 expectedStartTimeTicks,
                                                                 bool* pidReusedOut) {
    if (pidReusedOut) *pidReusedOut = false;
    ProcProcessReading r;
    if (pid <= 0) return r;

    const auto host = probeLinuxHostSystem();
    const long clkTck = linuxClockTicksPerSec();

    QFile statFile(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!statFile.open(QIODevice::ReadOnly)) return r;
    if (!parseProcStatContent(statFile.readAll(), clkTck, host.systemUptimeSec, &r)) {
        return {};
    }

    // PID-reuse guard (§6): verify startTimeTicks matches original process identity!
    if (expectedStartTimeTicks != 0 && r.startTimeTicks != expectedStartTimeTicks) {
        if (pidReusedOut) *pidReusedOut = true;
        return {};
    }

    QFile statusFile(QStringLiteral("/proc/%1/status").arg(pid));
    if (statusFile.open(QIODevice::ReadOnly)) {
        qint64 rssKb = 0;
        int threads = r.threadCount;
        if (parseProcStatusContent(statusFile.readAll(), &rssKb, &threads)) {
            r.rssKb = rssKb;
            if (threads > 0) r.threadCount = threads;
        }
    }

    if (includeChildren) {
        const auto children = findDirectChildPids(pid);
        r.childProcessCount = children.size();
        for (qint64 cpid : children) {
            const auto cr = readLinuxProcessMetrics(cpid, false, 0, nullptr);
            if (cr.valid) {
                r.totalCpuTicks += cr.totalCpuTicks;
                r.rssKb += cr.rssKb;
                r.threadCount += cr.threadCount;
            }
        }
    }
    return r;
}

bool ServerMetricsService::computeCpuPercentages(quint64 prevProcTicks,
                                                 quint64 currProcTicks,
                                                 double elapsedWallSec,
                                                 long clkTck,
                                                 int hostCpuCores,
                                                 double* processCorePctOut,
                                                 double* hostCpuPctOut) {
    if (elapsedWallSec <= 0.05 || clkTck <= 0 || hostCpuCores <= 0) return false;
    if (currProcTicks < prevProcTicks) return false;
    const double deltaProcSec = static_cast<double>(currProcTicks - prevProcTicks) / static_cast<double>(clkTck);
    const double corePct = std::clamp((deltaProcSec / elapsedWallSec) * 100.0,
                                      0.0,
                                      static_cast<double>(hostCpuCores) * 100.0);
    const double hostPct = std::clamp(corePct / static_cast<double>(hostCpuCores), 0.0, 100.0);
    if (processCorePctOut) *processCorePctOut = corePct;
    if (hostCpuPctOut) *hostCpuPctOut = hostPct;
    return true;
}

// ================= MINECRAFT LOG & SLP PERFORMANCE PARSERS (§7) =================

ParsedServerLogMetricEvent ServerMetricsService::parseServerPerformanceLogLine(const QString& rawLine) {
    ParsedServerLogMetricEvent ev;
    if (rawLine.isEmpty()) return ev;

    // 1. Player join: "[12:34:56] [Server thread/INFO]: Steve joined the game"
    static const QRegularExpression joinRx(
        QStringLiteral(R"((?:\]:\s*|^)([A-Za-z0-9_]{1,32})\s+joined the game\b)"));
    if (const auto m = joinRx.match(rawLine); m.hasMatch()) {
        ev.kind = ParsedServerLogMetricEvent::Kind::PlayerJoined;
        ev.playerName = m.captured(1);
        return ev;
    }

    // 2. Player leave: "[12:35:10] [Server thread/INFO]: Steve left the game"
    static const QRegularExpression leaveRx(
        QStringLiteral(R"((?:\]:\s*|^)([A-Za-z0-9_]{1,32})\s+left the game\b)"));
    if (const auto m = leaveRx.match(rawLine); m.hasMatch()) {
        ev.kind = ParsedServerLogMetricEvent::Kind::PlayerLeft;
        ev.playerName = m.captured(1);
        return ev;
    }

    // 3. Official Minecraft 1.20.3+ / 26.x native `/tick query` output:
    //    "Average time per tick: 8.4ms (Target: 50.0ms)" or "Average time per tick: 8.4ms"
    static const QRegularExpression tickAvgRx(
        QStringLiteral(R"(Average time per tick:\s*([0-9]+(?:\.[0-9]+)?)\s*ms)"),
        QRegularExpression::CaseInsensitiveOption);
    if (const auto m = tickAvgRx.match(rawLine); m.hasMatch()) {
        const double mspt = m.captured(1).toDouble();
        if (mspt >= 0.0 && mspt < 60000.0) {
            ev.kind = ParsedServerLogMetricEvent::Kind::TickQueryAverageMspt;
            ev.mspt = mspt;
            ev.tps = (mspt <= 50.0) ? 20.0 : std::clamp(1000.0 / mspt, 0.0, 20.0);
            return ev;
        }
    }

    // 4. Optional spark `/spark tps` line: "20.0, 20.0, 19.9, 20.0, 20.0" or "TPS from last ...: 19.8"
    static const QRegularExpression sparkTpsRx(
        QStringLiteral(R"(TPS from last .*?:\s*\*?([0-9]+(?:\.[0-9]+)?))"),
        QRegularExpression::CaseInsensitiveOption);
    if (const auto m = sparkTpsRx.match(rawLine); m.hasMatch()) {
        ev.kind = ParsedServerLogMetricEvent::Kind::SparkTpsLine;
        ev.tps = std::clamp(m.captured(1).toDouble(), 0.0, 20.0);
        return ev;
    }

    // 5. Optional spark MSPT line: "Tick durations (min/med/95%ile/max ms) ...: 4.1/6.2/11.5/18.0"
    static const QRegularExpression sparkMsptRx(
        QStringLiteral(R"(Tick durations.*?([0-9]+(?:\.[0-9]+)?)/([0-9]+(?:\.[0-9]+)?)/([0-9]+(?:\.[0-9]+)?)/([0-9]+(?:\.[0-9]+)?))"),
        QRegularExpression::CaseInsensitiveOption);
    if (const auto m = sparkMsptRx.match(rawLine); m.hasMatch()) {
        ev.kind = ParsedServerLogMetricEvent::Kind::SparkMsptLine;
        ev.mspt = m.captured(2).toDouble();
        ev.msptP95 = m.captured(3).toDouble();
        ev.hasP95 = true;
        ev.tps = (ev.mspt <= 50.0) ? 20.0 : std::clamp(1000.0 / ev.mspt, 0.0, 20.0);
        return ev;
    }

    // 6. Standard Minecraft server overload warning:
    //    "Can't keep up! Is the server overloaded? Running 2341ms or 46 ticks behind"
    static const QRegularExpression overloadRx(
        QStringLiteral(R"(Can't keep up!.*Running\s+([0-9]+)ms\s+or\s+([0-9]+)\s+ticks\s+behind)"),
        QRegularExpression::CaseInsensitiveOption);
    if (const auto m = overloadRx.match(rawLine); m.hasMatch()) {
        ev.kind = ParsedServerLogMetricEvent::Kind::ServerOverloaded;
        ev.behindMs = m.captured(1).toInt();
        ev.behindTicks = m.captured(2).toInt();
        return ev;
    }

    return ev;
}

QByteArray ServerMetricsService::buildSlpHandshakeAndStatusPackets(const QString& host, int port, int protocolVersion) {
    // Packet 0: Handshake (ID 0x00, protocol, host string, uint16 BE port, next_state=1 Status)
    QByteArray hsBody;
    appendVarInt(hsBody, 0x00);
    appendVarInt(hsBody, protocolVersion);
    const QByteArray hostUtf8 = host.toUtf8();
    appendVarInt(hsBody, hostUtf8.size());
    hsBody.append(hostUtf8);
    hsBody.append(static_cast<char>((port >> 8) & 0xFF));
    hsBody.append(static_cast<char>(port & 0xFF));
    appendVarInt(hsBody, 1); // Status

    QByteArray out;
    appendVarInt(out, hsBody.size());
    out.append(hsBody);

    // Packet 1: Status Request (Length 1, ID 0x00)
    out.append('\x01');
    out.append('\x00');
    return out;
}

bool ServerMetricsService::parseSlpStatusJson(const QByteArray& jsonPayload, SlpStatusResult* out) {
    if (!out) return false;
    *out = {};
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonPayload, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        out->errorMessage = "Invalid SLP JSON response.";
        return false;
    }
    const QJsonObject root = doc.object();
    const QJsonObject players = root.value("players").toObject();
    if (!players.contains("online") || !players.contains("max")) {
        out->errorMessage = "Missing players object in SLP response.";
        return false;
    }
    out->ok = true;
    out->onlinePlayers = qMax(0, players.value("online").toInt());
    out->maxPlayers = qMax(0, players.value("max").toInt());
    for (const auto& sv : players.value("sample").toArray()) {
        const QString name = sv.toObject().value("name").toString().trimmed();
        if (!name.isEmpty()) out->samplePlayerNames << name;
    }
    out->versionName = root.value("version").toObject().value("name").toString();
    return true;
}

QString ServerMetricsService::formatUptime(qint64 uptimeSeconds) {
    if (uptimeSeconds < 0) uptimeSeconds = 0;
    const qint64 d = uptimeSeconds / 86400;
    const qint64 h = (uptimeSeconds % 86400) / 3600;
    const qint64 m = (uptimeSeconds % 3600) / 60;
    const qint64 s = uptimeSeconds % 60;
    if (d > 0) return QString("%1d %2h %3m").arg(d).arg(h).arg(m);
    if (h > 0) return QString("%1h %2m %3s").arg(h).arg(m).arg(s);
    if (m > 0) return QString("%1m %2s").arg(m).arg(s);
    return QString("%1s").arg(s);
}

// ================= RESOURCE WARNINGS ENGINE (§9) =================

QVector<ServerResourceWarning> ServerMetricsService::evaluateResourceWarnings(
    const ServerMetricsSnapshot& snap,
    const ServerMonitoringSettings& settings,
    int sustainedHighCpuSeconds,
    int runningClientMaxRamMb,
    qint64 nowMs,
    QHash<int, qint64>* lastWarningTimesByKind) {
    QVector<ServerResourceWarning> out;
    if (!settings.warningsEnabled) return out;
    const bool isActive = (snap.state == DedicatedServerState::Starting
                           || snap.state == DedicatedServerState::Running
                           || snap.state == DedicatedServerState::Stopping);
    if (!isActive) return out;

    auto allowRaise = [&](ResourceWarningKind kind) -> bool {
        if (!lastWarningTimesByKind) return true;
        const int k = static_cast<int>(kind);
        const qint64 prev = lastWarningTimesByKind->value(k, 0);
        const qint64 cooldownMs = static_cast<qint64>(qMax(0, settings.warningCooldownSeconds)) * 1000LL;
        if (prev > 0 && (nowMs - prev) < cooldownMs) {
            return false;
        }
        (*lastWarningTimesByKind)[k] = nowMs;
        return true;
    };

    // 1. Sustained CPU saturation
    if (snap.hasCpuMetrics
        && snap.hostCpuPercent >= settings.cpuSustainedThresholdHostPct
        && sustainedHighCpuSeconds >= qMax(1, settings.cpuSustainedSeconds)) {
        if (allowRaise(ResourceWarningKind::SustainedCpuSaturation)) {
            out.push_back({ResourceWarningKind::SustainedCpuSaturation, LogSeverity::Warning,
                           "Sustained Server CPU Saturation",
                           QString("Server has used %1% of total host CPU (%2% core) for %3s.")
                               .arg(snap.hostCpuPercent, 0, 'f', 1)
                               .arg(snap.processCpuCorePercent, 0, 'f', 1)
                               .arg(sustainedHighCpuSeconds),
                           nowMs});
        }
    }

    // 2. Insufficient available host RAM
    if (snap.systemAvailableRamMb > 0 && snap.systemAvailableRamMb < settings.minAvailableHostRamMb) {
        if (allowRaise(ResourceWarningKind::InsufficientAvailableSystemRam)) {
            out.push_back({ResourceWarningKind::InsufficientAvailableSystemRam, LogSeverity::Warning,
                           "Low Available System RAM",
                           QString("Only %1 MiB host RAM remains available (threshold: %2 MiB). Consider closing background apps or lowering view-distance.")
                               .arg(snap.systemAvailableRamMb).arg(settings.minAvailableHostRamMb),
                           nowMs});
        }
    }

    // 3. Excessive configured server heap relative to total desktop RAM
    if (snap.systemTotalRamMb > 0 && snap.configuredMaxHeapMb > 0) {
        const qint64 remainingForOs = snap.systemTotalRamMb - snap.configuredMaxHeapMb;
        if (remainingForOs < 4096) {
            if (allowRaise(ResourceWarningKind::ExcessiveServerRamAllocation)) {
                out.push_back({ResourceWarningKind::ExcessiveServerRamAllocation, LogSeverity::Warning,
                               "High Server Max Heap Allocation",
                               QString("Configured server -Xmx (%1 MiB) leaves only %2 MiB of %3 MiB total RAM for OS & desktop. Adjust manually in Java & Memory if needed.")
                                   .arg(snap.configuredMaxHeapMb).arg(qMax<qint64>(0, remainingForOs)).arg(snap.systemTotalRamMb),
                               nowMs});
            }
        }
        // 4. Simultaneous client + server combined RAM pressure (16 GB desktop safety!)
        if (runningClientMaxRamMb > 0) {
            const qint64 combined = static_cast<qint64>(runningClientMaxRamMb) + snap.configuredMaxHeapMb;
            const qint64 osHeadroom = snap.systemTotalRamMb - combined;
            if (osHeadroom < 3072) {
                if (allowRaise(ResourceWarningKind::SimultaneousClientServerMemoryPressure)) {
                    out.push_back({ResourceWarningKind::SimultaneousClientServerMemoryPressure, LogSeverity::Warning,
                                   "High Combined Client + Server Memory Commitment",
                                   QString("Running Minecraft client (-Xmx %1 MiB) + server (-Xmx %2 MiB) totals %3 MiB out of %4 MiB host RAM.")
                                       .arg(runningClientMaxRamMb).arg(snap.configuredMaxHeapMb).arg(combined).arg(snap.systemTotalRamMb),
                                   nowMs});
                }
            }
        }
    }

    // 5. Low measured TPS (ONLY when actually measured!)
    if (snap.hasTps && snap.tps < settings.lowTpsThreshold) {
        if (allowRaise(ResourceWarningKind::LowMeasuredTps)) {
            out.push_back({ResourceWarningKind::LowMeasuredTps, LogSeverity::Warning,
                           "Low Measured Server TPS",
                           QString("Measured TPS is %1 (below %2 via %3).")
                               .arg(snap.tps, 0, 'f', 1).arg(settings.lowTpsThreshold, 0, 'f', 1)
                               .arg(snap.tpsSource.isEmpty() ? QStringLiteral("server metrics") : snap.tpsSource),
                           nowMs});
        }
    }

    // 6. High measured MSPT (ONLY when actually measured!)
    if (snap.hasMspt && snap.mspt > settings.highMsptThreshold) {
        if (allowRaise(ResourceWarningKind::HighMeasuredMspt)) {
            out.push_back({ResourceWarningKind::HighMeasuredMspt, LogSeverity::Warning,
                           "High Measured Server MSPT",
                           QString("Measured average tick time is %1 ms (above %2 ms threshold).")
                               .arg(snap.mspt, 0, 'f', 1).arg(settings.highMsptThreshold, 0, 'f', 1),
                           nowMs});
        }
    }

    // 7. Insufficient disk space on server volume
    if (snap.diskFreeMb >= 0 && snap.diskFreeMb < settings.minDiskFreeMb) {
        if (allowRaise(ResourceWarningKind::InsufficientDiskSpace)) {
            out.push_back({ResourceWarningKind::InsufficientDiskSpace, LogSeverity::Error,
                           "Low Disk Space on Server Storage",
                           QString("Only %1 MiB free remains on the server storage volume (minimum recommended: %2 MiB).")
                               .arg(snap.diskFreeMb).arg(settings.minDiskFreeMb),
                           nowMs});
        }
    }

    // 8. Server overload log notice
    if (snap.serverOverloadedRecent && !snap.overloadNote.isEmpty()) {
        if (allowRaise(ResourceWarningKind::ServerOverloadLogNotice)) {
            out.push_back({ResourceWarningKind::ServerOverloadLogNotice, LogSeverity::Warning,
                           "Server Reported Tick Overload",
                           snap.overloadNote,
                           nowMs});
        }
    }

    return out;
}

// ================= LIVE SERVICE IMPLEMENTATION =================

ServerMetricsService::ServerMetricsService(ServerRepository* repo,
                                           ServerProcessManager* procMgr,
                                           QObject* parent)
    : QObject(parent), m_repo(repo), m_procMgr(procMgr) {
    m_timer.setInterval(kSampleIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &ServerMetricsService::sampleNow);
}

void ServerMetricsService::setLowPowerSampling(bool lowPower) {
    m_lowPowerSampling = lowPower;
    // Keep essential process supervision active, but relax timer to 3s when GUI is hidden
    m_timer.setInterval(lowPower ? 3000 : kSampleIntervalMs);
}

void ServerMetricsService::ensureTimerRunning() {
    bool anyLocalActive = false;
    for (auto it = m_tracked.constBegin(); it != m_tracked.constEnd(); ++it) {
        const auto st = it.value().snapshot.state;
        if (!it.value().snapshot.hostedInBackground && it.value().pid > 0
            && (st == DedicatedServerState::Starting
                || st == DedicatedServerState::Running
                || st == DedicatedServerState::Stopping)) {
            anyLocalActive = true;
            break;
        }
    }
    if (anyLocalActive) {
        if (!m_timer.isActive()) m_timer.start();
    } else {
        if (m_timer.isActive()) m_timer.stop();
    }
}

void ServerMetricsService::trackServerProcess(const QString& serverId,
                                              qint64 pid,
                                              quint64 startTimeTicks,
                                              DedicatedServerState state,
                                              int configuredMinHeapMb,
                                              int configuredMaxHeapMb,
                                              int maxPlayers,
                                              const QString& bindAddress,
                                              int port,
                                              const QString& runtimeDir,
                                              bool hostedInBackground) {
    if (serverId.isEmpty()) return;
    auto& ts = m_tracked[serverId];
    const bool newProc = (ts.pid != pid || ts.startTimeTicks != startTimeTicks);
    ts.serverId = serverId;
    ts.pid = pid;
    ts.startTimeTicks = startTimeTicks;
    ts.bindAddress = bindAddress.isEmpty() ? QStringLiteral("127.0.0.1") : bindAddress;
    ts.port = port;
    ts.runtimeDir = runtimeDir;
    if (newProc) {
        ts.hasPrevCpu = false;
        ts.prevCpuTicks = 0;
        ts.prevSampleMs = 0;
        ts.sustainedHighCpuSec = 0;
        ts.trackedPlayers.clear();
        ts.lastWarningMs.clear();
        ts.history.clear();
        ts.snapshot = ServerMetricsSnapshot{};
    }

    ts.snapshot.serverId = serverId;
    ts.snapshot.state = state;
    ts.snapshot.hostedInBackground = hostedInBackground;
    ts.snapshot.pid = pid;
    ts.snapshot.startTimeTicks = startTimeTicks;
    ts.snapshot.configuredMinHeapMb = configuredMinHeapMb;
    ts.snapshot.configuredMaxHeapMb = configuredMaxHeapMb;
    ts.snapshot.maxPlayers = maxPlayers;
    ts.snapshot.hasPlayerCount = (state == DedicatedServerState::Running);
    ts.snapshot.playerCount = ts.trackedPlayers.size();

    if (!hostedInBackground && pid > 0) {
        // Capture initial /proc reading immediately so startTimeTicks & baseline CPU ticks are locked in
        const auto reading = readLinuxProcessMetrics(pid, true, startTimeTicks, nullptr);
        if (reading.valid) {
            if (ts.startTimeTicks == 0) {
                ts.startTimeTicks = reading.startTimeTicks;
                ts.snapshot.startTimeTicks = reading.startTimeTicks;
            }
            ts.prevCpuTicks = reading.totalCpuTicks;
            ts.prevSampleMs = QDateTime::currentMSecsSinceEpoch();
            ts.hasPrevCpu = true;
            ts.snapshot.processIdentityVerified = true;
            ts.snapshot.hasRssMetrics = true;
            ts.snapshot.rssMb = static_cast<double>(reading.rssKb) / 1024.0;
            ts.snapshot.threadCount = reading.threadCount;
            ts.snapshot.uptimeSeconds = reading.uptimeSeconds;
        }
    }

    ensureTimerRunning();
    emit serverMetricsUpdated(serverId, ts.snapshot);
}

void ServerMetricsService::updateServerState(const QString& serverId, DedicatedServerState state) {
    auto it = m_tracked.find(serverId);
    if (it == m_tracked.end()) return;
    it.value().snapshot.state = state;
    if (state == DedicatedServerState::Running) {
        it.value().snapshot.hasPlayerCount = true;
    }
    ensureTimerRunning();
    emit serverMetricsUpdated(serverId, it.value().snapshot);
}

void ServerMetricsService::untrackServerProcess(const QString& serverId, DedicatedServerState finalState) {
    auto it = m_tracked.find(serverId);
    if (it == m_tracked.end()) return;
    auto& ts = it.value();
    ts.pid = 0;
    ts.startTimeTicks = 0;
    ts.hasPrevCpu = false;
    ts.sustainedHighCpuSec = 0;
    ts.trackedPlayers.clear();

    ts.snapshot.state = finalState;
    ts.snapshot.pid = 0;
    ts.snapshot.startTimeTicks = 0;
    ts.snapshot.processIdentityVerified = false;
    ts.snapshot.hasCpuMetrics = false;
    ts.snapshot.processCpuCorePercent = 0.0;
    ts.snapshot.hostCpuPercent = 0.0;
    ts.snapshot.hasRssMetrics = false;
    ts.snapshot.rssMb = 0.0;
    ts.snapshot.threadCount = 0;
    ts.snapshot.childProcessCount = 0;
    ts.snapshot.uptimeSeconds = 0;
    ts.snapshot.hasPlayerCount = false;
    ts.snapshot.playerCount = 0;
    ts.snapshot.onlinePlayers.clear();
    ts.snapshot.hasTps = false;
    ts.snapshot.hasMspt = false;
    ts.snapshot.serverOverloadedRecent = false;
    ts.snapshot.warnings.clear();
    ts.snapshot.sampledAtMs = QDateTime::currentMSecsSinceEpoch();

    ensureTimerRunning();
    emit serverMetricsUpdated(serverId, ts.snapshot);
}

void ServerMetricsService::ingestConsoleLine(const QString& serverId, const QString& rawLine) {
    auto it = m_tracked.find(serverId);
    if (it == m_tracked.end()) return;
    auto& ts = it.value();
    const auto ev = parseServerPerformanceLogLine(rawLine);
    if (ev.kind == ParsedServerLogMetricEvent::Kind::None) return;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    switch (ev.kind) {
        case ParsedServerLogMetricEvent::Kind::PlayerJoined:
            ts.trackedPlayers.insert(ev.playerName);
            ts.snapshot.hasPlayerCount = true;
            ts.snapshot.playerCount = ts.trackedPlayers.size();
            ts.snapshot.onlinePlayers = QStringList(ts.trackedPlayers.begin(), ts.trackedPlayers.end());
            ts.snapshot.onlinePlayers.sort(Qt::CaseInsensitive);
            break;
        case ParsedServerLogMetricEvent::Kind::PlayerLeft:
            ts.trackedPlayers.remove(ev.playerName);
            ts.snapshot.hasPlayerCount = true;
            ts.snapshot.playerCount = ts.trackedPlayers.size();
            ts.snapshot.onlinePlayers = QStringList(ts.trackedPlayers.begin(), ts.trackedPlayers.end());
            ts.snapshot.onlinePlayers.sort(Qt::CaseInsensitive);
            break;
        case ParsedServerLogMetricEvent::Kind::TickQueryAverageMspt:
            ts.snapshot.hasMspt = true;
            ts.snapshot.mspt = ev.mspt;
            ts.snapshot.hasTps = true;
            ts.snapshot.tps = ev.tps;
            ts.snapshot.lastTickSampleAtMs = nowMs;
            ts.snapshot.tpsSource = QStringLiteral("Minecraft /tick query");
            ts.snapshot.serverOverloadedRecent = false;
            break;
        case ParsedServerLogMetricEvent::Kind::SparkTpsLine:
            ts.snapshot.hasTps = true;
            ts.snapshot.tps = ev.tps;
            ts.snapshot.lastTickSampleAtMs = nowMs;
            ts.snapshot.tpsSource = QStringLiteral("spark");
            break;
        case ParsedServerLogMetricEvent::Kind::SparkMsptLine:
            ts.snapshot.hasMspt = true;
            ts.snapshot.mspt = ev.mspt;
            ts.snapshot.hasMsptP95 = ev.hasP95;
            ts.snapshot.msptP95 = ev.msptP95;
            ts.snapshot.hasTps = true;
            ts.snapshot.tps = ev.tps;
            ts.snapshot.lastTickSampleAtMs = nowMs;
            ts.snapshot.tpsSource = QStringLiteral("spark");
            break;
        case ParsedServerLogMetricEvent::Kind::ServerOverloaded:
            ts.snapshot.serverOverloadedRecent = true;
            ts.snapshot.overloadNote = QString("Server reported running %1 ms (%2 ticks) behind.")
                                           .arg(ev.behindMs).arg(ev.behindTicks);
            break;
        case ParsedServerLogMetricEvent::Kind::None:
            break;
    }
    emit serverMetricsUpdated(serverId, ts.snapshot);
}

void ServerMetricsService::applyRemoteSnapshot(const ServerMetricsSnapshot& snapshot,
                                               const QVector<ServerMetricPoint>* historyReplacement) {
    if (snapshot.serverId.isEmpty()) return;
    auto& ts = m_tracked[snapshot.serverId];
    ts.serverId = snapshot.serverId;
    ts.pid = snapshot.pid;
    ts.startTimeTicks = snapshot.startTimeTicks;
    ts.snapshot = snapshot;

    if (historyReplacement) {
        ts.history = *historyReplacement;
        if (ts.history.size() > kMaxHistoryPoints) {
            ts.history.erase(ts.history.begin(), ts.history.end() - kMaxHistoryPoints);
        }
    } else if (snapshot.state == DedicatedServerState::Starting
               || snapshot.state == DedicatedServerState::Running
               || snapshot.state == DedicatedServerState::Stopping) {
        ServerMetricPoint pt;
        pt.timestampMs = snapshot.sampledAtMs > 0 ? snapshot.sampledAtMs : QDateTime::currentMSecsSinceEpoch();
        pt.processCpuCorePercent = snapshot.processCpuCorePercent;
        pt.hostCpuPercent = snapshot.hostCpuPercent;
        pt.rssMb = snapshot.rssMb;
        pt.hasJvmHeap = snapshot.hasJvmHeap;
        pt.jvmHeapUsedMb = snapshot.jvmHeapUsedMb;
        pt.hasTps = snapshot.hasTps;
        pt.tps = snapshot.tps;
        pt.hasMspt = snapshot.hasMspt;
        pt.mspt = snapshot.mspt;
        pt.hasPlayerCount = snapshot.hasPlayerCount;
        pt.playerCount = snapshot.playerCount;
        pt.threadCount = snapshot.threadCount;
        appendHistoryPoint(ts, pt);
    }

    emit serverMetricsUpdated(snapshot.serverId, ts.snapshot);
}

void ServerMetricsService::appendHistoryPoint(TrackedServer& ts, const ServerMetricPoint& pt) {
    if (!ts.history.isEmpty() && pt.timestampMs > 0 && ts.history.last().timestampMs == pt.timestampMs) {
        ts.history.last() = pt;
        return;
    }
    if (ts.history.size() >= kMaxHistoryPoints) {
        ts.history.removeFirst();
    }
    ts.history.push_back(pt);
}

void ServerMetricsService::probeSlpIfDue(TrackedServer& ts, qint64 nowMs) {
    if (m_lowPowerSampling) return;
    if (ts.snapshot.state != DedicatedServerState::Running) return;
    if (ts.slpProbeInFlight || ts.port <= 0) return;
    if (ts.lastSlpProbeMs > 0 && (nowMs - ts.lastSlpProbeMs) < kSlpProbeIntervalMs) return;

    ts.lastSlpProbeMs = nowMs;
    ts.slpProbeInFlight = true;

    const QString serverId = ts.serverId;
    const QString host = (ts.bindAddress.isEmpty() || ts.bindAddress == "0.0.0.0" || ts.bindAddress == "::")
                             ? QStringLiteral("127.0.0.1")
                             : ts.bindAddress;
    const int port = ts.port;

    auto* sock = new QTcpSocket(this);
    auto recvBuf = std::make_shared<QByteArray>();
    auto finished = std::make_shared<bool>(false);

    auto cleanup = [this, serverId, sock, finished]() {
        if (*finished) return;
        *finished = true;
        auto it = m_tracked.find(serverId);
        if (it != m_tracked.end()) it.value().slpProbeInFlight = false;
        sock->abort();
        sock->deleteLater();
    };

    QTimer::singleShot(1500, sock, cleanup);
    connect(sock, &QTcpSocket::errorOccurred, this, [cleanup](QAbstractSocket::SocketError) { cleanup(); });
    connect(sock, &QTcpSocket::connected, this, [sock, host, port]() {
        sock->write(buildSlpHandshakeAndStatusPackets(host, port));
    });
    connect(sock, &QTcpSocket::readyRead, this, [this, serverId, sock, recvBuf, cleanup]() {
        recvBuf->append(sock->readAll());
        if (recvBuf->size() > 65536) { cleanup(); return; }
        int pos = 0;
        int packetLen = 0;
        if (!readVarInt(*recvBuf, pos, packetLen)) return;
        if (packetLen <= 0 || packetLen > 65536) { cleanup(); return; }
        if (recvBuf->size() - pos < packetLen) return; // Wait for full packet

        int packetId = 0;
        int jsonLen = 0;
        if (!readVarInt(*recvBuf, pos, packetId) || packetId != 0x00 || !readVarInt(*recvBuf, pos, jsonLen)) {
            cleanup();
            return;
        }
        if (jsonLen <= 0 || pos + jsonLen > recvBuf->size()) { cleanup(); return; }
        SlpStatusResult slp;
        if (parseSlpStatusJson(recvBuf->mid(pos, jsonLen), &slp) && slp.ok) {
            auto it = m_tracked.find(serverId);
            if (it != m_tracked.end() && it.value().snapshot.state == DedicatedServerState::Running) {
                auto& s = it.value().snapshot;
                s.hasPlayerCount = true;
                s.playerCount = slp.onlinePlayers;
                if (slp.maxPlayers > 0) s.maxPlayers = slp.maxPlayers;
                if (!slp.samplePlayerNames.isEmpty()) {
                    s.onlinePlayers = slp.samplePlayerNames;
                    s.onlinePlayers.sort(Qt::CaseInsensitive);
                } else if (slp.onlinePlayers == 0) {
                    s.onlinePlayers.clear();
                    it.value().trackedPlayers.clear();
                }
                emit serverMetricsUpdated(serverId, s);
            }
        }
        cleanup();
    });

    sock->connectToHost(host, static_cast<quint16>(port));
}

void ServerMetricsService::sampleNow() {
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const auto host = probeLinuxHostSystem();
    const long clkTck = linuxClockTicksPerSec();

    for (auto it = m_tracked.begin(); it != m_tracked.end(); ++it) {
        auto& ts = it.value();
        if (ts.snapshot.hostedInBackground) continue; // Supervisor pushes updates for background-hosted servers
        const auto st = ts.snapshot.state;
        const bool active = (st == DedicatedServerState::Starting
                             || st == DedicatedServerState::Running
                             || st == DedicatedServerState::Stopping);
        if (!active || ts.pid <= 0) continue;

        bool pidReused = false;
        const auto reading = readLinuxProcessMetrics(ts.pid, true, ts.startTimeTicks, &pidReused);
        ts.snapshot.hostCpuCores = host.cpuCores;
        ts.snapshot.systemTotalRamMb = host.totalRamMb;
        ts.snapshot.systemAvailableRamMb = host.availableRamMb;
        ts.snapshot.sampledAtMs = nowMs;

        if (!reading.valid) {
            ts.snapshot.processIdentityVerified = false;
            ts.snapshot.pidReuseDetected = pidReused;
            ts.snapshot.hasCpuMetrics = false;
            ts.snapshot.hasRssMetrics = false;
            emit serverMetricsUpdated(ts.serverId, ts.snapshot);
            continue;
        }

        ts.snapshot.processIdentityVerified = true;
        ts.snapshot.pidReuseDetected = false;
        ts.snapshot.hasRssMetrics = true;
        ts.snapshot.rssMb = static_cast<double>(reading.rssKb) / 1024.0;
        ts.snapshot.threadCount = reading.threadCount;
        ts.snapshot.childProcessCount = reading.childProcessCount;
        ts.snapshot.uptimeSeconds = reading.uptimeSeconds;

        if (ts.hasPrevCpu && ts.prevSampleMs > 0) {
            const double elapsedSec = static_cast<double>(nowMs - ts.prevSampleMs) / 1000.0;
            double corePct = 0.0;
            double hostPct = 0.0;
            if (computeCpuPercentages(ts.prevCpuTicks, reading.totalCpuTicks, elapsedSec, clkTck,
                                      host.cpuCores, &corePct, &hostPct)) {
                ts.snapshot.hasCpuMetrics = true;
                ts.snapshot.processCpuCorePercent = corePct;
                ts.snapshot.hostCpuPercent = hostPct;
            }
        }
        ts.prevCpuTicks = reading.totalCpuTicks;
        ts.prevSampleMs = nowMs;
        ts.hasPrevCpu = true;

        if (ts.snapshot.hasCpuMetrics && ts.snapshot.hostCpuPercent >= m_settings.cpuSustainedThresholdHostPct) {
            ts.sustainedHighCpuSec += qMax(1, m_timer.interval() / 1000);
        } else {
            ts.sustainedHighCpuSec = 0;
        }

        if (!ts.runtimeDir.isEmpty()) {
            const QStorageInfo si(ts.runtimeDir);
            if (si.isValid() && si.isReady()) {
                ts.snapshot.diskFreeMb = si.bytesAvailable() / (1024LL * 1024LL);
            }
        }

        // Expire stale tick query reading after 5 minutes if no new reading arrived
        if (ts.snapshot.lastTickSampleAtMs > 0 && (nowMs - ts.snapshot.lastTickSampleAtMs) > 300000LL) {
            ts.snapshot.hasTps = false;
            ts.snapshot.hasMspt = false;
            ts.snapshot.hasMsptP95 = false;
        }

        ts.snapshot.warnings = evaluateResourceWarnings(
            ts.snapshot, m_settings, ts.sustainedHighCpuSec, m_runningClientMaxRamMb, nowMs, &ts.lastWarningMs);

        ServerMetricPoint pt;
        pt.timestampMs = nowMs;
        pt.processCpuCorePercent = ts.snapshot.processCpuCorePercent;
        pt.hostCpuPercent = ts.snapshot.hostCpuPercent;
        pt.rssMb = ts.snapshot.rssMb;
        pt.hasJvmHeap = ts.snapshot.hasJvmHeap;
        pt.jvmHeapUsedMb = ts.snapshot.jvmHeapUsedMb;
        pt.hasTps = ts.snapshot.hasTps;
        pt.tps = ts.snapshot.tps;
        pt.hasMspt = ts.snapshot.hasMspt;
        pt.mspt = ts.snapshot.mspt;
        pt.hasPlayerCount = ts.snapshot.hasPlayerCount;
        pt.playerCount = ts.snapshot.playerCount;
        pt.threadCount = ts.snapshot.threadCount;
        appendHistoryPoint(ts, pt);

        probeSlpIfDue(ts, nowMs);
        emit serverMetricsUpdated(ts.serverId, ts.snapshot);
    }

    emit metricsTickCompleted();
}

ServerMetricsSnapshot ServerMetricsService::snapshotForServer(const QString& serverId) const {
    const auto it = m_tracked.constFind(serverId);
    if (it != m_tracked.constEnd()) return it.value().snapshot;

    ServerMetricsSnapshot empty;
    empty.serverId = serverId;
    if (m_repo) {
        if (const auto* rec = m_repo->findById(serverId)) {
            empty.configuredMinHeapMb = rec->minRamMb;
            empty.configuredMaxHeapMb = rec->maxRamMb;
            empty.state = (rec->installState == ServerInstallState::Installed)
                              ? DedicatedServerState::Stopped
                              : DedicatedServerState::NotInstalled;
        }
    }
    return empty;
}

QVector<ServerMetricPoint> ServerMetricsService::historyForServer(const QString& serverId,
                                                                  MetricsHistoryRange range) const {
    const auto it = m_tracked.constFind(serverId);
    if (it == m_tracked.constEnd() || it.value().history.isEmpty()) return {};
    const auto& hist = it.value().history;
    const int maxPts = static_cast<int>(range);
    const qint64 cutoffMs = QDateTime::currentMSecsSinceEpoch() - static_cast<qint64>(maxPts) * 1000LL;
    QVector<ServerMetricPoint> out;
    out.reserve(qMin(hist.size(), maxPts));
    for (const auto& pt : hist) {
        if (pt.timestampMs == 0 || pt.timestampMs >= cutoffMs) {
            out.push_back(pt);
        }
    }
    if (out.size() > maxPts) {
        out.erase(out.begin(), out.end() - maxPts);
    }
    return out;
}

QVector<ServerMetricPoint> ServerMetricsService::fullHistoryForServer(const QString& serverId) const {
    const auto it = m_tracked.constFind(serverId);
    return (it != m_tracked.constEnd()) ? it.value().history : QVector<ServerMetricPoint>{};
}

int ServerMetricsService::totalRunningServerCount() const {
    int cnt = 0;
    for (auto it = m_tracked.constBegin(); it != m_tracked.constEnd(); ++it) {
        const auto s = it.value().snapshot.state;
        if (s == DedicatedServerState::Starting || s == DedicatedServerState::Running || s == DedicatedServerState::Stopping) {
            ++cnt;
        }
    }
    return cnt;
}

double ServerMetricsService::totalRunningServerHostCpuPercent() const {
    double sum = 0.0;
    for (auto it = m_tracked.constBegin(); it != m_tracked.constEnd(); ++it) {
        const auto& s = it.value().snapshot;
        if ((s.state == DedicatedServerState::Starting || s.state == DedicatedServerState::Running || s.state == DedicatedServerState::Stopping)
            && s.hasCpuMetrics) {
            sum += s.hostCpuPercent;
        }
    }
    return std::clamp(sum, 0.0, 100.0);
}

double ServerMetricsService::totalRunningServerRssMb() const {
    double sum = 0.0;
    for (auto it = m_tracked.constBegin(); it != m_tracked.constEnd(); ++it) {
        const auto& s = it.value().snapshot;
        if ((s.state == DedicatedServerState::Starting || s.state == DedicatedServerState::Running || s.state == DedicatedServerState::Stopping)
            && s.hasRssMetrics) {
            sum += s.rssMb;
        }
    }
    return sum;
}

int ServerMetricsService::totalRunningServerConfiguredMaxHeapMb() const {
    int sum = 0;
    for (auto it = m_tracked.constBegin(); it != m_tracked.constEnd(); ++it) {
        const auto& s = it.value().snapshot;
        if (s.state == DedicatedServerState::Starting || s.state == DedicatedServerState::Running || s.state == DedicatedServerState::Stopping) {
            sum += s.configuredMaxHeapMb;
        }
    }
    return sum;
}

} // namespace hiko
