#include "TaskManager.h"

#include <QtMath>

namespace hiko {

TaskManager::TaskManager(QObject* parent) : QObject(parent) {}

int TaskManager::indexOf(const QString& taskId) const {
    for (int i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks[i].id == taskId) return i;
    }
    return -1;
}

QString TaskManager::registerTask(const QString& title,
                                  AppTaskType type,
                                  const QString& targetName,
                                  const QString& initialPhase,
                                  AppTaskState initialState,
                                  QObject* cancelContext,
                                  std::function<void()> cancelFn,
                                  QObject* retryContext,
                                  std::function<void()> retryFn) {
    AppTaskRecord rec;
    rec.id = QString("task-%1").arg(m_nextSeq++);
    rec.title = title.trimmed().isEmpty() ? appTaskTypeName(type) : title.trimmed();
    rec.type = type;
    rec.targetName = targetName.trimmed();
    rec.phaseText = initialPhase.trimmed();
    rec.state = initialState;
    rec.canCancel = static_cast<bool>(cancelFn) && rec.isActive();
    rec.canRetry = static_cast<bool>(retryFn);
    rec.createdAtUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);

    TaskCallbacks cb;
    cb.hasCancelContext = (cancelContext != nullptr);
    cb.cancelContext = cancelContext;
    cb.cancelFn = std::move(cancelFn);
    cb.hasRetryContext = (retryContext != nullptr);
    cb.retryContext = retryContext;
    cb.retryFn = std::move(retryFn);

    m_tasks.prepend(rec);
    m_callbacks.insert(rec.id, std::move(cb));
    pruneOldFinishedTasks();

    emit taskAdded(rec.id);
    emit tasksChanged();
    return rec.id;
}

void TaskManager::updateTask(const QString& taskId,
                             AppTaskState state,
                             const QString& phaseText,
                             qint64 bytesReceived,
                             qint64 bytesTotal,
                             int progressPercent,
                             double speedBytesPerSec) {
    const int idx = indexOf(taskId);
    if (idx < 0) return;

    auto& t = m_tasks[idx];
    t.state = state;
    if (!phaseText.isEmpty()) t.phaseText = phaseText;
    if (bytesReceived >= 0) t.bytesReceived = bytesReceived;
    if (bytesTotal >= 0) t.bytesTotal = bytesTotal;

    if (progressPercent >= 0) {
        t.progressPercent = qBound(0, progressPercent, 100);
    } else if (t.bytesTotal > 0 && t.bytesReceived >= 0) {
        const double pct = (static_cast<double>(t.bytesReceived) * 100.0) / static_cast<double>(t.bytesTotal);
        t.progressPercent = qBound(0, static_cast<int>(qRound(pct)), 100);
    } else {
        t.progressPercent = -1; // Honest indeterminate progress
    }

    t.speedBytesPerSec = (state == AppTaskState::Running && speedBytesPerSec > 0.0) ? speedBytesPerSec : 0.0;
    if (state == AppTaskState::Running && t.bytesTotal > 0 && t.bytesReceived >= 0 &&
        t.bytesTotal >= t.bytesReceived && t.speedBytesPerSec >= 1024.0) {
        t.etaSeconds = static_cast<qint64>(
            static_cast<double>(t.bytesTotal - t.bytesReceived) / t.speedBytesPerSec);
    } else {
        t.etaSeconds = -1;
    }

    const auto cbIt = m_callbacks.constFind(taskId);
    const bool hasCancel = (cbIt != m_callbacks.constEnd() && static_cast<bool>(cbIt->cancelFn) &&
                            (!cbIt->hasCancelContext || !cbIt->cancelContext.isNull()));
    t.canCancel = t.isActive() && hasCancel;

    emit taskUpdated(taskId);
    emit tasksChanged();
}

void TaskManager::setRetryHandler(const QString& taskId, QObject* retryContext, std::function<void()> retryFn) {
    const int idx = indexOf(taskId);
    if (idx < 0) return;
    auto& cb = m_callbacks[taskId];
    cb.hasRetryContext = (retryContext != nullptr);
    cb.retryContext = retryContext;
    cb.retryFn = std::move(retryFn);
    m_tasks[idx].canRetry = static_cast<bool>(cb.retryFn);
    emit taskUpdated(taskId);
    emit tasksChanged();
}

void TaskManager::setCancelHandler(const QString& taskId, QObject* cancelContext, std::function<void()> cancelFn) {
    const int idx = indexOf(taskId);
    if (idx < 0) return;
    auto& cb = m_callbacks[taskId];
    cb.hasCancelContext = (cancelContext != nullptr);
    cb.cancelContext = cancelContext;
    cb.cancelFn = std::move(cancelFn);
    m_tasks[idx].canCancel = m_tasks[idx].isActive() && static_cast<bool>(cb.cancelFn);
    emit taskUpdated(taskId);
    emit tasksChanged();
}

