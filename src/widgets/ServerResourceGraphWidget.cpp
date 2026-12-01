#include "ServerResourceGraphWidget.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>

namespace hiko {

ServerResourceGraphWidget::ServerResourceGraphWidget(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    setMinimumHeight(112);
    setMaximumHeight(136);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    connect(m_state, &AppState::serverMetricsUpdated, this, QOverload<>::of(&QWidget::update));
    connect(m_state, &AppState::serversChanged, this, QOverload<>::of(&QWidget::update));
    connect(m_state, &AppState::settingsChanged, this, QOverload<>::of(&QWidget::update));
}

void ServerResourceGraphWidget::paintEvent(QPaintEvent*) {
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

    const QRectF outer(0.5, 0.5, width() - 1.0, height() - 1.0);
    p.setBrush(bg);
    p.setPen(QPen(border, 1.0));
    p.drawRoundedRect(outer, 9.0, 9.0);

    const int running = m_state ? m_state->runningServerCount() : 0;
    const double cpuPct = m_state ? m_state->totalRunningServerCpuPercent() : 0.0;
    const int ramUsed = m_state ? m_state->totalRunningServerRamUsedMb() : 0;
    const int ramAlloc = m_state ? m_state->totalAllocatedRunningServerRamMb() : 0;

    // Header strip: Title + Live Minecraft Server stats
    const int padX = 12;
    const int hdrY = 8;
    QFont titleFont = font();
    titleFont.setBold(true);
    titleFont.setPixelSize(12);
    p.setFont(titleFont);
    p.setPen(txtPrimary);
    p.drawText(QRect(padX, hdrY, 210, 18), Qt::AlignVCenter | Qt::AlignLeft,
               QString("Minecraft Servers Usage (%1 running)").arg(running));

    QFont statFont = font();
    statFont.setPixelSize(11);
    statFont.setBold(true);
    p.setFont(statFont);

    const QString ramStr = (ramAlloc > 0)
                               ? QString("RAM %1 / %2 MB").arg(ramUsed).arg(ramAlloc)
                               : QString("RAM 0 MB");
    const QString cpuStr = QString("CPU %1%").arg(cpuPct, 0, 'f', 1);

    const QFontMetrics fm(statFont);
    const int ramW = fm.horizontalAdvance(ramStr) + 16;
    const int cpuW = fm.horizontalAdvance(cpuStr) + 16;

    int rx = width() - padX - ramW;
    p.setPen(Qt::NoPen);
    p.setBrush(pink);
    p.drawEllipse(rx, hdrY + 5, 8, 8);
    p.setPen(txtPrimary);
    p.drawText(QRect(rx + 12, hdrY, ramW - 10, 18), Qt::AlignVCenter | Qt::AlignLeft, ramStr);

    int cx = rx - cpuW - 10;
    p.setPen(Qt::NoPen);
    p.setBrush(green);
    p.drawEllipse(cx, hdrY + 5, 8, 8);
    p.setPen(txtPrimary);
    p.drawText(QRect(cx + 12, hdrY, cpuW - 10, 18), Qt::AlignVCenter | Qt::AlignLeft, cpuStr);

    // Plot box
    const QRectF plot(padX, 32, width() - padX * 2, height() - 42);
    p.setBrush(plotBg);
    p.setPen(QPen(border, 1.0));
    p.drawRoundedRect(plot, 6.0, 6.0);

    // Grid lines (25%, 50%, 75%)
    p.setPen(QPen(gridCol, 1.0, Qt::DashLine));
    for (int g = 1; g <= 3; ++g) {
        const qreal gy = plot.top() + (plot.height() * g / 4.0);
        p.drawLine(QPointF(plot.left() + 1, gy), QPointF(plot.right() - 1, gy));
    }

    // Y-axis reference labels
    QFont axisFont = font();
    axisFont.setPixelSize(9);
    p.setFont(axisFont);
    p.setPen(txtMuted);
    p.drawText(QRectF(plot.left() + 5, plot.top() + 2, 40, 12), Qt::AlignLeft | Qt::AlignTop, "100%");
    p.drawText(QRectF(plot.left() + 5, plot.bottom() - 13, 40, 12), Qt::AlignLeft | Qt::AlignBottom, "0%");

    if (!m_state || m_state->serverResourceHistory().size() < 2) return;
    const auto& hist = m_state->serverResourceHistory();
    const int n = hist.size();
    const int ramScaleMax = qMax(4096, m_state->systemInfo().totalRamMb / 2);

    QPainterPath cpuPath, cpuFill;
    QPainterPath ramPath, ramFill;

    for (int i = 0; i < n; ++i) {
        const qreal tx = plot.left() + 2.0 + (plot.width() - 4.0) * (static_cast<qreal>(i) / (n - 1));
        const qreal cpuNorm = qBound(0.0, hist[i].cpuPercent / 100.0, 1.0);
        const qreal ramNorm = qBound(0.0, static_cast<qreal>(hist[i].ramUsedMb) / ramScaleMax, 1.0);

        const qreal cy = plot.bottom() - 2.0 - cpuNorm * (plot.height() - 6.0);
        const qreal ry = plot.bottom() - 2.0 - ramNorm * (plot.height() - 6.0);

        if (i == 0) {
            cpuPath.moveTo(tx, cy);
            cpuFill.moveTo(tx, plot.bottom() - 1.0);
            cpuFill.lineTo(tx, cy);

            ramPath.moveTo(tx, ry);
            ramFill.moveTo(tx, plot.bottom() - 1.0);
            ramFill.lineTo(tx, ry);
        } else {
            cpuPath.lineTo(tx, cy);
            cpuFill.lineTo(tx, cy);

            ramPath.lineTo(tx, ry);
            ramFill.lineTo(tx, ry);
        }
        if (i == n - 1) {
            cpuFill.lineTo(tx, plot.bottom() - 1.0);
            cpuFill.closeSubpath();

            ramFill.lineTo(tx, plot.bottom() - 1.0);
            ramFill.closeSubpath();
        }
    }

    p.save();
    QPainterPath plotClip;
    plotClip.addRoundedRect(plot.adjusted(1, 1, -1, -1), 5.0, 5.0);
    p.setClipPath(plotClip);

    // RAM area + line (pink)
    QLinearGradient ramGrad(0, plot.top(), 0, plot.bottom());
    QColor pTop = pink; pTop.setAlpha(dark ? 64 : 50);
    QColor pBot = pink; pBot.setAlpha(6);
    ramGrad.setColorAt(0.0, pTop);
    ramGrad.setColorAt(1.0, pBot);
    p.setPen(Qt::NoPen);
    p.setBrush(ramGrad);
    p.drawPath(ramFill);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(pink, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(ramPath);

    // CPU area + line (green)
    QLinearGradient cpuGrad(0, plot.top(), 0, plot.bottom());
    QColor gTop = green; gTop.setAlpha(dark ? 70 : 54);
    QColor gBot = green; gBot.setAlpha(6);
    cpuGrad.setColorAt(0.0, gTop);
    cpuGrad.setColorAt(1.0, gBot);
    p.setPen(Qt::NoPen);
    p.setBrush(cpuGrad);
    p.drawPath(cpuFill);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(green, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(cpuPath);

    p.restore();

    if (running == 0) {
        p.setPen(txtMuted);
        p.setFont(axisFont);
        p.drawText(plot, Qt::AlignCenter, "No Minecraft servers currently running — server usage is 0%");
    }
}

} // namespace hiko
