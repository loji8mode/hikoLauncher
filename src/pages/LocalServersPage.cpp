#include "LocalServersPage.h"
#include "../dialogs/CreateServerWizard.h"
#include "../dialogs/ServerManagerDialog.h"
#include "../dialogs/ServerModAnalysisDialog.h"
#include "../dialogs/SystemDialogs.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"

#include <QApplication>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>

namespace hiko {

static QString policyName(ResourcePolicy p) {
    switch (p) {
        case ResourcePolicy::Automatic: return "Automatic Protection";
        case ResourcePolicy::MaxOneServer: return "Max 1 Server";
        case ResourcePolicy::MaxTwoServers: return "Max 2 Servers";
        case ResourcePolicy::Unlimited: return "Unlimited";
    }
    return "Automatic";
}

LocalServersPage::LocalServersPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(20, 18, 20, 16);
    lay->setSpacing(12);

    // Top Action Bar (§28)
    auto* top = new QHBoxLayout();
    top->setSpacing(8);
    auto* createBtn = new QPushButton("+ Create Local Server", this);
    createBtn->setObjectName("PrimaryBtn");
    auto* fromInstBtn = new QPushButton("From Instance", this);
    fromInstBtn->setObjectName("PinkBtn");
    auto* fromWorldBtn = new QPushButton("From World", this);
    auto* importBtn = new QPushButton("Import Server", this);
    auto* modAnalBtn = new QPushButton("Server Mod Analysis", this);
    auto* stopAllBtn = new QPushButton("Stop All Running", this);
    stopAllBtn->setObjectName("DangerBtn");

    top->addWidget(createBtn);
    top->addWidget(fromInstBtn);
    top->addWidget(fromWorldBtn);
    top->addWidget(importBtn);
    top->addWidget(modAnalBtn);
    top->addStretch();
    top->addWidget(stopAllBtn);
    lay->addLayout(top);

    // Resource Protection Strip (§33)
    auto* resCard = new QFrame(this);
    resCard->setObjectName("Card");
    auto* rl = new QHBoxLayout(resCard);
    rl->setContentsMargins(14, 10, 14, 10);
    rl->setSpacing(12);

    auto* leftRes = new QVBoxLayout();
    leftRes->setSpacing(3);
    auto* rHdr = new QHBoxLayout();
    auto* rTitle = new QLabel("Multi-Server Resource Protection", resCard);
    rTitle->setObjectName("SectionTitle");
    m_policyLabel = new Badge("Automatic Protection", BadgeTone::Green, resCard);
    rHdr->addWidget(rTitle);
    rHdr->addWidget(m_policyLabel);
    rHdr->addStretch();
    m_resourceSummaryLbl = new QLabel(resCard);
    m_resourceSummaryLbl->setObjectName("SecondaryText");
    m_resourceSummaryLbl->setWordWrap(true);
    leftRes->addLayout(rHdr);
    leftRes->addWidget(m_resourceSummaryLbl);
    rl->addLayout(leftRes, 1);

    m_ramBar = new QProgressBar(resCard);
    m_ramBar->setFixedWidth(180);
    m_ramBar->setFixedHeight(9);
    m_ramBar->setTextVisible(false);
    auto* testRefusalBtn = new QPushButton("Preview Refusal", resCard);
    auto* policyBtn = new QPushButton("Policy Settings", resCard);
    rl->addWidget(m_ramBar);
    rl->addWidget(testRefusalBtn);
    rl->addWidget(policyBtn);
    lay->addWidget(resCard);

    // Server Cards Scroll Area
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto* container = new QWidget(scroll);
    m_cardsLay = new QVBoxLayout(container);
    m_cardsLay->setContentsMargins(0, 0, 4, 0);
    m_cardsLay->setSpacing(10);
    m_cardsLay->setAlignment(Qt::AlignTop);
    scroll->setWidget(container);
    lay->addWidget(scroll, 1);