void TaskManager::finishTask(const QString& taskId,
                             AppTaskState terminalState,
                             const QString& phaseOrSummary,
                             const QString& errorDetails) {
    const int idx = indexOf(taskId);
    if (idx < 0) return;

    auto& t = m_tasks[idx];
    if (terminalState != AppTaskState::Completed &&
        terminalState != AppTaskState::Failed &&
        terminalState != AppTaskState::Cancelled) {
        terminalState = AppTaskState::Completed;
    }
    t.state = terminalState;
    if (!phaseOrSummary.trimmed().isEmpty()) {
        t.phaseText = phaseOrSummary.trimmed();
    } else if (terminalState == AppTaskState::Completed) {
        t.phaseText = "Completed";
    } else if (terminalState == AppTaskState::Cancelled) {
        t.phaseText = "Cancelled";
    } else {
        t.phaseText = "Failed";
    }

    if (terminalState == AppTaskState::Completed) {
        t.progressPercent = 100;
        if (t.bytesTotal > 0 && t.bytesReceived >= 0 && t.bytesReceived < t.bytesTotal) {
            t.bytesReceived = t.bytesTotal;
        }
        t.errorDetails.clear();
    } else if (terminalState == AppTaskState::Failed) {
        t.errorDetails = errorDetails.trimmed().isEmpty() ? t.phaseText : errorDetails.trimmed();
    } else {
        t.errorDetails = errorDetails.trimmed();
    }

    t.speedBytesPerSec = 0.0;
    t.etaSeconds = -1;
    t.canCancel = false;
    t.finishedAtUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);

    // Drop cancel callback once finished so no stale cancellation can fire
    if (m_callbacks.contains(taskId)) {
        m_callbacks[taskId].cancelFn = {};
    }

    pruneOldFinishedTasks();
    emit taskUpdated(taskId);
    emit tasksChanged();
}

bool TaskManager::cancelTask(const QString& taskId) {
    const int idx = indexOf(taskId);
    if (idx < 0) return false;
    auto& t = m_tasks[idx];
    if (!t.isActive() || !t.canCancel) return false;

    const auto it = m_callbacks.find(taskId);
    if (it == m_callbacks.end() || !it->cancelFn) return false;
    // If a context QObject was provided and has been destroyed, refuse unsafe invocation
    if (it->hasCancelContext && it->cancelContext.isNull()) {
        finishTask(taskId, AppTaskState::Cancelled, "Cancelled");
        return true;
    }
    auto fn = it->cancelFn;
    t.phaseText = "Cancelling...";
    t.canCancel = false;
    emit taskUpdated(taskId);
    emit tasksChanged();

    fn();
    return true;
}

bool TaskManager::retryTask(const QString& taskId) {
    const int idx = indexOf(taskId);
    if (idx < 0) return false;
    const auto& t = m_tasks[idx];
    if (t.state != AppTaskState::Failed && t.state != AppTaskState::Cancelled) return false;

    const auto it = m_callbacks.find(taskId);
    if (it == m_callbacks.end() || !it->retryFn) return false;
    if (it->hasRetryContext && it->retryContext.isNull()) {
        return false;
    }
    auto fn = it->retryFn;
    fn();
    return true;
}

int TaskManager::clearCompleted() {
    int removed = 0;
    for (int i = m_tasks.size() - 1; i >= 0; --i) {
        if (m_tasks[i].isFinished()) {
            m_callbacks.remove(m_tasks[i].id);
            m_tasks.removeAt(i);
            ++removed;
        }
    }
    if (removed > 0) {
        emit tasksChanged();
    }
    return removed;
}

const AppTaskRecord* TaskManager::findTask(const QString& taskId) const {
    const int idx = indexOf(taskId);
    return idx >= 0 ? &m_tasks[idx] : nullptr;
}

int TaskManager::activeTaskCount() const {
    int n = 0;
    for (const auto& t : m_tasks) {
        if (t.isActive()) ++n;
    }
    return n;
}

int TaskManager::finishedTaskCount() const {
    int n = 0;
    for (const auto& t : m_tasks) {
        if (t.isFinished()) ++n;
    }
    return n;
}

void TaskManager::pruneOldFinishedTasks() {
    int finished = 0;
    for (int i = 0; i < m_tasks.size(); ++i) {
        if (m_tasks[i].isFinished()) {
            ++finished;
            if (finished > kMaxRetainedFinishedTasks) {
                m_callbacks.remove(m_tasks[i].id);
                m_tasks.removeAt(i);
                --i;
            }
        }
    }
}

QString TaskManager::formatBytes(qint64 bytes) {
    if (bytes < 0) return {};
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024LL * 1024LL) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1024LL * 1024LL * 1024LL) return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    return QString("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

QString TaskManager::formatSpeed(double bytesPerSec) {
    if (bytesPerSec < 1024.0) return {};
    if (bytesPerSec < 1024.0 * 1024.0) return QString("%1 KB/s").arg(bytesPerSec / 1024.0, 0, 'f', 0);
    return QString("%1 MB/s").arg(bytesPerSec / (1024.0 * 1024.0), 0, 'f', 1);
}

QString TaskManager::formatEta(qint64 seconds) {
    if (seconds < 0) return {};
    if (seconds < 60) return QString("%1s").arg(seconds);
    const qint64 mins = seconds / 60;
    const qint64 secs = seconds % 60;
    if (mins < 60) return QString("%1m %2s").arg(mins).arg(secs, 2, 10, QChar('0'));
    const qint64 hrs = mins / 60;
    return QString("%1h %2m").arg(hrs).arg(mins % 60, 2, 10, QChar('0'));
}

} // namespace hiko
