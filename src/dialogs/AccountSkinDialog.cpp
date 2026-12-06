#include "AccountSkinDialog.h"
#include "../widgets/Badge.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QVBoxLayout>

namespace hiko {

AccountSkinDialog::AccountSkinDialog(AppState* state,
                                     const Account* existingAccount,
                                     QWidget* parent)
    : QDialog(parent), m_state(state), m_isEdit(existingAccount != nullptr) {
    setWindowTitle(m_isEdit ? "Edit Local Account & Custom Skin" : "Add Local Account & Skin");
    setMinimumSize(680, 470);
    resize(740, 510);

    if (existingAccount) {
        m_accountId = existingAccount->id;
        m_stagedModel = existingAccount->skinModel;
    }

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(12);

    // Header row
    auto* hdr = new QHBoxLayout();
    auto* titleLbl = new QLabel(m_isEdit ? "Local Account & Skin Editor" : "Create Local Offline Account", this);
    titleLbl->setObjectName("PageTitle");
    auto* typeBadge = new Badge("Local / Offline Account", BadgeTone::Green, this);
    hdr->addWidget(titleLbl);
    hdr->addSpacing(8);
    hdr->addWidget(typeBadge);
    hdr->addStretch();
    root->addLayout(hdr);

    // Main split: Left interactive 3D skin preview | Right settings + skin actions
    auto* body = new QHBoxLayout();
    body->setSpacing(16);

    // Left panel: Interactive 3D preview + angle controls
    auto* leftCol = new QVBoxLayout();
    leftCol->setSpacing(8);

    m_preview = new SkinPreviewWidget(this);
    m_preview->setMinimumSize(220, 290);
    m_preview->setSkinModel(m_stagedModel);
    if (existingAccount && existingAccount->hasCustomSkin() && QFileInfo::exists(existingAccount->skinPath)) {
        m_preview->setSkinFromFile(existingAccount->skinPath);
    }
    leftCol->addWidget(m_preview, 1);

    auto* viewRow = new QHBoxLayout();
    viewRow->setSpacing(4);
    auto* frontBtn = new QPushButton("Front", this);
    auto* angleBtn = new QPushButton("3/4", this);
    auto* backBtn = new QPushButton("Back", this);
    connect(frontBtn, &QPushButton::clicked, this, [this]() { m_preview->setAngles(0.0, 8.0); });
    connect(angleBtn, &QPushButton::clicked, this, [this]() { m_preview->setAngles(-28.0, 12.0); });
    connect(backBtn, &QPushButton::clicked, this, [this]() { m_preview->setAngles(180.0, 10.0); });
    viewRow->addWidget(frontBtn);
    viewRow->addWidget(angleBtn);
    viewRow->addWidget(backBtn);
    leftCol->addLayout(viewRow);

    m_overlaysChk = new QCheckBox("Show Outer Layers (Hat / Jacket / Sleeves)", this);
    m_overlaysChk->setChecked(true);
    connect(m_overlaysChk, &QCheckBox::toggled, m_preview, &SkinPreviewWidget::setShowOverlays);
    leftCol->addWidget(m_overlaysChk);

    body->addLayout(leftCol, 4);

    // Right panel: Account identity + skin import controls + honest visibility notice
    auto* rightCol = new QVBoxLayout();
    rightCol->setSpacing(10);

    auto* card = new QFrame(this);
    card->setObjectName("Card");
    auto* form = new QFormLayout(card);
    form->setContentsMargins(12, 12, 12, 12);
    form->setSpacing(10);

    m_usernameEdit = new QLineEdit(existingAccount ? existingAccount->username : QString(), card);
    m_usernameEdit->setPlaceholderText("e.g. Steve_42 (3–16 ASCII letters, digits, _)");
    m_usernameEdit->setMaxLength(16);
    form->addRow("Username:", m_usernameEdit);

    m_colorCombo = new QComboBox(card);
    const QVector<QPair<QString, QString>> colors = {
        {"Mint Green (#72D6A0)", "#72D6A0"},
        {"Sakura Pink (#E99ABB)", "#E99ABB"},
        {"Sky Blue (#7FB4E8)", "#7FB4E8"},
        {"Warm Gold (#E6B86A)", "#E6B86A"},
        {"Lavender (#B39DDB)", "#B39DDB"},
        {"Seafoam (#80CBC4)", "#80CBC4"}
    };
    int colIdx = 0;
    for (int i = 0; i < colors.size(); ++i) {
        m_colorCombo->addItem(colors[i].first, colors[i].second);
        if (existingAccount && existingAccount->avatarColor.compare(colors[i].second, Qt::CaseInsensitive) == 0) {
            colIdx = i;
        }
    }
    m_colorCombo->setCurrentIndex(colIdx);
    form->addRow("Fallback Badge Color:", m_colorCombo);

    m_modelCombo = new QComboBox(card);
    m_modelCombo->addItem("Classic (Steve — 4px arms)", static_cast<int>(SkinModel::Classic));
    m_modelCombo->addItem("Slim (Alex — 3px arms)", static_cast<int>(SkinModel::Slim));
    m_modelCombo->setCurrentIndex(m_stagedModel == SkinModel::Slim ? 1 : 0);
    connect(m_modelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_stagedModel = (m_modelCombo->itemData(idx).toInt() == static_cast<int>(SkinModel::Slim))
                            ? SkinModel::Slim
                            : SkinModel::Classic;
        m_preview->setSkinModel(m_stagedModel);
        updateSkinStatusText();
    });
    form->addRow("Skin Model:", m_modelCombo);

