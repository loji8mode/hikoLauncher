#pragma once

#include "Models.h"
#include "ServerModels.h"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVector>

namespace hiko {

class ServerProcessManager;
class ServerRepository;

// Selectable native graph history ranges (§8).
enum class MetricsHistoryRange {
    Last1Min = 60,
    Last5Min = 300,
    Last15Min = 900,
    Last1Hour = 3600
};

inline QString metricsHistoryRangeLabel(MetricsHistoryRange r) {
    switch (r) {
        case MetricsHistoryRange::Last1Min: return "1 min";
        case MetricsHistoryRange::Last5Min: return "5 min";
        case MetricsHistoryRange::Last15Min: return "15 min";
        case MetricsHistoryRange::Last1Hour: return "1 hour";
    }
    return "5 min";
}

// Configurable resource warning thresholds (§9). Never auto-kills or mutates JVM flags.
struct ServerMonitoringSettings {
    bool warningsEnabled = true;
    double cpuSustainedThresholdHostPct = 85.0; // % of total host CPU capacity
    int cpuSustainedSeconds = 15;               // Consecutive seconds before warning
    int minAvailableHostRamMb = 1536;           // Warn if host MemAvailable < 1.5 GiB
    int minDiskFreeMb = 2048;                   // Warn if server volume < 2 GiB free
    double lowTpsThreshold = 18.0;              // Only when TPS is actually measured
    double highMsptThreshold = 45.0;            // Only when MSPT is actually measured
    int warningCooldownSeconds = 60;            // Suppress repeated warning spam
};

// Raw Linux /proc/<pid> reading (§6).
struct ProcProcessReading {
    bool valid = false;
    qint64 pid = 0;
    quint64 startTimeTicks = 0;     // /proc/<pid>/stat field 22 (PID-reuse guard)
    quint64 totalCpuTicks = 0;      // utime + stime in clock ticks (including children if requested)
    qint64 rssKb = 0;               // VmRSS from /proc/<pid>/status (NOT JVM heap!)
    int threadCount = 0;            // Threads from /proc/<pid>/status
    qint64 uptimeSeconds = 0;       // Derived from /proc/uptime - startTimeTicks/clkTck
    int childProcessCount = 0;
};

// Host-level Linux /proc/meminfo & CPU reading.
struct HostSystemSnapshot {
    int cpuCores = 4;
    qint64 totalRamMb = 0;
    qint64 availableRamMb = 0;
    double systemUptimeSec = 0.0;
};

// Compact bounded history point stored in per-server ring buffer (max 3,600 samples = 1h @ 1Hz).
struct ServerMetricPoint {
    qint64 timestampMs = 0;
    double processCpuCorePercent = 0.0; // 100% = 1 fully occupied CPU core
    double hostCpuPercent = 0.0;        // 0..100% of total host CPU capacity
    double rssMb = 0.0;                 // Linux process RSS in MiB (NOT JVM heap)
    bool hasJvmHeap = false;
    double jvmHeapUsedMb = 0.0;         // Only set when real JVM heap metric is available
    bool hasTps = false;
    double tps = 0.0;                   // Only set when genuinely measured (e.g. /tick query)
    bool hasMspt = false;
    double mspt = 0.0;                  // Only set when genuinely measured (ms per tick)
    bool hasPlayerCount = false;
    int playerCount = 0;
    int threadCount = 0;

    QJsonObject toJson() const;
    static ServerMetricPoint fromJson(const QJsonObject& o);
};

enum class ResourceWarningKind {
    SustainedCpuSaturation = 0,
    InsufficientAvailableSystemRam,
    ExcessiveServerRamAllocation,
    SimultaneousClientServerMemoryPressure,
    LowMeasuredTps,
    HighMeasuredMspt,
    InsufficientDiskSpace,
    ServerOverloadLogNotice
};

struct ServerResourceWarning {
    ResourceWarningKind kind = ResourceWarningKind::SustainedCpuSaturation;
    LogSeverity severity = LogSeverity::Warning;
    QString title;
    QString detail;
    qint64 raisedAtMs = 0;

    QJsonObject toJson() const;
    static ServerResourceWarning fromJson(const QJsonObject& o);
};

// Complete real-time metrics snapshot for one dedicated server (§5-§9).
struct ServerMetricsSnapshot {
    QString serverId;
    DedicatedServerState state = DedicatedServerState::Stopped;
    bool hostedInBackground = false;

    qint64 pid = 0;
    quint64 startTimeTicks = 0;
    bool processIdentityVerified = false;
    bool pidReuseDetected = false;

    // CPU metrics (§6 — explicitly distinguished!)
    bool hasCpuMetrics = false;
    double processCpuCorePercent = 0.0; // 100% = 1 full core (can exceed 100% on multi-core)
    double hostCpuPercent = 0.0;        // % of total host CPU capacity (processCpuCorePercent / hostCpuCores)
    int hostCpuCores = 4;

