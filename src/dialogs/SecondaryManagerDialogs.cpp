#include "SecondaryManagerDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/EmptyErrorLoading.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>

namespace hiko {

DownloadsManagerDialog::DownloadsManagerDialog(AppState* state, QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Downloads & Tasks — hikoLauncher");
    resize(760, 500);

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(16, 16, 16, 16);
    lay->setSpacing(10);

    auto* top = new QHBoxLayout();
    top->setSpacing(8);
    m_stateFilter = new QComboBox(this);
    m_stateFilter->addItems({"All Tasks", "Active & Queued", "Completed", "Failed", "Cancelled"});

    m_summaryLbl = new QLabel(this);
    m_summaryLbl->setObjectName("MutedText");

    m_clearBtn = new QPushButton("Clear Completed", this);
    m_clearBtn->setToolTip("Removes finished task entries from this list. Never deletes downloaded or installed files.");

    top->addWidget(m_stateFilter);
    top->addSpacing(8);
    top->addWidget(m_summaryLbl, 1);
    top->addWidget(m_clearBtn);
    lay->addLayout(top);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto* container = new QWidget(scroll);
    m_cardsLay = new QVBoxLayout(container);
    m_cardsLay->setContentsMargins(0, 0, 4, 0);
    m_cardsLay->setSpacing(8);
    m_cardsLay->setAlignment(Qt::AlignTop);
    scroll->setWidget(container);
    lay->addWidget(scroll, 1);

    auto* footer = new QHBoxLayout();
    auto* note = new QLabel(
        "Active operations continue running in the background if you close this window or hide to the system tray.",
        this);
    note->setObjectName("MutedText");
    note->setWordWrap(true);
    auto* closeBtn = new QPushButton("Close", this);
    footer->addWidget(note, 1);
    footer->addWidget(closeBtn);
    lay->addLayout(footer);

    connect(m_stateFilter, &QComboBox::currentIndexChanged, this, &DownloadsManagerDialog::rebuildTasks);
    connect(m_clearBtn, &QPushButton::clicked, m_state, &AppState::clearCompletedTasks);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);
    connect(m_state, &AppState::tasksChanged, this, &DownloadsManagerDialog::rebuildTasks);
    rebuildTasks();
}

