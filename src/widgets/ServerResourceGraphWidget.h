#pragma once

#include "../core/AppState.h"
#include "../core/ServerMetricsService.h"

#include <QWidget>

namespace hiko {

enum class MetricChartKind {
    CombinedAllServers = 0, // Backward-compatible aggregate view
    CpuCoreAndHost,         // Host CPU % (0-100%) + Process Core % (100% = 1 full core)
    MemoryRssVsHeap,        // Actual Linux Process RSS (MiB) vs Configured -Xmx reference line
    Tps,                    // Real measured TPS (0-20), honestly Unavailable when unmeasured
    Mspt                    // Real measured MSPT (ms/tick), honestly Unavailable when unmeasured
};

// Lightweight native QPainter real-time server metrics graph widget (Stage 4.2A, §8).
// Uses bounded ring buffers from ServerMetricsService, never fabricates data,
// and skips repaints whenever hidden or when the launcher UI is suspended in tray.
class ServerResourceGraphWidget : public QWidget {
    Q_OBJECT
public:
    explicit ServerResourceGraphWidget(AppState* state,
                                       MetricChartKind kind = MetricChartKind::CombinedAllServers,
                                       QWidget* parent = nullptr);

    void setServerId(const QString& serverId);
    QString serverId() const { return m_serverId; }

    void setChartKind(MetricChartKind kind);
    MetricChartKind chartKind() const { return m_kind; }

    void setHistoryRange(MetricsHistoryRange range);
    MetricsHistoryRange historyRange() const { return m_range; }

    // Diagnostic counter verifying zero unnecessary repaints while hidden (§30).
    quint64 paintEventCount() const { return m_paintCount; }
    void resetPaintEventCount() { m_paintCount = 0; }

protected:
    void paintEvent(QPaintEvent* event) override;
    QSize sizeHint() const override { return {260, 144}; }
    QSize minimumSizeHint() const override { return {200, 128}; }

private:
    void onMetricsTick(const QString& serverId);

    AppState* m_state = nullptr;
    MetricChartKind m_kind = MetricChartKind::CombinedAllServers;
    QString m_serverId;
    MetricsHistoryRange m_range = MetricsHistoryRange::Last5Min;
    quint64 m_paintCount = 0;
};

} // namespace hiko