    // Memory metrics (§6 — RSS strictly separated from JVM heap & -Xmx!)
    bool hasRssMetrics = false;
    double rssMb = 0.0;                 // Actual Linux process Resident Set Size (MiB)
    int configuredMinHeapMb = 0;        // Configured -Xms (MiB)
    int configuredMaxHeapMb = 0;        // Configured -Xmx (MiB — NOT current heap usage!)
    bool hasJvmHeap = false;            // False unless real JVM heap telemetry exists
    double jvmHeapUsedMb = 0.0;
    QString jvmHeapUnavailableReason =
        "Live JVM heap telemetry is unavailable without JMX/agent; Process RSS and configured -Xmx are shown separately.";

    // Process runtime
    qint64 uptimeSeconds = 0;
    int threadCount = 0;
    int childProcessCount = 0;

    // Minecraft gameplay & performance metrics (§7)
    bool hasPlayerCount = false;
    int playerCount = 0;
    int maxPlayers = 0;
    QStringList onlinePlayers;

    bool hasTps = false;
    double tps = 0.0;
    bool hasMspt = false;
    double mspt = 0.0;
    double msptP95 = 0.0;
    bool hasMsptP95 = false;
    qint64 lastTickSampleAtMs = 0;
    QString tpsSource; // e.g. "Minecraft /tick query" or "spark"
    QString tpsUnavailableReason =
        "Unavailable — run 'Sample TPS/MSPT (/tick query)' on Minecraft 1.20.3+ (hikoLauncher never spams the console or enables RCON/JMX silently).";
    bool serverOverloadedRecent = false;
    QString overloadNote;

    // Host & storage context (§9)
    qint64 diskFreeMb = -1;
    qint64 systemTotalRamMb = 0;
    qint64 systemAvailableRamMb = 0;
    qint64 sampledAtMs = 0;

    QVector<ServerResourceWarning> warnings;

    QJsonObject toJson() const;
    static ServerMetricsSnapshot fromJson(const QJsonObject& o);
};

// Parsed result from a real Minecraft server log line (player join/leave, /tick query, overload).
struct ParsedServerLogMetricEvent {
    enum class Kind {
        None,
        PlayerJoined,
        PlayerLeft,
        TickQueryAverageMspt,
        SparkTpsLine,
        SparkMsptLine,
        ServerOverloaded
    };
    Kind kind = Kind::None;
    QString playerName;
    double tps = 0.0;
    double mspt = 0.0;
    double msptP95 = 0.0;
    bool hasP95 = false;
    int behindMs = 0;
    int behindTicks = 0;
};

// Result of a lightweight non-intrusive Minecraft Server List Ping (SLP) status probe.
struct SlpStatusResult {
    bool ok = false;
    int onlinePlayers = 0;
    int maxPlayers = 0;
    QStringList samplePlayerNames;
    QString versionName;
    QString errorMessage;
};

// Widget-free real-time dedicated server metrics service (§§5-9, §27).
// Reusable identically in both the GUI process and the headless hikoServerSupervisor daemon.
class ServerMetricsService : public QObject {
    Q_OBJECT
public:
    static constexpr int kMaxHistoryPoints = 3600; // 1 hour @ 1s (bounded ring buffer, ~230 KB/server)
    static constexpr int kSampleIntervalMs = 1000;
    static constexpr int kSlpProbeIntervalMs = 5000;

    explicit ServerMetricsService(ServerRepository* repo,
                                  ServerProcessManager* procMgr = nullptr,
                                  QObject* parent = nullptr);

    void setMonitoringSettings(const ServerMonitoringSettings& s) { m_settings = s; }
    const ServerMonitoringSettings& monitoringSettings() const { return m_settings; }

    // Set total configured max RAM (MiB) of currently running Minecraft client games (for §9 headroom warning).
    void setRunningClientRamMb(int totalClientMaxRamMb) { m_runningClientMaxRamMb = qMax(0, totalClientMaxRamMb); }
    int runningClientRamMb() const { return m_runningClientMaxRamMb; }

    // Pause non-essential SLP probes or UI emissions when GUI is hidden (never stops supervisor monitoring).
    void setLowPowerSampling(bool lowPower);
    bool isLowPowerSampling() const { return m_lowPowerSampling; }

    // Register / unregister an actively tracked process (used by local ServerProcessManager & supervisor).
    void trackServerProcess(const QString& serverId,
                            qint64 pid,
                            quint64 startTimeTicks,
                            DedicatedServerState state,
                            int configuredMinHeapMb,
                            int configuredMaxHeapMb,
                            int maxPlayers,
                            const QString& bindAddress,
                            int port,
                            const QString& runtimeDir,
                            bool hostedInBackground);
    void updateServerState(const QString& serverId, DedicatedServerState state);
    void untrackServerProcess(const QString& serverId, DedicatedServerState finalState);