    rightCol->addWidget(card);

    // Skin import / reset action group
    auto* skinCard = new QFrame(this);
    skinCard->setObjectName("Card");
    auto* scLay = new QVBoxLayout(skinCard);
    scLay->setContentsMargins(12, 10, 12, 10);
    scLay->setSpacing(8);

    auto* scTitle = new QLabel("Custom Skin Texture (64×64 Modern or 64×32 Legacy PNG)", skinCard);
    scTitle->setStyleSheet("font-weight: 600;");
    scLay->addWidget(scTitle);

    m_skinStatusLbl = new QLabel(skinCard);
    m_skinStatusLbl->setObjectName("SecondaryText");
    m_skinStatusLbl->setWordWrap(true);
    scLay->addWidget(m_skinStatusLbl);

    auto* skinBtns = new QHBoxLayout();
    skinBtns->setSpacing(6);
    m_importPngBtn = new QPushButton("Import Skin PNG...", skinCard);
    m_importPngBtn->setObjectName("PrimaryBtn");
    m_importUrlBtn = new QPushButton("Import from URL...", skinCard);
    m_resetSkinBtn = new QPushButton("Reset to Default", skinCard);
    skinBtns->addWidget(m_importPngBtn);
    skinBtns->addWidget(m_importUrlBtn);
    skinBtns->addWidget(m_resetSkinBtn);
    scLay->addLayout(skinBtns);

    rightCol->addWidget(skinCard);

    // Honest in-game rendering & visibility notice (§18, §19, §20)
    auto* infoLbl = new QLabel(
        "<b>In-Game Skin Rendering & Visibility:</b><br>"
        "• Stored offline in launcher-managed storage (keyed by account ID — renaming never loses your skin, and deleting the original PNG is safe).<br>"
        "• <b>Supported environments:</b> Fabric, Forge, and NeoForge profiles with open-source <i>CustomSkinLoader</i> (GPL-3.0-only, offline LocalSkin mode).<br>"
        "• <b>Vanilla profiles:</b> Cannot render local offline custom skins natively without a mod loader.<br>"
        "• <b>Multiplayer visibility:</b> Custom local skins are guaranteed visible to you locally; other players on servers only see them with compatible client/server skin support. Changes apply on next launch if Minecraft is currently running.",
        this);
    infoLbl->setObjectName("MutedText");
    infoLbl->setWordWrap(true);
    rightCol->addWidget(infoLbl);
    rightCol->addStretch();

    body->addLayout(rightCol, 6);
    root->addLayout(body, 1);

    // Bottom buttons
    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    auto* cancelBtn = new QPushButton("Cancel", this);
    m_saveBtn = new QPushButton(m_isEdit ? "Save Account && Skin" : "Create Account", this);
    m_saveBtn->setObjectName("PrimaryBtn");
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(m_saveBtn);
    root->addLayout(btnRow);

