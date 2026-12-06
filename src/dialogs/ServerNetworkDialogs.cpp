#include "ServerNetworkDialogs.h"

#include "../core/LocalSkinService.h"
#include "../core/ServerConfigService.h"
#include "../core/ServerSkinSyncService.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QRegularExpression>
#include <QVBoxLayout>

namespace hiko {

// ================= ServerInvitationDialog (§22, §23) =================

ServerInvitationDialog::ServerInvitationDialog(AppState* state, const QString& serverId, QWidget* parent)
    : QDialog(parent), m_state(state), m_serverId(serverId) {
    setWindowTitle("Share Connection Details");
    setMinimumSize(560, 400);
    resize(620, 440);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    const auto* srv = m_state ? m_state->serverRepository().findById(m_serverId) : nullptr;
    if (!srv) {
        root->addWidget(new QLabel("Dedicated server not found.", this));
        return;
    }

    ServerPropertiesDocument doc;
    bool onlineMode = true;
    if (ServerConfigService::loadPropertiesFile(srv->runtimeDir, &doc)) {
        onlineMode = doc.toConfig().onlineMode;
    }

    const auto liveIfaces = ZeroTierService::enumerateLocalInterfaces();
    const auto bindVal = ZeroTierService::validateServerNetworkBinding(*srv, liveIfaces, false);

    // Identify required client mods from server mods (local metadata classification, fast & offline-safe)
    QStringList reqMods;
    if (srv->loader != LoaderType::Vanilla) {
        const auto srvMods = ServerConfigService::scanServerMods(*srv);
        ServerTargetSpec spec;
        spec.mcVersion = srv->mcVersion;
        spec.loader = srv->loader;
        spec.loaderVersion = srv->loaderVersion;
        for (const auto& m : srvMods) {
            if (!m.enabled) continue;
            const auto cls = ServerModClassifier::classifyMod(m, spec);
            if (cls.classification == ServerModClassification::ClientAndServerCompatible
                || cls.classification == ServerModClassification::UnknownEnvironment) {
                reqMods << (m.displayName.isEmpty() ? m.modId : m.displayName);
            }
        }
        reqMods.removeDuplicates();
        reqMods.sort(Qt::CaseInsensitive);
    }

    MultiplayerInvitationInput inp;
    inp.server = *srv;
    inp.onlineMode = onlineMode;
    inp.effectiveConnectHost = bindVal.effectiveConnectHost.isEmpty() ? srv->bindAddress : bindVal.effectiveConnectHost;
    inp.requiredClientModNames = reqMods;
    m_inv = ZeroTierService::buildMultiplayerInvitation(inp);

    auto* titleLbl = new QLabel(QString("Connection Invitation — %1").arg(srv->name), this);
    titleLbl->setStyleSheet("font-size: 14px; font-weight: 700;");
    root->addWidget(titleLbl);

    auto* privacyLbl = new QLabel(
        "This invitation contains only server connection metadata (never ZeroTier auth tokens, API keys, credentials, or local paths). Nothing is sent automatically.",
        this);
    privacyLbl->setObjectName("SecondaryText");
    privacyLbl->setWordWrap(true);
    root->addWidget(privacyLbl);

    if (m_inv.hasOfflineModeWarning) {
        auto* warnFrame = new QFrame(this);
        warnFrame->setStyleSheet(
            "QFrame { background: rgba(245, 158, 11, 0.14); border: 1px solid rgba(245, 158, 11, 0.45); border-radius: 6px; }");
        auto* wl = new QVBoxLayout(warnFrame);
        wl->setContentsMargins(10, 6, 10, 6);
        auto* wTxt = new QLabel(
            "Offline Mode Notice: online-mode=false is enabled on this server. ZeroTier membership does NOT authenticate "
            "Minecraft player identities and ordinary offline whitelists only check usernames. Share only inside a private authorized ZeroTier or LAN network.",
            warnFrame);
        wTxt->setWordWrap(true);
        wTxt->setStyleSheet("font-size: 11px; font-weight: 600;");
        wl->addWidget(wTxt);
        root->addWidget(warnFrame);
    }

    m_textEdit = new QPlainTextEdit(this);
    m_textEdit->setReadOnly(true);
    m_textEdit->setStyleSheet("font-family: monospace; font-size: 12px;");
    const QString skinRootUrl = srv->skinSyncEnabled
                                    ? srv->displaySkinSyncRootUrl(inp.effectiveConnectHost)
                                    : QString();
    auto rebuildInvText = [this, srv, skinRootUrl](bool includeUploadToken) {
        QString txt = m_inv.invitationText;
        if (srv->skinSyncEnabled && !skinRootUrl.isEmpty()) {
            txt += QString("\nMultiplayer Skin Sync (CustomSkinAPI): %1\n"
                           "  (Modded clients with CustomSkinLoader GPL-3.0-only automatically display synchronized skins;\n"
                           "   unmodified Vanilla clients cannot render unsigned offline custom skins.)\n")
                       .arg(skinRootUrl);
            if (includeUploadToken && !srv->skinSyncToken.isEmpty()) {
                txt += QString("  Skin Upload Token (trusted players only): %1\n").arg(srv->skinSyncToken);
            }
        }
        m_textEdit->setPlainText(txt);
    };
    rebuildInvText(false);
    root->addWidget(m_textEdit, 1);

    QCheckBox* incTokenCheck = nullptr;
    if (srv->skinSyncEnabled && !srv->skinSyncToken.isEmpty()) {
        incTokenCheck = new QCheckBox("Include private skin-upload token (trusted friends only; omitted by default)", this);
        incTokenCheck->setChecked(false);
        root->addWidget(incTokenCheck);
        connect(incTokenCheck, &QCheckBox::toggled, this, [rebuildInvText](bool on) { rebuildInvText(on); });
    }

    auto* foot = new QHBoxLayout();
    foot->setSpacing(8);
    auto* copyInvBtn = new QPushButton("Copy Invitation", this);
    copyInvBtn->setObjectName("PrimaryBtn");
    auto* copyAddrBtn = new QPushButton("Copy Connection Address", this);
    QPushButton* copyExtraListBtn = nullptr;
    if (srv->skinSyncEnabled && !skinRootUrl.isEmpty()) {
        copyExtraListBtn = new QPushButton("Copy ExtraList JSON", this);
        copyExtraListBtn->setToolTip("Copy a secret-free CustomSkinLoader ExtraList JSON for players using other launchers (Prism/MultiMC/etc.).");
    }
    QPushButton* copyNwidBtn = nullptr;
    if (srv->networkMode == ServerNetworkMode::ZeroTier && ZeroTierService::isValidNetworkId(srv->zeroTierNetworkId)) {
        copyNwidBtn = new QPushButton("Copy ZeroTier Network ID", this);
    }
    auto* closeBtn = new QPushButton("Close", this);

    foot->addWidget(copyInvBtn);
    foot->addWidget(copyAddrBtn);
    if (copyExtraListBtn) foot->addWidget(copyExtraListBtn);
    if (copyNwidBtn) foot->addWidget(copyNwidBtn);
    foot->addStretch();
    foot->addWidget(closeBtn);
    root->addLayout(foot);

    connect(copyInvBtn, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(invitationText());
        if (m_state) emit m_state->toastRequested("Invitation Copied", "Server connection invitation copied to clipboard.");
    });
    if (copyExtraListBtn) {
        const QString sName = srv->name;
        connect(copyExtraListBtn, &QPushButton::clicked, this, [this, sName, skinRootUrl]() {
            const QString json = QString::fromUtf8(ServerSkinSyncService::buildExtraListJson(sName, skinRootUrl));
            QApplication::clipboard()->setText(json);
            if (m_state) emit m_state->toastRequested("ExtraList Copied", "Drop into CustomSkinLoader/ExtraList/ on compatible launchers.");
        });
    }
    connect(copyAddrBtn, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(m_inv.connectAddress);
        if (m_state) emit m_state->toastRequested("Address Copied", m_inv.connectAddress);
    });
    if (copyNwidBtn) {
        const QString nwid = srv->zeroTierNetworkId;
        connect(copyNwidBtn, &QPushButton::clicked, this, [this, nwid]() {
            QApplication::clipboard()->setText(nwid);
            if (m_state) emit m_state->toastRequested("ZeroTier Network ID Copied", nwid);
        });
    }
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