    connect(createBtn, &QPushButton::clicked, this, [this]() {
        CreateServerWizard wiz(m_state, 0, "", this);
        wiz.exec();
    });
    connect(fromInstBtn, &QPushButton::clicked, this, [this]() {
        CreateServerWizard wiz(m_state, 2, "", this);
        wiz.exec();
    });
    connect(fromWorldBtn, &QPushButton::clicked, this, [this]() {
        CreateServerWizard wiz(m_state, 3, "", this);
        wiz.exec();
    });
    connect(importBtn, &QPushButton::clicked, this, [this]() {
        CreateServerWizard wiz(m_state, 4, "", this);
        wiz.exec();
    });
    connect(modAnalBtn, &QPushButton::clicked, this, [this]() {
        ServerModAnalysisDialog dlg("Sakura Survival 1.21.4", this);
        dlg.exec();
    });
    connect(stopAllBtn, &QPushButton::clicked, m_state, &AppState::stopAllServersMock);
    connect(policyBtn, &QPushButton::clicked, this, &LocalServersPage::openServerPolicySettingsRequested);
    connect(testRefusalBtn, &QPushButton::clicked, this, [this]() {
        ResourceRefusalDialog dlg(
            "Create Lab Dedicated",
            "Simulated Resource Protection Refusal: Starting another 5120 MB server would exceed safe memory headroom while Sakura SMP Local is active.",
            m_state->systemInfo(), m_state->runningServerCount(), m_state->totalAllocatedRunningServerRamMb(), this);
        connect(&dlg, &ResourceRefusalDialog::openPolicySettingsRequested, this, &LocalServersPage::openServerPolicySettingsRequested);
        dlg.exec();
    });

    connect(m_state, &AppState::serversChanged, this, &LocalServersPage::rebuildView);
    connect(m_state, &AppState::settingsChanged, this, &LocalServersPage::rebuildView);

    rebuildView();
}

void LocalServersPage::openServerManager(const QString& serverId, int initialTab) {
    ServerManagerDialog dlg(m_state, serverId, initialTab, this);
    dlg.exec();
}