void DownloadsManagerDialog::rebuildTasks() {
    while (QLayoutItem* it = m_cardsLay->takeAt(0)) {
        if (QWidget* w = it->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
        }
        delete it;
    }

    const auto& tm = m_state->taskManager();
    const int activeCnt = tm.activeTaskCount();
    const int finishedCnt = tm.finishedTaskCount();
    m_clearBtn->setEnabled(finishedCnt > 0);
    if (activeCnt > 0) {
        m_summaryLbl->setText(QString("%1 active  •  %2 finished").arg(activeCnt).arg(finishedCnt));
    } else if (finishedCnt > 0) {
        m_summaryLbl->setText(QString("No active tasks  •  %1 finished").arg(finishedCnt));
    } else {
        m_summaryLbl->setText("No active tasks");
    }

    const int f = m_stateFilter->currentIndex();
    int shown = 0;
    for (const auto& t : tm.tasks()) {
        if (f == 1 && !t.isActive()) continue;
        if (f == 2 && t.state != AppTaskState::Completed) continue;
        if (f == 3 && t.state != AppTaskState::Failed) continue;
        if (f == 4 && t.state != AppTaskState::Cancelled) continue;

        auto* card = new QFrame(this);
        card->setObjectName("Card");
        auto* vl = new QVBoxLayout(card);
        vl->setContentsMargins(12, 10, 12, 10);
        vl->setSpacing(6);

        auto* row1 = new QHBoxLayout();
        row1->setSpacing(6);
        auto* title = new QLabel(t.title, card);
        title->setStyleSheet("font-weight: 600;");
        title->setWordWrap(true);

        BadgeTone tone = BadgeTone::Neutral;
        if (t.state == AppTaskState::Running || t.state == AppTaskState::Completed) tone = BadgeTone::Green;
        else if (t.state == AppTaskState::Failed) tone = BadgeTone::Error;
        else if (t.state == AppTaskState::Cancelled) tone = BadgeTone::Warning;
        else if (t.state == AppTaskState::Queued) tone = BadgeTone::Info;

        row1->addWidget(title, 1);
        row1->addWidget(new Badge(appTaskTypeName(t.type), BadgeTone::Pink, card));
        row1->addWidget(new Badge(appTaskStateName(t.state), tone, card));

        const QString tid = t.id;
        if (t.isActive() && t.canCancel) {
            auto* cBtn = new QPushButton("Cancel", card);
            cBtn->setObjectName("DangerBtn");
            connect(cBtn, &QPushButton::clicked, this, [this, tid]() {
                m_state->cancelTask(tid);
            });
            row1->addWidget(cBtn);
        } else if (t.state == AppTaskState::Failed || t.state == AppTaskState::Cancelled) {
            if (t.canRetry) {
                auto* retryBtn = new QPushButton("Retry", card);
                retryBtn->setObjectName("PrimaryBtn");
                connect(retryBtn, &QPushButton::clicked, this, [this, tid]() {
                    m_state->retryTask(tid);
                });
                row1->addWidget(retryBtn);
            }
            if (t.state == AppTaskState::Failed && !t.errorDetails.trimmed().isEmpty()) {
                auto* errBtn = new QPushButton("Details", card);
                errBtn->setObjectName("DangerBtn");
                const QString errTitle = t.title;
                const QString errTxt = t.errorDetails;
                connect(errBtn, &QPushButton::clicked, this, [this, errTitle, errTxt]() {
                    QMessageBox::warning(this, "Task Error — " + errTitle, errTxt);
                });
                row1->addWidget(errBtn);
            }
        }
        vl->addLayout(row1);

        auto* bar = new QProgressBar(card);
        bar->setFixedHeight(10);
        bar->setTextVisible(false);
        if (t.state == AppTaskState::Completed) {
            bar->setRange(0, 100);
            bar->setValue(100);
        } else if (t.isActive() && t.progressPercent < 0) {
            // Honest indeterminate bar when total size / step count is genuinely unknown
            bar->setRange(0, 0);
        } else {
            bar->setRange(0, 100);
            bar->setValue(qBound(0, t.progressPercent, 100));
        }
        vl->addWidget(bar);

        QStringList metaParts;
        if (!t.targetName.trimmed().isEmpty()) {
            metaParts << QString("Target: %1").arg(t.targetName);
        }
        if (!t.phaseText.trimmed().isEmpty()) {
            metaParts << t.phaseText;
        }
        if (t.bytesReceived >= 0 && t.bytesTotal > 0) {
            metaParts << QString("%1 / %2")
                             .arg(TaskManager::formatBytes(t.bytesReceived),
                                  TaskManager::formatBytes(t.bytesTotal));
        } else if (t.bytesReceived > 0) {
            metaParts << TaskManager::formatBytes(t.bytesReceived);
        } else if (t.progressPercent >= 0 && t.isActive()) {
            metaParts << QString("%1%").arg(t.progressPercent);
        }
        if (t.isActive() && t.speedBytesPerSec > 1024.0) {
            metaParts << TaskManager::formatSpeed(t.speedBytesPerSec);
        }
        if (t.isActive() && t.etaSeconds >= 0) {
            metaParts << QString("ETA %1").arg(TaskManager::formatEta(t.etaSeconds));
        }

        auto* meta = new QLabel(metaParts.join("  •  "), card);
        meta->setObjectName("MutedText");
        meta->setWordWrap(true);
        vl->addWidget(meta);

        if (t.state == AppTaskState::Failed && !t.errorDetails.trimmed().isEmpty()) {
            auto* errLbl = new QLabel(t.errorDetails, card);
            errLbl->setStyleSheet("color: #f87171;");
            errLbl->setWordWrap(true);
            vl->addWidget(errLbl);
        }

        m_cardsLay->addWidget(card);
        ++shown;
    }

    if (shown == 0) {
        const QString title = (f == 0 || f == 1)
                                  ? QStringLiteral("No active tasks")
                                  : QStringLiteral("No tasks matching filter");
        const QString subtitle = (f == 0 || f == 1)
                                     ? QStringLiteral("Active downloads, installs, backups, and updates appear here while running.")
                                     : QStringLiteral("Switch the filter to view other task states.");
        auto* ph = new StatePlaceholderWidget(StatePlaceholderWidget::Kind::Empty, title, subtitle, "", this);
        ph->setMinimumHeight(170);
        m_cardsLay->addWidget(ph);
    }
}

} // namespace hiko