QString ServerInvitationDialog::invitationText() const {
    return m_textEdit ? m_textEdit->toPlainText() : m_inv.invitationText;
}

// ================= ConnectToServerDialog (§24) =================

bool ConnectToServerDialog::supportsQuickPlayMultiplayer(const QString& mcVersion) {
    static const QRegularExpression rx(QStringLiteral("^(\\d+)\\.(\\d+)"));
    const auto m = rx.match(mcVersion.trimmed());
    if (!m.hasMatch()) return false;
    const int major = m.captured(1).toInt();
    const int minor = m.captured(2).toInt();
    // Minecraft 26.x+ and 1.20+ support --quickPlayMultiplayer
    return (major >= 2) || (major == 1 && minor >= 20);
}

ConnectToServerDialog::ConnectToServerDialog(AppState* state, const QString& serverId, QWidget* parent)
    : QDialog(parent), m_state(state), m_serverId(serverId) {
    setWindowTitle("Connect to Local Server");
    setMinimumSize(600, 420);
    resize(660, 460);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    const auto* srv = m_state ? m_state->serverRepository().findById(m_serverId) : nullptr;
    if (!srv) {
        root->addWidget(new QLabel("Dedicated server not found.", this));
        return;
    }

    const auto liveIfaces = ZeroTierService::enumerateLocalInterfaces();
    const auto bindVal = ZeroTierService::validateServerNetworkBinding(*srv, liveIfaces, false);
    const QString host = (srv->networkMode == ServerNetworkMode::Localhost || bindVal.effectiveConnectHost.isEmpty())
                             ? QStringLiteral("127.0.0.1")
                             : bindVal.effectiveConnectHost;
    m_connectAddr = ZeroTierService::formatHostPort(host, srv->port);

    auto* titleLbl = new QLabel(QString("Connect Client Profile to '%1'").arg(srv->name), this);
    titleLbl->setStyleSheet("font-size: 14px; font-weight: 700;");
    root->addWidget(titleLbl);

    m_addrLbl = new QLabel(
        QString("Target Server: Minecraft %1 (%2) • Address: %3 • Status: %4")
            .arg(srv->mcVersion, loaderName(srv->loader), m_connectAddr,
                 dedicatedServerStateName(m_state->serverProcessManager().serverState(srv->id))),
        this);
    m_addrLbl->setWordWrap(true);
    m_addrLbl->setObjectName("SecondaryText");
    root->addWidget(m_addrLbl);

    auto* pickRow = new QHBoxLayout();
    pickRow->addWidget(new QLabel("Client Profile:", this));
    m_profileCombo = new QComboBox(this);
    int bestIdx = 0;
    for (int i = 0; i < m_state->targets().size(); ++i) {
        const auto& p = m_state->targets()[i];
        m_profileCombo->addItem(QString("%1 (%2 %3)").arg(p.name, loaderName(p.loader), p.mcVersion), p.id);
        if (!srv->sourceProfileId.isEmpty() && p.id == srv->sourceProfileId) {
            bestIdx = i;
        } else if (p.mcVersion == srv->mcVersion && p.loader == srv->loader && bestIdx == 0) {
            bestIdx = i;
        }
    }
    if (m_profileCombo->count() > 0) m_profileCombo->setCurrentIndex(bestIdx);
    pickRow->addWidget(m_profileCombo, 1);
    root->addLayout(pickRow);

    m_compatSummaryLbl = new QLabel(this);
    m_compatSummaryLbl->setWordWrap(true);
    m_compatSummaryLbl->setStyleSheet("font-weight: 600;");
    root->addWidget(m_compatSummaryLbl);

    m_detailsEdit = new QPlainTextEdit(this);
    m_detailsEdit->setReadOnly(true);
    m_detailsEdit->setStyleSheet("font-family: monospace; font-size: 11px;");
    root->addWidget(m_detailsEdit, 1);

    auto* noteLbl = new QLabel(
        "Client profiles and installed mods are NEVER silently modified. Automatic hide-to-tray behavior is preserved upon game launch.",
        this);
    noteLbl->setObjectName("MutedText");
    noteLbl->setWordWrap(true);
    root->addWidget(noteLbl);

    auto* foot = new QHBoxLayout();
    foot->setSpacing(8);
    m_copyFallbackBtn = new QPushButton("Copy Address Only", this);
    m_launchBtn = new QPushButton("Launch && Connect", this);
    m_launchBtn->setObjectName("PrimaryBtn");
    auto* cancelBtn = new QPushButton("Cancel", this);
    foot->addWidget(m_copyFallbackBtn);
    foot->addStretch();
    foot->addWidget(cancelBtn);
    foot->addWidget(m_launchBtn);
    root->addLayout(foot);

    connect(m_profileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { evaluateSelectedProfile(); });
    connect(m_copyFallbackBtn, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(m_connectAddr);
        if (m_state) emit m_state->toastRequested("Address Copied", m_connectAddr);
    });
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_launchBtn, &QPushButton::clicked, this, [this]() {
        const QString pid = selectedProfileId();
        const auto* srvNow = m_state->serverRepository().findById(m_serverId);
        const auto* prof = m_state->findTarget(pid);
        if (!srvNow || !prof) return;
        if (m_state->serverProcessManager().serverState(srvNow->id) != DedicatedServerState::Running) {
            QMessageBox::warning(this, "Server Not Running",
                                 "Wait until the dedicated server reaches Running state before connecting.");
            return;
        }
        const bool qp = supportsQuickPlayMultiplayer(prof->mcVersion);
        if (qp) {
            m_state->launcherService().setPendingQuickPlayMultiplayer(m_connectAddr);
        } else {
            m_state->launcherService().setPendingQuickPlayMultiplayer({});
            QApplication::clipboard()->setText(m_connectAddr);
            QMessageBox::information(this, "Manual Multiplayer Connect Required",
                                     QString("Minecraft %1 does not support --quickPlayMultiplayer.\n\n"
                                             "The server address (%2) has been copied to your clipboard. "
                                             "Join via Multiplayer → Direct Connection once the game opens.")
                                         .arg(prof->mcVersion, m_connectAddr));
        }
        if (srvNow->skinSyncEnabled) {
            const auto st = m_state->serverProcessManager().skinSyncStatus(srvNow->id);
            const QString rootUrl = !st.rootUrl.isEmpty() ? st.rootUrl : srvNow->displaySkinSyncRootUrl();
            m_state->launcherService().setPendingMultiplayerSkinSync(rootUrl, srvNow->skinSyncToken);
        } else {
            m_state->launcherService().setPendingMultiplayerSkinSync({});
        }
        QString err;
        if (!m_state->startInstallAndPlay(pid, &err)) {
            m_state->launcherService().setPendingQuickPlayMultiplayer({});
            m_state->launcherService().setPendingMultiplayerSkinSync({});
            QMessageBox::warning(this, "Launch Failed", err);
            return;
        }
        m_launched = true;
        accept();
    });

    evaluateSelectedProfile();
}