void LocalServersPage::rebuildView() {
    // Update Resource Protection strip
    const auto& sys = m_state->systemInfo();
    const int running = m_state->runningServerCount();
    const int allocRam = m_state->totalAllocatedRunningServerRamMb();
    static_cast<Badge*>(m_policyLabel)->setBadge("Policy: " + policyName(m_state->settings().serverResourcePolicy), BadgeTone::Green);
    m_resourceSummaryLbl->setText(
        QString("Running Servers: %1  •  Allocated Server RAM: %2 MB  •  System Available: %3 / %4 MB  •  CPU: %5 (%6 threads)")
            .arg(running).arg(allocRam).arg(sys.availableRamMb).arg(sys.totalRamMb).arg(sys.cpuModel).arg(sys.cpuCores));
    const int pct = sys.totalRamMb > 0 ? qBound(0, allocRam * 100 / sys.totalRamMb, 100) : 0;
    m_ramBar->setValue(pct);
    m_ramBar->setFormat(QString("Server RAM: %1 MB").arg(allocRam));

    while (QLayoutItem* it = m_cardsLay->takeAt(0)) {
        if (QWidget* w = it->widget()) w->deleteLater();
        delete it;
    }

    for (const auto& s : m_state->servers()) {
        const bool isRunning = (s.status == ServerStatus::Running);
        auto* card = new QFrame(this);
        card->setObjectName(isRunning ? "SelectedCard" : "Card");
        auto* hl = new QHBoxLayout(card);
        hl->setContentsMargins(14, 12, 14, 12);
        hl->setSpacing(12);

        auto* icon = new QLabel(card);
        icon->setPixmap(IconFactory::loaderBadge(s.loader, 44));
        hl->addWidget(icon, 0, Qt::AlignTop);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(4);

        auto* titleRow = new QHBoxLayout();
        titleRow->setSpacing(6);
        auto* nameLbl = new QLabel(s.name, card);
        nameLbl->setObjectName("SectionTitle");
        titleRow->addWidget(nameLbl);
        titleRow->addWidget(new Badge(isRunning ? "Running (Mock)" : serverStatusName(s.status),
                                      isRunning ? BadgeTone::Green : BadgeTone::Neutral, card));
        titleRow->addWidget(new Badge(networkModeName(s.networkMode),
                                      s.networkMode == NetworkMode::ZeroTier ? BadgeTone::Pink : BadgeTone::Info, card));
        titleRow->addStretch();
        mid->addLayout(titleRow);

        auto* line1 = new QLabel(
            QString("Minecraft %1 (%2%3)  •  Address: <b>%4:%5</b>  •  Instance: %6")
                .arg(s.mcVersion, loaderName(s.loader),
                     s.loaderVersion.isEmpty() ? "" : (" " + s.loaderVersion),
                     s.address).arg(s.port).arg(s.associatedInstanceName),
            card);
        line1->setObjectName("SecondaryText");
        mid->addWidget(line1);

        auto* line2 = new QLabel(
            QString("Players: %1 / %2  •  CPU: %3%  •  RAM: %4 / %5 MB  •  World: %6")
                .arg(s.onlinePlayers).arg(s.maxPlayers)
                .arg(s.cpuPercent, 0, 'f', 1)
                .arg(s.ramUsedMb).arg(s.ramAllocatedMb).arg(s.worldName),
            card);
        line2->setObjectName("MutedText");
        mid->addWidget(line2);
        hl->addLayout(mid, 1);

        // Right Action Buttons
        auto* right = new QVBoxLayout();
        right->setSpacing(6);
        auto* rowA = new QHBoxLayout();
        rowA->setSpacing(6);
        auto* rowB = new QHBoxLayout();
        rowB->setSpacing(6);

        const QString sid = s.id;
        auto* startStopBtn = new QPushButton(isRunning ? "Stop" : "Start (Mock)", card);
        startStopBtn->setObjectName(isRunning ? "DangerBtn" : "PrimaryBtn");
        auto* restartBtn = new QPushButton("Restart", card);
        auto* consoleBtn = new QPushButton("Console", card);
        auto* manageBtn = new QPushButton("Manage", card);
        manageBtn->setObjectName("PinkBtn");
        auto* copyBtn = new QPushButton("Copy IP", card);
        auto* moreBtn = new QPushButton("More ▾", card);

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
        connect(consoleBtn, &QPushButton::clicked, this, [this, sid]() { openServerManager(sid, 1); });
        connect(manageBtn, &QPushButton::clicked, this, [this, sid]() { openServerManager(sid, 0); });
        connect(copyBtn, &QPushButton::clicked, this, [s]() {
            QApplication::clipboard()->setText(QString("%1:%2").arg(s.address).arg(s.port));
        });
        connect(moreBtn, &QPushButton::clicked, this, [this, moreBtn, sid, s]() {
            QMenu menu(this);
            menu.addAction("Network Configuration...", [this, sid]() { openServerManager(sid, 7); });
            menu.addAction("View Logs...", [this, sid]() { openServerManager(sid, 9); });
            menu.addAction("Create Backup...", [this, s]() {
                CreateBackupDialog dlg(m_state, s.name, this);
                if (dlg.exec() == QDialog::Accepted) m_state->addBackup(dlg.createdBackup());
            });
            menu.addAction("Restore Backup...", [this]() {
                if (!m_state->backups().isEmpty()) {
                    BackupRestoreDialog dlg(m_state->backups().first(), this);
                    dlg.exec();
                }
            });
            menu.addAction("Open Server Folder (Mock)", [this, s]() {
                QMessageBox::information(this, "Server Folder", s.serverPath);
            });
            menu.addSeparator();
            menu.addAction("Duplicate Server", [this, sid]() { m_state->duplicateServer(sid); });
            menu.addAction("Delete Server", [this, sid, s]() {
                if (QMessageBox::warning(this, "Delete Local Server (Mock)",
                                         QString("Remove mock server '%1'?").arg(s.name),
                                         QMessageBox::Yes | QMessageBox::No) == QMessageBox::Yes) {
                    m_state->removeServer(sid);
                }
            });
            menu.exec(moreBtn->mapToGlobal(QPoint(0, moreBtn->height())));
        });

        rowA->addWidget(startStopBtn);
        rowA->addWidget(restartBtn);
        rowA->addWidget(manageBtn);
        rowB->addWidget(consoleBtn);
        rowB->addWidget(copyBtn);
        rowB->addWidget(moreBtn);
        right->addLayout(rowA);
        right->addLayout(rowB);
        hl->addLayout(right);

        m_cardsLay->addWidget(card);
    }
}

} // namespace hiko
