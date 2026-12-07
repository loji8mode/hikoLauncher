#pragma once

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVector>
#include <functional>

namespace hiko {

enum class AppTaskState {
    Queued = 0,
    Running = 1,
    Completed = 2,
    Failed = 3,
    Cancelled = 4
};

inline QString appTaskStateName(AppTaskState s) {
    switch (s) {
        case AppTaskState::Queued:    return "Queued";
        case AppTaskState::Running:   return "Running";
        case AppTaskState::Completed: return "Completed";
        case AppTaskState::Failed:    return "Failed";
        case AppTaskState::Cancelled: return "Cancelled";
    }
    return "Queued";
}

enum class AppTaskType {
    MinecraftInstall = 0,
    JavaInstall = 1,
    LoaderInstall = 2,
    ContentInstall = 3,
    DependencyInstall = 4,
    ModpackInstall = 5,
    ServerInstall = 6,
    Backup = 7,
    Restore = 8,
    LauncherUpdate = 9,
    Other = 10
};

inline QString appTaskTypeName(AppTaskType t) {
    switch (t) {
        case AppTaskType::MinecraftInstall:  return "Minecraft";
        case AppTaskType::JavaInstall:       return "Java Runtime";
        case AppTaskType::LoaderInstall:     return "Mod Loader";
        case AppTaskType::ContentInstall:    return "Content";
        case AppTaskType::DependencyInstall: return "Dependencies";
        case AppTaskType::ModpackInstall:    return "Modpack";
        case AppTaskType::ServerInstall:     return "Dedicated Server";
        case AppTaskType::Backup:            return "Backup";
        case AppTaskType::Restore:           return "Restore";
        case AppTaskType::LauncherUpdate:    return "Launcher Update";
        case AppTaskType::Other:             return "Task";
    }
    return "Task";
}

struct AppTaskRecord {
    QString id;
    QString title;
    AppTaskType type = AppTaskType::Other;
    QString targetName;       // Profile or server display name
    QString phaseText;        // Current real operation phase
    AppTaskState state = AppTaskState::Queued;

    // Real measurable transfer / progress data (-1 means unknown/indeterminate — NEVER fabricated!)
    qint64 bytesReceived = -1;
    qint64 bytesTotal = -1;
    int progressPercent = -1; // -1 = indeterminate, 0..100 = genuine measurable percent
    double speedBytesPerSec = 0.0;
    qint64 etaSeconds = -1;

    QString errorDetails;
    bool canCancel = false;
    bool canRetry = false;
    QString createdAtUtc;
    QString finishedAtUtc;

    bool isActive() const {
        return state == AppTaskState::Queued || state == AppTaskState::Running;
    }
    bool isFinished() const {
        return state == AppTaskState::Completed || state == AppTaskState::Failed || state == AppTaskState::Cancelled;
    }
};

// Application-wide, widget-free real task & download queue manager inside hiko_core.
// Tracks ONLY genuine active and recently finished operations from real launcher services.
// Zero mock tasks, zero simulated progress, zero fabricated speeds/ETAs.
class TaskManager : public QObject {
    Q_OBJECT
public:
    static constexpr int kMaxRetainedFinishedTasks = 100;

    explicit TaskManager(QObject* parent = nullptr);

    // Register a new real operation and return its stable task ID.
    // Optional cancelContext/cancelFn and retryContext/retryFn are guarded by QPointer so
    // destroyed service/UI callers can never cause use-after-free.
    QString registerTask(const QString& title,
                         AppTaskType type,
                         const QString& targetName,
                         const QString& initialPhase = QString(),
                         AppTaskState initialState = AppTaskState::Running,
                         QObject* cancelContext = nullptr,
                         std::function<void()> cancelFn = {},
                         QObject* retryContext = nullptr,
                         std::function<void()> retryFn = {});

    // Update progress for an existing task. If bytesTotal <= 0 and progressPercent < 0,
    // the UI renders an honest indeterminate bar rather than an invented percentage.
    void updateTask(const QString& taskId,
                    AppTaskState state,
                    const QString& phaseText,
                    qint64 bytesReceived = -1,
                    qint64 bytesTotal = -1,
                    int progressPercent = -1,
                    double speedBytesPerSec = 0.0);

    // Update/replace safe retry callback for a task (e.g., if a caller wants retryable failure).
    void setRetryHandler(const QString& taskId, QObject* retryContext, std::function<void()> retryFn);
    void setCancelHandler(const QString& taskId, QObject* cancelContext, std::function<void()> cancelFn);

    // Transition task to a terminal state (Completed, Failed, or Cancelled).
    void finishTask(const QString& taskId,
                    AppTaskState terminalState,
                    const QString& phaseOrSummary = QString(),
                    const QString& errorDetails = QString());

    // Invoke real cancellation callback if task is active and cancellable.
    bool cancelTask(const QString& taskId);

    // Invoke real retry callback if task failed/cancelled and supports safe retry.
    bool retryTask(const QString& taskId);

    // Remove finished task records from the queue list ONLY (never deletes files on disk).
    int clearCompleted();

    const QVector<AppTaskRecord>& tasks() const { return m_tasks; }
    const AppTaskRecord* findTask(const QString& taskId) const;
    int activeTaskCount() const;
    int finishedTaskCount() const;

    static QString formatBytes(qint64 bytes);
    static QString formatSpeed(double bytesPerSec);
    static QString formatEta(qint64 seconds);

signals:
    void tasksChanged();
    void taskAdded(const QString& taskId);
    void taskUpdated(const QString& taskId);

private:
    struct TaskCallbacks {
        bool hasCancelContext = false;
        QPointer<QObject> cancelContext;
        std::function<void()> cancelFn;
        bool hasRetryContext = false;
        QPointer<QObject> retryContext;
        std::function<void()> retryFn;
    };

    int indexOf(const QString& taskId) const;
    void pruneOldFinishedTasks();

    QVector<AppTaskRecord> m_tasks;
    QHash<QString, TaskCallbacks> m_callbacks;
    quint64 m_nextSeq = 1;
};

} // namespace hiko