QString ConnectToServerDialog::selectedProfileId() const {
    return m_profileCombo ? m_profileCombo->currentData().toString() : QString();
}

void ConnectToServerDialog::evaluateSelectedProfile() {
    const auto* srv = m_state ? m_state->serverRepository().findById(m_serverId) : nullptr;
    const auto* prof = m_state ? m_state->findTarget(selectedProfileId()) : nullptr;
    if (!srv || !prof) {
        m_compatSummaryLbl->setText("No client profiles available. Create a profile on Home / Play first.");
        m_detailsEdit->clear();
        m_launchBtn->setEnabled(false);
        return;
    }

    const bool srvRunning = (m_state->serverProcessManager().serverState(srv->id) == DedicatedServerState::Running);
    const bool mcMatch = (prof->mcVersion == srv->mcVersion);
    const bool loaderMatch = (prof->loader == srv->loader);

    ServerTargetSpec spec;
    spec.mcVersion = srv->mcVersion;
    spec.loader = srv->loader;
    spec.loaderVersion = srv->loaderVersion;

    const auto srvMods = ServerConfigService::scanServerMods(*srv);
    DedicatedServerRecord clientAsSrv;
    clientAsSrv.mcVersion = prof->mcVersion;
    clientAsSrv.loader = prof->loader;
    clientAsSrv.loaderVersion = prof->loaderVersion;
    clientAsSrv.runtimeDir = prof->gameDir;
    const auto cliMods = ServerConfigService::scanServerMods(clientAsSrv);
    const auto srvCls = ServerModClassifier::classifyModSet(srvMods, spec);
    const auto cliCls = ServerModClassifier::classifyModSet(cliMods, spec);
    const auto cmp = ServerCompatibilityService::analyzeClientServerCompatibility(*prof, cliCls, *srv, srvCls);

    QStringList lines;
    lines << QString("Server Status: %1 (%2)")
                 .arg(dedicatedServerStateName(m_state->serverProcessManager().serverState(srv->id)), m_connectAddr);
    lines << QString("Minecraft Version: Client %1 vs Server %2 (%3)")
                 .arg(prof->mcVersion, srv->mcVersion, mcMatch ? "Match" : "MISMATCH");
    lines << QString("Mod Loader: Client %1 vs Server %2 (%3)")
                 .arg(loaderName(prof->loader), loaderName(srv->loader), loaderMatch ? "Match" : "Mismatch");
    lines << QString("Quick Play Support: %1")
                 .arg(supportsQuickPlayMultiplayer(prof->mcVersion)
                          ? "Supported (--quickPlayMultiplayer)"
                          : "Unsupported (Manual Direct Connect fallback)");
    if (srv->skinSyncEnabled) {
        const auto skinRep = LocalSkinService::evaluateProfileSkinSupport(
            *prof, m_state->activeAccount(), cliMods, m_state->settings().enableCustomLocalSkins);
        const auto st = m_state->serverProcessManager().skinSyncStatus(srv->id);
        const QString url = !st.rootUrl.isEmpty() ? st.rootUrl : srv->displaySkinSyncRootUrl();
        if (prof->loader == LoaderType::Vanilla) {
            lines << QString("Multiplayer Skin Sync: Enabled on server (%1), but Vanilla profiles cannot render unsigned offline custom skins.").arg(url);
        } else if (skinRep.customSkinLoaderInstalled) {
            lines << QString("Multiplayer Skin Sync: Ready (%1 + CustomSkinLoader → %2)").arg(loaderName(prof->loader), url);
        } else {
            lines << QString("Multiplayer Skin Sync: Server active (%1), but CustomSkinLoader is not installed in this client profile.").arg(url);
        }
    }
    lines << "";
    lines << "Advisory Mod Comparison (metadata-based; does not guarantee runtime protocol compatibility):";
    lines << "  " + cmp.overallSummary;
    int missingOnClient = 0;
    int versionDiffs = 0;
    for (const auto& e : cmp.comparisons) {
        if (e.relation == ClientServerModRelation::MissingOnClient) ++missingOnClient;
        if (e.relation == ClientServerModRelation::CommonVersionDifference) ++versionDiffs;
        if (e.relation == ClientServerModRelation::MissingOnClient
            || e.relation == ClientServerModRelation::CommonVersionDifference
            || e.relation == ClientServerModRelation::UnknownNetworkCompatibility) {
            lines << QString("  • [%1] %2 — %3")
                         .arg(clientServerModRelationName(e.relation), e.displayName, e.detail);
        }
    }
    m_detailsEdit->setPlainText(lines.join('\n'));

    if (!srvRunning) {
        m_compatSummaryLbl->setText("Server is not currently Running — start the server before connecting.");
        m_launchBtn->setEnabled(false);
    } else if (!mcMatch) {
        m_compatSummaryLbl->setText(QString("Version Mismatch: Profile is MC %1, server is MC %2.")
                                        .arg(prof->mcVersion, srv->mcVersion));
        m_launchBtn->setEnabled(true); // Allow explicit override with clear warning
    } else if (missingOnClient > 0 || versionDiffs > 0) {
        m_compatSummaryLbl->setText(QString("Advisory Warning: %1 missing required client mod(s), %2 version difference(s).")
                                        .arg(missingOnClient).arg(versionDiffs));
        m_launchBtn->setEnabled(true);
    } else {
        m_compatSummaryLbl->setText("Compatible: Ready to launch client and connect to " + m_connectAddr + ".");
        m_launchBtn->setEnabled(true);
    }
}

} // namespace hiko
