#include "ServerResourceGraphWidget.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <algorithm>
#include <cmath>

namespace hiko {

ServerResourceGraphWidget::ServerResourceGraphWidget(AppState* state,
                                                     MetricChartKind kind,
                                                     QWidget* parent)
    : QWidget(parent), m_state(state), m_kind(kind) {
    setMinimumHeight(kind == MetricChartKind::CombinedAllServers ? 112 : 136);
    setMaximumHeight(kind == MetricChartKind::CombinedAllServers ? 136 : 184);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    if (m_state) {
        connect(&m_state->serverMetricsService(), &ServerMetricsService::serverMetricsUpdated,
                this, [this](const QString& sid, const ServerMetricsSnapshot&) { onMetricsTick(sid); });
        connect(m_state, &AppState::serversChanged, this, [this]() {
            if (isVisible() && !m_state->isUiSuspendedForTray()) update();
        });
        connect(m_state, &AppState::settingsChanged, this, [this]() {
            if (isVisible()) update();
        });
    }
}

void ServerResourceGraphWidget::setServerId(const QString& serverId) {
    if (m_serverId == serverId) return;
    m_serverId = serverId;
    if (isVisible()) update();
}

void ServerResourceGraphWidget::setChartKind(MetricChartKind kind) {
    if (m_kind == kind) return;
    m_kind = kind;
    if (isVisible()) update();
}

void ServerResourceGraphWidget::setHistoryRange(MetricsHistoryRange range) {
    if (m_range == range) return;
    m_range = range;
    if (isVisible()) update();
}

void ServerResourceGraphWidget::onMetricsTick(const QString& serverId) {
    // Avoid unnecessary repainting when widget or GUI is hidden (§8, §27, §30)
    if (!isVisible() || (m_state && m_state->isUiSuspendedForTray())) return;
    if (m_kind != MetricChartKind::CombinedAllServers && !m_serverId.isEmpty() && serverId != m_serverId) return;
    update();
}

void ServerResourceGraphWidget::paintEvent(QPaintEvent*) {
    ++m_paintCount;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const bool dark = palette().color(QPalette::Window).lightness() < 128;
    const QColor bg = dark ? QColor("#25292E") : QColor("#FFFFFF");
    const QColor plotBg = dark ? QColor("#1A1D21") : QColor("#F3F6F9");
    const QColor border = dark ? QColor("#343A40") : QColor("#D5DCE3");
    const QColor gridCol = dark ? QColor(255, 255, 255, 18) : QColor(0, 0, 0, 16);
    const QColor txtPrimary = dark ? QColor("#F0F2F4") : QColor("#1B1F24");
    const QColor txtMuted = dark ? QColor("#9AA2AB") : QColor("#5B6570");
    const QColor green = dark ? QColor("#72D6A0") : QColor("#2EA36B");
    const QColor pink = dark ? QColor("#E99ABB") : QColor("#C85A89");
    const QColor amber = dark ? QColor("#F59E0B") : QColor("#D97706");
    const QColor blue = dark ? QColor("#7EB6E8") : QColor("#2563EB");

    const QRectF outer(0.5, 0.5, width() - 1.0, height() - 1.0);
    p.setBrush(bg);
    p.setPen(QPen(border, 1.0));
    p.drawRoundedRect(outer, 9.0, 9.0);

    const int padX = 12;
    const int hdrY = 7;

    QFont titleFont = font();
    titleFont.setBold(true);
    titleFont.setPixelSize(12);
    QFont statFont = font();
    statFont.setBold(true);
    statFont.setPixelSize(11);
    QFont axisFont = font();
    axisFont.setPixelSize(9);

    auto drawSeries = [&](const QRectF& plot,
                          const QVector<QPointF>& pts,
                          const QColor& stroke,
                          bool fillArea,
                          qreal penWidth = 2.0) {
        if (pts.isEmpty()) return;
        QPainterPath linePath, fillPath;
        if (pts.size() == 1) {
            p.setPen(Qt::NoPen);
            p.setBrush(stroke);
            p.drawEllipse(pts.first(), 3.0, 3.0);
            return;
        }
        linePath.moveTo(pts.first());
        fillPath.moveTo(pts.first().x(), plot.bottom() - 1.0);
        fillPath.lineTo(pts.first());
        for (int i = 1; i < pts.size(); ++i) {
            linePath.lineTo(pts[i]);
            fillPath.lineTo(pts[i]);
        }
        fillPath.lineTo(pts.last().x(), plot.bottom() - 1.0);
        fillPath.closeSubpath();

        p.save();
        QPainterPath clip;
        clip.addRoundedRect(plot.adjusted(1, 1, -1, -1), 5.0, 5.0);
        p.setClipPath(clip);
        if (fillArea) {
            QLinearGradient grad(0, plot.top(), 0, plot.bottom());
            QColor topC = stroke; topC.setAlpha(dark ? 66 : 48);
            QColor botC = stroke; botC.setAlpha(6);
            grad.setColorAt(0.0, topC);
            grad.setColorAt(1.0, botC);
            p.setPen(Qt::NoPen);
            p.setBrush(grad);
            p.drawPath(fillPath);
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(stroke, penWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(linePath);
        p.restore();
    };

    const QRectF plot(padX, 30, width() - padX * 2, height() - 40);
    auto drawPlotFrame = [&](const QString& topAxis, const QString& bottomAxis) {
        p.setBrush(plotBg);
        p.setPen(QPen(border, 1.0));
        p.drawRoundedRect(plot, 6.0, 6.0);
        p.setPen(QPen(gridCol, 1.0, Qt::DashLine));
        for (int g = 1; g <= 3; ++g) {
            const qreal gy = plot.top() + (plot.height() * g / 4.0);
            p.drawLine(QPointF(plot.left() + 1, gy), QPointF(plot.right() - 1, gy));
        }
        p.setFont(axisFont);
        p.setPen(txtMuted);
        p.drawText(QRectF(plot.left() + 5, plot.top() + 2, 90, 12), Qt::AlignLeft | Qt::AlignTop, topAxis);
        p.drawText(QRectF(plot.left() + 5, plot.bottom() - 13, 90, 12), Qt::AlignLeft | Qt::AlignBottom, bottomAxis);
        p.drawText(QRectF(plot.right() - 62, plot.bottom() - 13, 57, 12), Qt::AlignRight | Qt::AlignBottom,
                   metricsHistoryRangeLabel(m_range));
    };

    // ================= LEGACY AGGREGATE VIEW =================
    if (m_kind == MetricChartKind::CombinedAllServers) {
        const int running = m_state ? m_state->runningServerCount() : 0;
        const double cpuPct = m_state ? m_state->totalRunningServerCpuPercent() : 0.0;
        const int ramUsed = m_state ? m_state->totalRunningServerRamUsedMb() : 0;
        const int ramAlloc = m_state ? m_state->totalAllocatedRunningServerRamMb() : 0;

        p.setFont(titleFont);
        p.setPen(txtPrimary);
        p.drawText(QRect(padX, hdrY, 220, 18), Qt::AlignVCenter | Qt::AlignLeft,
                   QString("Dedicated Servers (%1 running)").arg(running));

        p.setFont(statFont);
        const QString statRight = QString("Host CPU %1%  •  RSS %2 MiB%3")
                                      .arg(cpuPct, 0, 'f', 1).arg(ramUsed)
                                      .arg(ramAlloc > 0 ? QString(" (Xmx %1 MiB)").arg(ramAlloc) : QString());
        p.setPen(txtMuted);
        p.drawText(QRect(padX + 180, hdrY, width() - padX * 2 - 180, 18), Qt::AlignVCenter | Qt::AlignRight, statRight);

        drawPlotFrame("100%", "0%");
        if (!m_state || running == 0 || m_state->serverResourceHistory().isEmpty()) {
            p.setPen(txtMuted);
            p.setFont(axisFont);
            p.drawText(plot, Qt::AlignCenter, "No dedicated servers currently running");
            return;
        }
        const auto& hist = m_state->serverResourceHistory();
        const int n = hist.size();
        const int ramScaleMax = qMax(2048, m_state->systemInfo().totalRamMb / 2);
        QVector<QPointF> cpuPts, ramPts;
        for (int i = 0; i < n; ++i) {
            const qreal tx = plot.left() + 3.0 + (plot.width() - 6.0) * (n > 1 ? (static_cast<qreal>(i) / (n - 1)) : 1.0);
            const qreal cy = plot.bottom() - 3.0 - qBound(0.0, hist[i].cpuPercent / 100.0, 1.0) * (plot.height() - 8.0);
            const qreal ry = plot.bottom() - 3.0 - qBound(0.0, static_cast<qreal>(hist[i].ramUsedMb) / ramScaleMax, 1.0) * (plot.height() - 8.0);
            cpuPts.push_back({tx, cy});
            ramPts.push_back({tx, ry});
        }
        drawSeries(plot, ramPts, pink, true);
        drawSeries(plot, cpuPts, green, true);
        return;
    }

    // ================= PER-SERVER REAL METRICS CHARTS (§8) =================
    const ServerMetricsSnapshot snap = (m_state && !m_serverId.isEmpty())
                                           ? m_state->serverMetricsService().snapshotForServer(m_serverId)
                                           : ServerMetricsSnapshot{};
    const QVector<ServerMetricPoint> hist = (m_state && !m_serverId.isEmpty())
                                                ? m_state->serverMetricsService().historyForServer(m_serverId, m_range)
                                                : QVector<ServerMetricPoint>{};
    const bool serverActive = (snap.state == DedicatedServerState::Starting
                               || snap.state == DedicatedServerState::Running
                               || snap.state == DedicatedServerState::Stopping);

    if (m_kind == MetricChartKind::CpuCoreAndHost) {
        p.setFont(titleFont);
        p.setPen(txtPrimary);
        p.drawText(QRect(padX, hdrY, 175, 18), Qt::AlignVCenter | Qt::AlignLeft, "CPU Usage");

        p.setFont(statFont);
        const QString statStr = snap.hasCpuMetrics
                                    ? QString("Host %1%  •  Core %2% / %3%")
                                          .arg(snap.hostCpuPercent, 0, 'f', 1)
                                          .arg(snap.processCpuCorePercent, 0, 'f', 1)
                                          .arg(qMax(1, snap.hostCpuCores) * 100)
                                    : (serverActive ? QStringLiteral("Sampling...") : QStringLiteral("Stopped"));
        p.setPen(snap.hasCpuMetrics ? green : txtMuted);
        p.drawText(QRect(padX + 95, hdrY, width() - padX * 2 - 95, 18), Qt::AlignVCenter | Qt::AlignRight, statStr);

        drawPlotFrame("100% host", "0%");
        if (hist.isEmpty()) {
            p.setPen(txtMuted);
            p.setFont(axisFont);
            p.drawText(plot, Qt::AlignCenter,
                       serverActive ? "Collecting Linux /proc CPU samples..." : "Server stopped — no active CPU load");
            return;
        }
        const int n = hist.size();
        const double maxCoreScale = static_cast<double>(qMax(1, snap.hostCpuCores)) * 100.0;
        QVector<QPointF> hostPts, corePts;
        hostPts.reserve(n);
        corePts.reserve(n);
        for (int i = 0; i < n; ++i) {
            const qreal tx = plot.left() + 3.0 + (plot.width() - 6.0) * (n > 1 ? (static_cast<qreal>(i) / (n - 1)) : 1.0);
            const qreal hy = plot.bottom() - 3.0 - qBound(0.0, hist[i].hostCpuPercent / 100.0, 1.0) * (plot.height() - 8.0);
            const qreal cy = plot.bottom() - 3.0 - qBound(0.0, hist[i].processCpuCorePercent / maxCoreScale, 1.0) * (plot.height() - 8.0);
            hostPts.push_back({tx, hy});
            corePts.push_back({tx, cy});
        }
        drawSeries(plot, hostPts, green, true, 2.0);
        drawSeries(plot, corePts, blue, false, 1.4);
        return;
    }

    if (m_kind == MetricChartKind::MemoryRssVsHeap) {
        p.setFont(titleFont);
        p.setPen(txtPrimary);
        p.drawText(QRect(padX, hdrY, 175, 18), Qt::AlignVCenter | Qt::AlignLeft, "Process RSS Memory");

        p.setFont(statFont);
        const QString statStr = snap.hasRssMetrics
                                    ? QString("RSS %1 MiB  •  Xmx %2 MiB")
                                          .arg(snap.rssMb, 0, 'f', 0)
                                          .arg(snap.configuredMaxHeapMb)
                                    : QString("Xmx %1 MiB (Stopped)").arg(snap.configuredMaxHeapMb);
        p.setPen(snap.hasRssMetrics ? pink : txtMuted);
        p.drawText(QRect(padX + 135, hdrY, width() - padX * 2 - 135, 18), Qt::AlignVCenter | Qt::AlignRight, statStr);

        double maxRssSeen = static_cast<double>(qMax(512, snap.configuredMaxHeapMb));
        for (const auto& pt : hist) maxRssSeen = std::max(maxRssSeen, pt.rssMb);
        const double scaleMaxMb = std::ceil(maxRssSeen * 1.15 / 256.0) * 256.0;

        drawPlotFrame(QString("%1 MiB").arg(static_cast<int>(scaleMaxMb)), "0 MiB");
        // Dashed reference line for configured -Xmx (explicitly distinguished from RSS!)
        if (snap.configuredMaxHeapMb > 0 && scaleMaxMb > 0.0) {
            const qreal xmxY = plot.bottom() - 3.0
                               - qBound(0.0, static_cast<double>(snap.configuredMaxHeapMb) / scaleMaxMb, 1.0)
                                     * (plot.height() - 8.0);
            p.setPen(QPen(amber, 1.2, Qt::DashLine));
            p.drawLine(QPointF(plot.left() + 2, xmxY), QPointF(plot.right() - 2, xmxY));
            p.setFont(axisFont);
            p.setPen(amber);
            p.drawText(QRectF(plot.right() - 120, xmxY - 12, 114, 12), Qt::AlignRight | Qt::AlignBottom,
                       QString("-Xmx %1 MiB").arg(snap.configuredMaxHeapMb));
        }

        if (hist.isEmpty()) {
            p.setPen(txtMuted);
            p.setFont(axisFont);
            p.drawText(plot, Qt::AlignCenter,
                       serverActive ? "Collecting /proc VmRSS samples..." : "Server stopped — Process RSS is 0 MiB");
            return;
        }
        const int n = hist.size();
        QVector<QPointF> rssPts;
        rssPts.reserve(n);
        for (int i = 0; i < n; ++i) {
            const qreal tx = plot.left() + 3.0 + (plot.width() - 6.0) * (n > 1 ? (static_cast<qreal>(i) / (n - 1)) : 1.0);
            const qreal ry = plot.bottom() - 3.0 - qBound(0.0, hist[i].rssMb / scaleMaxMb, 1.0) * (plot.height() - 8.0);
            rssPts.push_back({tx, ry});
        }
        drawSeries(plot, rssPts, pink, true, 2.0);
        return;
    }

    if (m_kind == MetricChartKind::Tps) {
        p.setFont(titleFont);
        p.setPen(txtPrimary);
        p.drawText(QRect(padX, hdrY, 160, 18), Qt::AlignVCenter | Qt::AlignLeft, "Server TPS");

        p.setFont(statFont);
        const QString statStr = snap.hasTps
                                    ? QString("%1 TPS (%2)").arg(snap.tps, 0, 'f', 1).arg(snap.tpsSource)
                                    : QStringLiteral("Unavailable");
        p.setPen(snap.hasTps ? (snap.tps < 18.0 ? amber : green) : txtMuted);
        p.drawText(QRect(padX + 100, hdrY, width() - padX * 2 - 100, 18), Qt::AlignVCenter | Qt::AlignRight, statStr);

        drawPlotFrame("20 TPS", "0 TPS");
        QVector<QPointF> pts;
        const int n = hist.size();
        for (int i = 0; i < n; ++i) {
            if (!hist[i].hasTps) continue;
            const qreal tx = plot.left() + 3.0 + (plot.width() - 6.0) * (n > 1 ? (static_cast<qreal>(i) / (n - 1)) : 1.0);
            const qreal ty = plot.bottom() - 3.0 - qBound(0.0, hist[i].tps / 20.0, 1.0) * (plot.height() - 8.0);
            pts.push_back({tx, ty});
        }
        if (pts.isEmpty()) {
            p.setPen(txtMuted);
            p.setFont(axisFont);
            p.drawText(plot.adjusted(8, 0, -8, 0), Qt::AlignCenter | Qt::TextWordWrap,
                       serverActive ? "TPS Unavailable — click 'Sample TPS/MSPT (/tick query)' on Minecraft 1.20.3+"
                                    : "Server stopped — TPS unavailable");
            return;
        }
        drawSeries(plot, pts, green, true, 2.0);
        return;
    }

    // MSPT Chart
    p.setFont(titleFont);
    p.setPen(txtPrimary);
    p.drawText(QRect(padX, hdrY, 160, 18), Qt::AlignVCenter | Qt::AlignLeft, "Tick Time (MSPT)");

    p.setFont(statFont);
    const QString statStr = snap.hasMspt
                                ? QString("%1 ms/tick").arg(snap.mspt, 0, 'f', 1)
                                : QStringLiteral("Unavailable");
    p.setPen(snap.hasMspt ? (snap.mspt > 45.0 ? amber : blue) : txtMuted);
    p.drawText(QRect(padX + 120, hdrY, width() - padX * 2 - 120, 18), Qt::AlignVCenter | Qt::AlignRight, statStr);

    double maxMspt = 60.0;
    for (const auto& pt : hist) {
        if (pt.hasMspt) maxMspt = std::max(maxMspt, pt.mspt * 1.15);
    }
    drawPlotFrame(QString("%1 ms").arg(static_cast<int>(std::ceil(maxMspt))), "0 ms");

    // 50 ms tick-budget reference line
    const qreal budgetY = plot.bottom() - 3.0 - qBound(0.0, 50.0 / maxMspt, 1.0) * (plot.height() - 8.0);
    p.setPen(QPen(amber, 1.2, Qt::DashLine));
    p.drawLine(QPointF(plot.left() + 2, budgetY), QPointF(plot.right() - 2, budgetY));

    QVector<QPointF> pts;
    const int n = hist.size();
    for (int i = 0; i < n; ++i) {
        if (!hist[i].hasMspt) continue;
        const qreal tx = plot.left() + 3.0 + (plot.width() - 6.0) * (n > 1 ? (static_cast<qreal>(i) / (n - 1)) : 1.0);
        const qreal my = plot.bottom() - 3.0 - qBound(0.0, hist[i].mspt / maxMspt, 1.0) * (plot.height() - 8.0);
        pts.push_back({tx, my});
    }
    if (pts.isEmpty()) {
        p.setPen(txtMuted);
        p.setFont(axisFont);
        p.drawText(plot.adjusted(8, 0, -8, 0), Qt::AlignCenter | Qt::TextWordWrap,
                   serverActive ? "MSPT Unavailable — click 'Sample TPS/MSPT (/tick query)' on Minecraft 1.20.3+"
                                : "Server stopped — MSPT unavailable");
        return;
    }
    drawSeries(plot, pts, blue, true, 2.0);
}

} // namespace hiko