    connect(m_importPngBtn, &QPushButton::clicked, this, &AccountSkinDialog::onImportPngClicked);
    connect(m_importUrlBtn, &QPushButton::clicked, this, &AccountSkinDialog::onImportUrlClicked);
    connect(m_resetSkinBtn, &QPushButton::clicked, this, &AccountSkinDialog::onResetSkinClicked);
    connect(m_saveBtn, &QPushButton::clicked, this, &AccountSkinDialog::onSaveClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    if (m_state) {
        connect(&m_state->localSkinService(), &LocalSkinService::urlSkinReady, this, &AccountSkinDialog::onUrlSkinReady);
        connect(&m_state->localSkinService(), &LocalSkinService::urlSkinFailed, this, &AccountSkinDialog::onUrlSkinFailed);
    }

    updateSkinStatusText();
}

AccountSkinDialog::~AccountSkinDialog() {
    if (m_state) {
        m_state->localSkinService().cancelUrlFetch();
    }
}

void AccountSkinDialog::updateSkinStatusText() {
    if (m_skinDirty) {
        if (m_stagedResetToDefault) {
            m_skinStatusLbl->setText("Pending: Reset to default Minecraft skin (will apply on Save).");
        } else {
            m_skinStatusLbl->setText(QString("Pending custom skin (%1) — %2. Click Save to apply.")
                                         .arg(skinModelName(m_stagedModel), m_stagedInfoText));
        }
        return;
    }

    if (m_isEdit && m_state) {
        if (const auto* acc = m_state->accountRepository().findById(m_accountId)) {
            if (acc->hasCustomSkin() && QFileInfo::exists(acc->skinPath)) {
                m_skinStatusLbl->setText(QString("Active custom skin stored in managed storage (%1).")
                                             .arg(skinModelName(m_stagedModel)));
                return;
            }
        }
    }
    m_skinStatusLbl->setText("Using Minecraft's default skin. Import a valid 64×64 or 64×32 PNG to customize.");
}

void AccountSkinDialog::onImportPngClicked() {
    const QString chosen = QFileDialog::getOpenFileName(
        this, "Import Minecraft Skin PNG", QString(), "PNG Skin Images (*.png);;All Files (*)");
    if (chosen.isEmpty()) return;

    const auto val = LocalSkinService::validateAndNormalizeSkinPngFile(chosen);
    if (!val.ok) {
        QMessageBox::warning(this, "Invalid Minecraft Skin", val.errorMessage);
        return;
    }

    m_skinDirty = true;
    m_stagedResetToDefault = false;
    m_stagedPngBytes = val.normalizedPng64x64;
    m_stagedInfoText = val.wasLegacy64x32
                           ? QString("Imported legacy 64×32 PNG '%1' (converted to 64×64)").arg(QFileInfo(chosen).fileName())
                           : QString("Imported 64×64 PNG '%1'").arg(QFileInfo(chosen).fileName());
    m_preview->setSkinFromPngBytes(m_stagedPngBytes);
    updateSkinStatusText();
}

void AccountSkinDialog::onImportUrlClicked() {
    if (!m_state) return;
    if (m_state->isOfflineMode()) {
        QMessageBox::information(this, "Offline Mode", "Disable Offline Mode in Settings → Network or import a local PNG file instead.");
        return;
    }
    bool ok = false;
    const QString url = QInputDialog::getText(
        this, "Import Skin from HTTPS URL",
        "Enter a direct https:// URL to a 64×64 or 64×32 Minecraft skin PNG:",
        QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || url.isEmpty()) return;

    QString immErr;
    if (!m_state->localSkinService().fetchAndValidateSkinFromHttpsUrl(url, m_state->isOfflineMode(), &immErr)) {
        QMessageBox::warning(this, "Invalid Skin URL", immErr);
        return;
    }
    m_importUrlBtn->setEnabled(false);
    m_skinStatusLbl->setText("Downloading and validating PNG skin over HTTPS...");
}

void AccountSkinDialog::onUrlSkinReady(const SkinValidationResult& result) {
    m_importUrlBtn->setEnabled(true);
    if (!result.ok) {
        QMessageBox::warning(this, "Invalid Downloaded Skin", result.errorMessage);
        updateSkinStatusText();
        return;
    }
    m_skinDirty = true;
    m_stagedResetToDefault = false;
    m_stagedPngBytes = result.normalizedPng64x64;
    m_stagedInfoText = result.wasLegacy64x32
                           ? "Imported legacy 64×32 PNG from HTTPS URL (converted to 64×64)"
                           : "Imported 64×64 PNG from HTTPS URL";
    m_preview->setSkinFromPngBytes(m_stagedPngBytes);
    updateSkinStatusText();
}

void AccountSkinDialog::onUrlSkinFailed(const QString& err) {
    m_importUrlBtn->setEnabled(true);
    QMessageBox::warning(this, "Skin Download Failed", err);
    updateSkinStatusText();
}

void AccountSkinDialog::onResetSkinClicked() {
    m_skinDirty = true;
    m_stagedResetToDefault = true;
    m_stagedPngBytes.clear();
    m_stagedInfoText.clear();
    m_preview->clearToDefaultSkin();
    updateSkinStatusText();
}

void AccountSkinDialog::onSaveClicked() {
    if (!m_state) return;
    const QString uname = m_usernameEdit->text().trimmed();
    QString err;
    if (!AccountRepository::validateUsername(uname, &err)) {
        QMessageBox::warning(this, "Invalid Username", err);
        return;
    }
    const QString color = m_colorCombo->currentData().toString();

    QString targetId = m_accountId;
    if (m_isEdit) {
        if (!m_state->updateLocalAccount(targetId, uname, color, {}, &err)) {
            QMessageBox::warning(this, "Save Account Failed", err);
            return;
        }
    } else {
        targetId = m_state->addLocalAccount(uname, color, QString(), &err);
        if (targetId.isEmpty()) {
            QMessageBox::warning(this, "Create Account Failed", err);
            return;
        }
    }

    // Apply staged skin & model atomically!
    if (m_skinDirty) {
        if (m_stagedResetToDefault) {
            if (!m_state->localSkinService().resetAccountSkin(targetId, &err)) {
                QMessageBox::warning(this, "Reset Skin Failed", err);
                return;
            }
        } else if (!m_stagedPngBytes.isEmpty()) {
            if (!m_state->localSkinService().setAccountSkinFromBytes(targetId, m_stagedPngBytes, m_stagedModel, &err)) {
                QMessageBox::warning(this, "Save Skin Failed", err);
                return;
            }
        }
    } else {
        // Persist Classic/Slim model change even if texture PNG wasn't replaced
        m_state->localSkinService().setAccountSkinModel(targetId, m_stagedModel, &err);
    }

    m_savedAccountId = targetId;
    accept();
}

} // namespace hiko
