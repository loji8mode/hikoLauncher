#include "AccountManagerDialog.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace hiko {

AccountManagerDialog::AccountManagerDialog(AppState* state, QWidget* parent)
    : QDialog(parent), m_state(state) {
    setWindowTitle("Account Management — hikoLauncher");
    resize(660, 480);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(12);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel("Minecraft Accounts", this);
    title->setObjectName("SectionTitle");
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(new Badge("No Real Credentials Stored (Mock)", BadgeTone::Pink, this));
    root->addLayout(hdr);

    auto* notice = new QFrame(this);
    notice->setObjectName("BannerInfo");
    auto* nl = new QVBoxLayout(notice);
    nl->setContentsMargins(10, 8, 10, 8);
    auto* nLbl = new QLabel(
        "<b>Local Accounts</b> are stored entirely on your computer for offline singleplayer and servers that allow offline profiles. "
        "They do not grant access to authenticated Microsoft/online-mode servers.<br>"
        "<b>Microsoft Accounts</b> will use real OAuth device-code authentication in a future backend milestone; no tokens are stored in this prototype.",
        notice);
    nLbl->setWordWrap(true);
    nl->addWidget(nLbl);
    root->addWidget(notice);

    auto* body = new QHBoxLayout();
    body->setSpacing(12);

    m_list = new QListWidget(this);
    m_list->setSpacing(4);
    body->addWidget(m_list, 1);

    auto* actions = new QVBoxLayout();
    actions->setSpacing(8);

    auto* addLocalBtn = new QPushButton("+ Add Local Account", this);
    addLocalBtn->setObjectName("PrimaryBtn");
    auto* signInMsBtn = new QPushButton("Sign in with Microsoft (Mock)", this);
    signInMsBtn->setObjectName("PinkBtn");
    auto* switchBtn = new QPushButton("Switch Active Account", this);
    auto* defaultBtn = new QPushButton("Set as Default", this);
    auto* renameBtn = new QPushButton("Rename / Edit Local", this);
    auto* refreshBtn = new QPushButton("Refresh Microsoft Auth (Mock)", this);
    auto* removeBtn = new QPushButton("Remove Account", this);
    removeBtn->setObjectName("DangerBtn");

    actions->addWidget(addLocalBtn);
    actions->addWidget(signInMsBtn);
    actions->addSpacing(6);
    actions->addWidget(switchBtn);
    actions->addWidget(defaultBtn);
    actions->addWidget(renameBtn);
    actions->addWidget(refreshBtn);
    actions->addStretch();
    actions->addWidget(removeBtn);
    body->addLayout(actions);
    root->addLayout(body, 1);

    auto* footer = new QHBoxLayout();
    auto* overrideNote = new QLabel("Tip: Per-instance account overrides can be configured in Instance Editor -> Launch Settings.", this);
    overrideNote->setObjectName("MutedText");
    auto* closeBtn = new QPushButton("Done", this);
    footer->addWidget(overrideNote);
    footer->addStretch();
    footer->addWidget(closeBtn);
    root->addLayout(footer);

    connect(addLocalBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Add Local Account",
                                                   "Offline username (3-16 characters):", QLineEdit::Normal, "", &ok);
        if (ok && !name.trimmed().isEmpty()) {
            m_state->addLocalAccount(name);
        }
    });

    connect(signInMsBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, "Sign in with Microsoft (GUI Mock)",
            "Real Microsoft OAuth is planned for the Prism backend phase.\nEnter a mock display name to preview a Microsoft account in the UI:",
            QLineEdit::Normal, "PlayerMS", &ok);
        if (ok && !name.trimmed().isEmpty()) {
            m_state->addMockMicrosoftAccount(name);
        }
    });

    connect(switchBtn, &QPushButton::clicked, this, [this]() {
        const QString id = selectedAccountId();
        if (!id.isEmpty()) m_state->setActiveAccount(id);
    });

    connect(defaultBtn, &QPushButton::clicked, this, [this]() {
        const QString id = selectedAccountId();
        if (!id.isEmpty()) m_state->setDefaultAccount(id);
    });

    connect(renameBtn, &QPushButton::clicked, this, [this]() {
        const QString id = selectedAccountId();
        for (const auto& a : m_state->accounts()) {
            if (a.id == id) {
                if (a.type != AccountType::Local) {
                    QMessageBox::information(this, "Rename Local Account",
                                             "Microsoft account usernames are managed by Microsoft/Minecraft and cannot be renamed locally.");
                    return;
                }
                bool ok = false;
                const QString n = QInputDialog::getText(this, "Rename Local Account", "New username:", QLineEdit::Normal, a.username, &ok);
                if (ok && !n.trimmed().isEmpty()) m_state->renameAccount(id, n);
                return;
            }
        }
    });

    connect(refreshBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Refresh Microsoft Auth (Mock)",
                                 "Simulated Microsoft token refresh succeeded (GUI Mock — no network request made).");
    });

    connect(removeBtn, &QPushButton::clicked, this, [this]() {
        const QString id = selectedAccountId();
        if (id.isEmpty()) return;
        if (QMessageBox::question(this, "Remove Account", "Remove the selected account from hikoLauncher?") == QMessageBox::Yes) {
            m_state->removeAccount(id);
        }
    });

    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_state, &AppState::accountsChanged, this, &AccountManagerDialog::rebuildList);
    rebuildList();
}

QString AccountManagerDialog::selectedAccountId() const {
    if (auto* item = m_list->currentItem()) return item->data(Qt::UserRole).toString();
    return {};
}

void AccountManagerDialog::rebuildList() {
    m_list->clear();
    for (const auto& a : m_state->accounts()) {
        auto* item = new QListWidgetItem(m_list);
        item->setData(Qt::UserRole, a.id);

        auto* w = new QWidget(m_list);
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(8, 8, 8, 8);
        h->setSpacing(10);

        auto* av = new QLabel(w);
        av->setPixmap(IconFactory::avatarPixmap(a.username, a.avatarColor, a.type == AccountType::Microsoft, 34));
        h->addWidget(av);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(2);
        auto* nameLbl = new QLabel(a.username, w);
        nameLbl->setStyleSheet("font-weight: 700;");
        auto* stLbl = new QLabel(a.statusText, w);
        stLbl->setObjectName("MutedText");
        stLbl->setWordWrap(true);
        mid->addWidget(nameLbl);
        mid->addWidget(stLbl);
        h->addLayout(mid, 1);

        if (a.id == m_state->activeAccountId()) h->addWidget(new Badge("Active", BadgeTone::Green, w));
        if (a.isDefault) h->addWidget(new Badge("Default", BadgeTone::Pink, w));
        h->addWidget(new Badge(a.type == AccountType::Local ? "Local" : "Microsoft (Mock)",
                               a.type == AccountType::Local ? BadgeTone::Neutral : BadgeTone::Info, w));

        item->setSizeHint(w->sizeHint() + QSize(0, 6));
        m_list->addItem(item);
        m_list->setItemWidget(item, w);
        if (a.id == m_state->activeAccountId()) m_list->setCurrentItem(item);
    }
}

} // namespace hiko
