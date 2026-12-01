#include "LocalServersPage.h"
#include "../core/DirectoryOpener.h"
#include "../dialogs/CreateServerWizard.h"
#include "../dialogs/ServerManagerDialog.h"
#include "../dialogs/SystemDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/EmptyErrorLoading.h"
#include "../widgets/IconFactory.h"

#include <QApplication>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QMenu>
#include <QMessageBox>
#include <QScrollArea>

namespace hiko {

static QString policyShortName(ResourcePolicy p) {
    switch (p) {
        case ResourcePolicy::Automatic: return "Auto Protection";
        case ResourcePolicy::MaxOneServer: return "Max 1 Server";
        case ResourcePolicy::MaxTwoServers: return "Max 2 Servers";
        case ResourcePolicy::Unlimited: return "Unlimited";
    }
    return "Auto Protection";
}

LocalServersPage::LocalServersPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(16, 14, 16, 12);
    lay->setSpacing(12);

    // ================= Top Area: Creation Controls + Server Resource Graph (§16) =================
    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(12);

    // Left Control Card
    auto* ctrlCard = new QFrame(this);
    ctrlCard->setObjectName("Card");
    ctrlCard->setFixedWidth(280);
    auto* cl = new QVBoxLayout(ctrlCard);
    cl->setContentsMargins(12, 10, 12, 10);
    cl->setSpacing(8);

    auto* cHdr = new QHBoxLayout();
    auto* cTitle = new QLabel("Local Servers", ctrlCard);
    cTitle->setObjectName("SectionTitle");
    m_policyBadge = new Badge("Auto Protection", BadgeTone::Green, ctrlCard);
    cHdr->addWidget(cTitle);
    cHdr->addStretch();
    cHdr->addWidget(m_policyBadge);
    cl->addLayout(cHdr);

    auto* btnRow1 = new QHBoxLayout();
    btnRow1->setSpacing(6);
    auto* createBtn = new QPushButton("+ Create Server", ctrlCard);
    createBtn->setObjectName("PrimaryBtn");
    auto* importBtn = new QPushButton("Import Server", ctrlCard);
    btnRow1->addWidget(createBtn, 1);
    btnRow1->addWidget(importBtn);
    cl->addLayout(btnRow1);

    auto* btnRow2 = new QHBoxLayout();
    btnRow2->setSpacing(6);
    auto* policyBtn = new QPushButton("Resource Limits", ctrlCard);
    m_stopAllBtn = new QPushButton("Stop All", ctrlCard);
    m_stopAllBtn->setObjectName("DangerBtn");
    btnRow2->addWidget(policyBtn, 1);
    btnRow2->addWidget(m_stopAllBtn);
    cl->addLayout(btnRow2);

    topRow->addWidget(ctrlCard);

    // Right Server-Only Resource Usage Graph (Green CPU + Pink RAM)
    m_graphWidget = new ServerResourceGraphWidget(m_state, this);
    topRow->addWidget(m_graphWidget, 1);

    lay->addLayout(topRow);

    // ================= Main Compact Server List (§16) =================
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto* container = new QWidget(scroll);
    m_listLay = new QVBoxLayout(container);
    m_listLay->setContentsMargins(0, 0, 4, 0);
    m_listLay->setSpacing(7);
    m_listLay->setAlignment(Qt::AlignTop);
    scroll->setWidget(container);
    lay->addWidget(scroll, 1);

    // Connections
    connect(createBtn, &QPushButton::clicked, this, [this]() {
        CreateServerWizard wiz(m_state, 0, "", this);
        wiz.exec();
    });
    connect(importBtn, &QPushButton::clicked, this, [this]() {
        CreateServerWizard wiz(m_state, 4, "", this);
        wiz.exec();
    });
    connect(policyBtn, &QPushButton::clicked, this, &LocalServersPage::openServerPolicySettingsRequested);
    connect(m_stopAllBtn, &QPushButton::clicked, m_state, &AppState::stopAllServersMock);

    connect(m_state, &AppState::serversChanged, this, &LocalServersPage::rebuildView);
    connect(m_state, &AppState::settingsChanged, this, &LocalServersPage::rebuildView);
    connect(m_state, &AppState::serverMetricsUpdated, this, &LocalServersPage::rebuildView);

    rebuildView();
}

void LocalServersPage::openServerManager(const QString& serverId, int initialTab) {
    ServerManagerDialog dlg(m_state, serverId, initialTab, this);
    dlg.exec();
}