    // Feed real console lines so player joins/leaves & /tick query results update immediately.
    void ingestConsoleLine(const QString& serverId, const QString& rawLine);

    // Inject remote snapshot/history received from hikoServerSupervisor over secure local IPC (Stage 4.2B).
    void applyRemoteSnapshot(const ServerMetricsSnapshot& snapshot,
                             const QVector<ServerMetricPoint>* historyReplacement = nullptr);

    // Accessors
    ServerMetricsSnapshot snapshotForServer(const QString& serverId) const;
    QVector<ServerMetricPoint> historyForServer(const QString& serverId,
                                                MetricsHistoryRange range = MetricsHistoryRange::Last5Min) const;
    QVector<ServerMetricPoint> fullHistoryForServer(const QString& serverId) const;
    int totalRunningServerCount() const;
    double totalRunningServerHostCpuPercent() const;
    double totalRunningServerRssMb() const;
    int totalRunningServerConfiguredMaxHeapMb() const;

    // Trigger one immediate sample cycle (useful in tests & immediately after state transitions).
    void sampleNow();

    // Pure deterministic static helpers (unit-tested directly — §§5-9, §28)
    static bool parseProcStatContent(const QByteArray& statContent,
                                     long clkTck,
                                     double systemUptimeSec,
                                     ProcProcessReading* out);
    static bool parseProcStatusContent(const QByteArray& statusContent,
                                       qint64* rssKbOut,
                                       int* threadsOut);
    static bool parseProcMeminfoContent(const QByteArray& meminfoContent,
                                        qint64* totalRamMbOut,
                                        qint64* availRamMbOut);
    static ProcProcessReading readLinuxProcessMetrics(qint64 pid,
                                                      bool includeChildren = true,
                                                      quint64 expectedStartTimeTicks = 0,
                                                      bool* pidReusedOut = nullptr);
    static HostSystemSnapshot probeLinuxHostSystem();
    static bool computeCpuPercentages(quint64 prevProcTicks,
                                      quint64 currProcTicks,
                                      double elapsedWallSec,
                                      long clkTck,
                                      int hostCpuCores,
                                      double* processCorePctOut,
                                      double* hostCpuPctOut);
    static ParsedServerLogMetricEvent parseServerPerformanceLogLine(const QString& rawLine);
    static QVector<ServerResourceWarning> evaluateResourceWarnings(
        const ServerMetricsSnapshot& snap,
        const ServerMonitoringSettings& settings,
        int sustainedHighCpuSeconds,
        int runningClientMaxRamMb,
        qint64 nowMs,
        QHash<int, qint64>* lastWarningTimesByKind = nullptr);

    // Lightweight standard Minecraft Server List Ping (SLP 1.7+–26.x) wire helpers (zero console spam!)
    static QByteArray buildSlpHandshakeAndStatusPackets(const QString& host, int port, int protocolVersion = 767);
    static bool parseSlpStatusJson(const QByteArray& jsonPayload, SlpStatusResult* out);
    static QString formatUptime(qint64 uptimeSeconds);

signals:
    void serverMetricsUpdated(const QString& serverId, const ServerMetricsSnapshot& snapshot);
    void metricsTickCompleted();

private:
    struct TrackedServer {
        QString serverId;
        qint64 pid = 0;
        quint64 startTimeTicks = 0;
        bool hasPrevCpu = false;
        quint64 prevCpuTicks = 0;
        qint64 prevSampleMs = 0;
        int sustainedHighCpuSec = 0;

        QString bindAddress = "127.0.0.1";
        int port = 25565;
        QString runtimeDir;
        qint64 lastSlpProbeMs = 0;
        bool slpProbeInFlight = false;

        QSet<QString> trackedPlayers;
        QHash<int, qint64> lastWarningMs;
        ServerMetricsSnapshot snapshot;
        QVector<ServerMetricPoint> history; // Bounded to kMaxHistoryPoints
    };

    void ensureTimerRunning();
    void appendHistoryPoint(TrackedServer& ts, const ServerMetricPoint& pt);
    void probeSlpIfDue(TrackedServer& ts, qint64 nowMs);

    ServerRepository* m_repo = nullptr;
    ServerProcessManager* m_procMgr = nullptr;
    ServerMonitoringSettings m_settings;
    int m_runningClientMaxRamMb = 0;
    bool m_lowPowerSampling = false;
    QTimer m_timer;
    QHash<QString, TrackedServer> m_tracked;
};

} // namespace hiko
