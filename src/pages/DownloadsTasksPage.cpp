#include "DownloadsTasksPage.h"
#include "../widgets/Badge.h"
#include "../widgets/EmptyErrorLoading.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>

namespace hiko {

DownloadsTasksPage::DownloadsTasksPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(20, 18, 20, 16);
    lay->setSpacing(12);

    auto* top = new QHBoxLayout();
    top->setSpacing(8);
    m_stateFilter = new QComboBox(this);
    m_stateFilter->addItems({"All Tasks", "Active & Pending", "Paused", "Completed", "Failed"});

    auto* addDemoBtn = new QPushButton("+ Queue Mock Download", this);
    auto* clearBtn = new QPushButton("Clear Completed Tasks", this);

    top->addWidget(m_stateFilter);
    top->addStretch();
    top->addWidget(addDemoBtn);
    top->addWidget(clearBtn);
    lay->addLayout(top);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto* container = new QWidget(scroll);
    m_cardsLay = new QVBoxLayout(container);
    m_cardsLay->setContentsMargins(0, 0, 4, 0);
    m_cardsLay->setSpacing(9);
    m_cardsLay->setAlignment(Qt::AlignTop);
    scroll->setWidget(container);
    lay->addWidget(scroll, 1);

    connect(m_stateFilter, &QComboBox::currentIndexChanged, this, &DownloadsTasksPage::rebuildTasks);
    connect(clearBtn, &QPushButton::clicked, m_state, &AppState::clearCompletedTasks);
    connect(addDemoBtn, &QPushButton::clicked, this, [this]() {
        m_state->addTask({QString("t-sim-%1").arg(m_state->tasks().size() + 1),
                          "Download Fabric Loader 0.16.10 Assets (Mock)",
                          "Sakura Survival 1.21.4", "Download",
                          TaskState::Active, 42, "11.3 MB/s", "8.4 MB", "20.0 MB", "00:02", ""});
    });

    connect(m_state, &AppState::tasksChanged, this, &DownloadsTasksPage::rebuildTasks);
    rebuildTasks();
}

void DownloadsTasksPage::rebuildTasks() {
    while (QLayoutItem* it = m_cardsLay->takeAt(0)) {
        if (QWidget* w = it->widget()) w->deleteLater();
        delete it;
    }

    const int f = m_stateFilter->currentIndex();
    int shown = 0;
    for (const auto& t : m_state->tasks()) {
        if (f == 1 && t.state != TaskState::Active && t.state != TaskState::Pending) continue;
        if (f == 2 && t.state != TaskState::Paused) continue;
        if (f == 3 && t.state != TaskState::Completed) continue;
        if (f == 4 && t.state != TaskState::Failed) continue;

        auto* card = new QFrame(this);
        card->setObjectName("Card");
        auto* vl = new QVBoxLayout(card);
        vl->setContentsMargins(14, 10, 14, 10);
        vl->setSpacing(6);

        auto* row1 = new QHBoxLayout();
        auto* title = new QLabel(t.title, card);
        title->setStyleSheet("font-weight: 600;");
        BadgeTone tone = BadgeTone::Neutral;
        if (t.state == TaskState::Active || t.state == TaskState::Completed) tone = BadgeTone::Green;
        else if (t.state == TaskState::Failed) tone = BadgeTone::Error;
        else if (t.state == TaskState::Paused) tone = BadgeTone::Warning;
        else if (t.state == TaskState::Pending) tone = BadgeTone::Info;

        row1->addWidget(title);
        row1->addWidget(new Badge(t.category, BadgeTone::Pink, card));
        row1->addWidget(new Badge(taskStateName(t.state), tone, card));
        row1->addStretch();

        const QString tid = t.id;
        if (t.state == TaskState::Active || t.state == TaskState::Paused || t.state == TaskState::Pending) {
            auto* prBtn = new QPushButton(t.state == TaskState::Active ? "Pause" : "Resume", card);
            auto* cBtn = new QPushButton("Cancel", card);
            connect(prBtn, &QPushButton::clicked, this, [this, tid]() { m_state->pauseOrResumeTask(tid); });
            connect(cBtn, &QPushButton::clicked, this, [this, tid]() { m_state->cancelTask(tid); });
            row1->addWidget(prBtn);
            row1->addWidget(cBtn);
        } else if (t.state == TaskState::Failed) {
            auto* retryBtn = new QPushButton("Retry", card);
            retryBtn->setObjectName("PrimaryBtn");
            auto* errBtn = new QPushButton("Error Details", card);
            errBtn->setObjectName("DangerBtn");
            const QString errTxt = t.errorDetails;
            connect(retryBtn, &QPushButton::clicked, this, [this, tid]() { m_state->retryTask(tid); });
            connect(errBtn, &QPushButton::clicked, this, [this, t, errTxt]() {
                QMessageBox::warning(this, "Task Error Details — " + t.title, errTxt);
            });
            row1->addWidget(retryBtn);
            row1->addWidget(errBtn);
        }
        vl->addLayout(row1);

        auto* bar = new QProgressBar(card);
        bar->setRange(0, 100);
        bar->setValue(t.progress);
        vl->addWidget(bar);

        auto* meta = new QLabel(
            QString("Target: %1  •  Downloaded: %2 / %3  •  Speed: %4  •  ETA: %5")
                .arg(t.targetName, t.downloadedText, t.totalText, t.speedText, t.etaText),
            card);
        meta->setObjectName("MutedText");
        vl->addWidget(meta);

        m_cardsLay->addWidget(card);
        ++shown;
    }

    if (shown == 0) {
        m_cardsLay->addWidget(new StatePlaceholderWidget(
            StatePlaceholderWidget::Kind::Empty,
            "No Tasks in This View",
            "Completed, queued, and active download or installation tasks will appear here.",
            "", this));
    }
}

} // namespace hiko