void LocalServersPage::showServerContextMenu(const QString& serverId, const QPoint& globalPos) {
    const auto* srv = m_state->findServer(serverId);
    if (!srv) return;
    const LocalServer s = *srv;

    QMenu menu(this);
    menu.addAction("Console", [this, serverId]() { openServerManager(serverId, 1); });
    menu.addAction("Logs", [this, serverId]() { openServerManager(serverId, 9); });
    menu.addAction("Copy Address", [s]() {
        QApplication::clipboard()->setText(QString("%1:%2").arg(s.address).arg(s.port));
    });
    menu.addAction("Open Folder", [this]() {
        const auto res = DirectoryOpener::openDirectory(m_state->dataPaths().serversDir(), true);
        if (!res.ok) QMessageBox::warning(this, "Unable to Open Servers Folder", res.errorMessage);
    });
    menu.addSeparator();
    menu.addAction("Backup...", [this, s]() {
        CreateBackupDialog dlg(m_state, s.name, this);
        if (dlg.exec() == QDialog::Accepted) m_state->addBackup(dlg.createdBackup());
    });
    menu.addAction("Restore Backup...", [this]() {
        if (!m_state->backups().isEmpty()) {
            BackupRestoreDialog dlg(m_state->backups().first(), this);
            dlg.exec();
        }
    });
    menu.addAction("Duplicate", [this, serverId]() { m_state->duplicateServer(serverId); });
    menu.addSeparator();
    menu.addAction("Delete", [this, serverId, s]() {
        if (QMessageBox::warning(this, "Delete Server (Mock)",
                                 QString("Remove server '%1'?").arg(s.name),
                                 QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
            m_state->removeServer(serverId);
        }
    });
    menu.exec(globalPos);
}

void LocalServersPage::rebuildView() {
    const int running = m_state->runningServerCount();
    static_cast<Badge*>(m_policyBadge)->setBadge(policyShortName(m_state->settings().serverResourcePolicy), BadgeTone::Green);
    m_stopAllBtn->setEnabled(running > 0);

    while (QLayoutItem* it = m_listLay->takeAt(0)) {
        if (QWidget* w = it->widget()) w->deleteLater();
        delete it;
    }

    if (m_state->servers().isEmpty()) {
        m_listLay->addWidget(new StatePlaceholderWidget(
            StatePlaceholderWidget::Kind::Empty,
            "No Local Servers Yet",
            "Create a Vanilla, Fabric, Forge, or NeoForge server, or import an existing server directory.",
            "", this));
        return;
    }

    for (const auto& s : m_state->servers()) {
        const bool isRunning = (s.status == ServerStatus::Running);
        const QString sid = s.id;

        auto* row = new QFrame(this);
        row->setObjectName(isRunning ? "SelectedCard" : "Card");
        row->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(row, &QWidget::customContextMenuRequested, this, [this, row, sid](const QPoint& pos) {
            showServerContextMenu(sid, row->mapToGlobal(pos));
        });

        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(12, 9, 12, 9);
        hl->setSpacing(10);

        auto* icon = new QLabel(row);
        icon->setPixmap(IconFactory::loaderBadge(s.loader, 36));
        icon->setFixedSize(36, 36);
        hl->addWidget(icon);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(2);

        auto* line1 = new QHBoxLayout();
        line1->setSpacing(6);
        auto* nameLbl = new QLabel(s.name, row);
        nameLbl->setStyleSheet("font-weight: 700; font-size: 13px;");
        line1->addWidget(nameLbl);
        line1->addWidget(new Badge(isRunning ? "Running" : serverStatusName(s.status),
                                   isRunning ? BadgeTone::Green : (s.status == ServerStatus::Crashed ? BadgeTone::Error : BadgeTone::Neutral),
                                   row));
        line1->addWidget(new Badge(networkModeName(s.networkMode),
                                   s.networkMode == NetworkMode::ZeroTier ? BadgeTone::Pink : BadgeTone::Info, row));
        line1->addStretch();
        mid->addLayout(line1);

        const QString resPart = isRunning
                                    ? QString("RAM: %1/%2 MB  •  CPU: %3%").arg(s.ramUsedMb).arg(s.ramAllocatedMb).arg(s.cpuPercent, 0, 'f', 1)
                                    : QString("RAM Limit: %1 MB").arg(s.ramAllocatedMb);
        auto* line2 = new QLabel(
            QString("MC %1 (%2)  •  Players: %3/%4  •  %5:%6  •  %7")
                .arg(s.mcVersion, loaderName(s.loader))
                .arg(s.onlinePlayers).arg(s.maxPlayers)
                .arg(s.address).arg(s.port)
                .arg(resPart),
            row);
        line2->setObjectName("SecondaryText");
        mid->addWidget(line2);
        hl->addLayout(mid, 1);

        // Primary compact controls: Start/Stop, Restart, Edit, ⋯ (context menu)
        auto* startStopBtn = new QPushButton(isRunning ? "Stop" : "Start", row);
        startStopBtn->setObjectName(isRunning ? "DangerBtn" : "PrimaryBtn");
        startStopBtn->setMinimumWidth(68);
        auto* restartBtn = new QPushButton("Restart", row);
        auto* editBtn = new QPushButton("Edit", row);
        editBtn->setObjectName("PinkBtn");
        auto* moreBtn = new QPushButton("⋯", row);
        moreBtn->setObjectName("MiniBtn");
        moreBtn->setFixedSize(34, 30);
        moreBtn->setToolTip("Console, Logs, Copy Address, Open Folder, Backup, Restore, Duplicate, Delete");

        connect(startStopBtn, &QPushButton::clicked, this, [this, sid, isRunning]() {
            if (isRunning) {
                m_state->stopServerMock(sid);
            } else {
                QString reason;
                if (!m_state->startServerMock(sid, &reason)) {
                    auto* srv = m_state->findServer(sid);
                    ResourceRefusalDialog dlg(srv ? srv->name : "Server", reason, m_state->systemInfo(),
                                              m_state->runningServerCount(), m_state->totalAllocatedRunningServerRamMb(), this);
                    connect(&dlg, &ResourceRefusalDialog::openPolicySettingsRequested, this, &LocalServersPage::openServerPolicySettingsRequested);
                    dlg.exec();
                }
            }
        });
        connect(restartBtn, &QPushButton::clicked, this, [this, sid]() { m_state->restartServerMock(sid); });
        connect(editBtn, &QPushButton::clicked, this, [this, sid]() { openServerManager(sid, 0); });
        connect(moreBtn, &QPushButton::clicked, this, [this, sid, moreBtn]() {
            showServerContextMenu(sid, moreBtn->mapToGlobal(QPoint(0, moreBtn->height() + 2)));
        });

        hl->addWidget(startStopBtn);
        hl->addWidget(restartBtn);
        hl->addWidget(editBtn);
        hl->addWidget(moreBtn);

        m_listLay->addWidget(row);
    }
}

} // namespace hiko
