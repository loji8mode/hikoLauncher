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
    setWindowTitle(m_isEdit ? "Edit Local Account & Skin" : "Add Local Account & Skin");
    setMinimumSize(760, 520);
    resize(820, 560);

    if (m_state) {
        m_state->localSkinService().ensureDefaultSkinsCachedFromLocalJars();
    }

    if (existingAccount) {
        m_accountId = existingAccount->id;
        m_stagedSource = existingAccount->skinSource;
        m_stagedDefaultCharId = LocalSkinService::isValidDefaultCharacterId(existingAccount->defaultSkinId)
                                    ? existingAccount->defaultSkinId
                                    : QStringLiteral("steve");
        m_stagedModel = existingAccount->skinModel;
        m_existingCustomSkinPath = existingAccount->skinPath;
        if (m_stagedSource == AccountSkinSource::Custom && m_existingCustomSkinPath.trimmed().isEmpty()) {
            m_stagedSource = AccountSkinSource::AutoDefault;
        }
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

    // Main split: Left pixel-perfect 3D preview | Right account + default/custom skin controls
    auto* body = new QHBoxLayout();
    body->setSpacing(16);

    // Left panel: Interactive 3D preview + angle controls + Show Outer Layers
    auto* leftCol = new QVBoxLayout();
    leftCol->setSpacing(8);

    m_preview = new SkinPreviewWidget(this);
    m_preview->setMinimumSize(235, 310);
    leftCol->addWidget(m_preview, 1);

    auto* viewRow = new QHBoxLayout();
    viewRow->setSpacing(4);
    auto* frontBtn = new QPushButton("Front", this);
    auto* angleBtn = new QPushButton("3/4", this);
    auto* backBtn = new QPushButton("Back", this);
    connect(frontBtn, &QPushButton::clicked, this, [this]() { m_preview->setAngles(0.0, 6.0); });
    connect(angleBtn, &QPushButton::clicked, this, [this]() { m_preview->setAngles(-28.0, 10.0); });
    connect(backBtn, &QPushButton::clicked, this, [this]() { m_preview->setAngles(180.0, 8.0); });
    viewRow->addWidget(frontBtn);
    viewRow->addWidget(angleBtn);
    viewRow->addWidget(backBtn);
    leftCol->addLayout(viewRow);

    m_overlaysChk = new QCheckBox("Show Outer Layers (Hat / Jacket / Sleeves)", this);
    m_overlaysChk->setChecked(true);
    connect(m_overlaysChk, &QCheckBox::toggled, m_preview, &SkinPreviewWidget::setShowOverlays);
    leftCol->addWidget(m_overlaysChk);

    body->addLayout(leftCol, 4);

    // Right panel: Account identity + default/custom skin selection + honest visibility notice
    auto* rightCol = new QVBoxLayout();
    rightCol->setSpacing(10);

    auto* card = new QFrame(this);
    card->setObjectName("Card");
    auto* form = new QFormLayout(card);
    form->setContentsMargins(12, 12, 12, 12);
    form->setSpacing(9);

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

    m_sourceCombo = new QComboBox(card);
    m_sourceCombo->addItem("Automatic Default (Minecraft UUID)", static_cast<int>(AccountSkinSource::AutoDefault));
    m_sourceCombo->addItem("Standard Minecraft Character", static_cast<int>(AccountSkinSource::StandardDefault));
    m_sourceCombo->addItem("Custom PNG Skin", static_cast<int>(AccountSkinSource::Custom));
    for (int i = 0; i < m_sourceCombo->count(); ++i) {
        if (m_sourceCombo->itemData(i).toInt() == static_cast<int>(m_stagedSource)) {
            m_sourceCombo->setCurrentIndex(i);
            break;
        }
    }
    form->addRow("Skin Source:", m_sourceCombo);

    m_defaultCharCombo = new QComboBox(card);
    int charIdx = 0;
    const auto& chars = LocalSkinService::standardDefaultCharacters();
    for (int i = 0; i < chars.size(); ++i) {
        m_defaultCharCombo->addItem(chars[i].displayName, chars[i].id);
        if (chars[i].id == m_stagedDefaultCharId) charIdx = i;
    }
    m_defaultCharCombo->setCurrentIndex(charIdx);
    form->addRow("Default Character:", m_defaultCharCombo);

    m_modelCombo = new QComboBox(card);
    m_modelCombo->addItem("Classic (Wide — 4px arms)", static_cast<int>(SkinModel::Classic));
    m_modelCombo->addItem("Slim (3px arms)", static_cast<int>(SkinModel::Slim));
    m_modelCombo->setCurrentIndex(m_stagedModel == SkinModel::Slim ? 1 : 0);
    form->addRow("Arm Model:", m_modelCombo);

    rightCol->addWidget(card);

    // Skin import / default asset actions card
    auto* skinCard = new QFrame(this);
    skinCard->setObjectName("Card");
    auto* scLay = new QVBoxLayout(skinCard);
    scLay->setContentsMargins(12, 10, 12, 10);
    scLay->setSpacing(8);

    auto* scTitle = new QLabel("Skin Texture & Actions (64×64 Modern or 64×32 Legacy PNG)", skinCard);
    scTitle->setStyleSheet("font-weight: 600;");
    scLay->addWidget(scTitle);

    m_skinStatusLbl = new QLabel(skinCard);
    m_skinStatusLbl->setObjectName("SecondaryText");
    m_skinStatusLbl->setWordWrap(true);
    scLay->addWidget(m_skinStatusLbl);

    auto* skinBtns = new QHBoxLayout();
    skinBtns->setSpacing(6);
    m_importPngBtn = new QPushButton("Import PNG...", skinCard);
    m_importPngBtn->setObjectName("PrimaryBtn");
    m_importPngBtn->setToolTip("Import a local 64×64 modern or 64×32 legacy Minecraft skin PNG file");
    m_importUrlBtn = new QPushButton("Import URL...", skinCard);
    m_importUrlBtn->setToolTip("Download and validate a Minecraft skin PNG from a direct https:// URL");
    m_resetSkinBtn = new QPushButton("Reset Default", skinCard);
    m_resetSkinBtn->setToolTip("Reset to Minecraft's automatic UUID default skin");
    skinBtns->addWidget(m_importPngBtn);
    skinBtns->addWidget(m_importUrlBtn);
    skinBtns->addWidget(m_resetSkinBtn);
    scLay->addLayout(skinBtns);

    m_fetchDefaultsBtn = new QPushButton("Fetch Official Minecraft Default Skins", skinCard);
    m_fetchDefaultsBtn->setToolTip("Downloads official Minecraft client assets into shared storage and extracts all 9 authentic default skins (Wide & Slim).");
    scLay->addWidget(m_fetchDefaultsBtn);

    rightCol->addWidget(skinCard);

    // Honest in-game rendering & visibility notice
    auto* infoLbl = new QLabel(
        "<b>In-Game Skin Rendering & Visibility:</b><br>"
        "• Default character textures are extracted locally from official Minecraft client assets (never synthetic approximations).<br>"
        "• <b>Supported environments:</b> Fabric, Forge, and NeoForge profiles with open-source <i>CustomSkinLoader</i> (GPL-3.0-only, offline LocalSkin mode) render both imported custom skins and explicitly chosen default characters.<br>"
        "• <b>Vanilla profiles:</b> Use Minecraft's automatic UUID default skin natively; custom/overridden local skins require a mod loader.<br>"
        "• <b>Multiplayer visibility:</b> Guaranteed visible locally; other players on servers only see custom local skins with compatible skin support.",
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

    connect(m_usernameEdit, &QLineEdit::textChanged, this, [this]() {
        if (m_stagedSource == AccountSkinSource::AutoDefault) {
            refreshPreviewAndStatus();
        }
    });
    connect(m_sourceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &AccountSkinDialog::onSkinSourceChanged);
    connect(m_defaultCharCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &AccountSkinDialog::onDefaultCharChanged);
    connect(m_modelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &AccountSkinDialog::onSkinModelChanged);
    connect(m_importPngBtn, &QPushButton::clicked, this, &AccountSkinDialog::onImportPngClicked);
    connect(m_importUrlBtn, &QPushButton::clicked, this, &AccountSkinDialog::onImportUrlClicked);
    connect(m_resetSkinBtn, &QPushButton::clicked, this, &AccountSkinDialog::onResetSkinClicked);
    connect(m_fetchDefaultsBtn, &QPushButton::clicked, this, &AccountSkinDialog::onFetchDefaultSkinsClicked);
    connect(m_saveBtn, &QPushButton::clicked, this, &AccountSkinDialog::onSaveClicked);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    if (m_state) {
        connect(&m_state->localSkinService(), &LocalSkinService::urlSkinReady, this, &AccountSkinDialog::onUrlSkinReady);
        connect(&m_state->localSkinService(), &LocalSkinService::urlSkinFailed, this, &AccountSkinDialog::onUrlSkinFailed);
        connect(&m_state->localSkinService(), &LocalSkinService::defaultSkinsUpdated, this, &AccountSkinDialog::onDefaultSkinsUpdated);
        connect(&m_state->localSkinService(), &LocalSkinService::defaultSkinsFetchFailed, this, &AccountSkinDialog::onDefaultSkinsFetchFailed);
    }

    refreshPreviewAndStatus();
}

AccountSkinDialog::~AccountSkinDialog() {
    if (m_state) {
        m_state->localSkinService().cancelUrlFetch();
    }
}

QString AccountSkinDialog::activeMcVersionHint() const {
    if (!m_state) return {};
    if (const auto* prof = m_state->selectedTarget()) {
        return prof->mcVersion;
    }
    return {};
}

void AccountSkinDialog::onSkinSourceChanged() {
    m_stagedSource = static_cast<AccountSkinSource>(m_sourceCombo->currentData().toInt());
    if (m_stagedSource == AccountSkinSource::StandardDefault && !LocalSkinService::isValidDefaultCharacterId(m_stagedDefaultCharId)) {
        m_stagedDefaultCharId = QStringLiteral("steve");
    }
    refreshPreviewAndStatus();
}

void AccountSkinDialog::onDefaultCharChanged() {
    m_stagedDefaultCharId = m_defaultCharCombo->currentData().toString();
    if (m_stagedSource != AccountSkinSource::StandardDefault) {
        m_stagedSource = AccountSkinSource::StandardDefault;
        m_sourceCombo->blockSignals(true);
        for (int i = 0; i < m_sourceCombo->count(); ++i) {
            if (m_sourceCombo->itemData(i).toInt() == static_cast<int>(AccountSkinSource::StandardDefault)) {
                m_sourceCombo->setCurrentIndex(i);
                break;
            }
        }
        m_sourceCombo->blockSignals(false);
    }
    refreshPreviewAndStatus();
}

void AccountSkinDialog::onSkinModelChanged() {
    m_stagedModel = (m_modelCombo->currentData().toInt() == static_cast<int>(SkinModel::Slim))
                        ? SkinModel::Slim
                        : SkinModel::Classic;
    refreshPreviewAndStatus();
}

void AccountSkinDialog::refreshPreviewAndStatus() {
    const bool isStandard = (m_stagedSource == AccountSkinSource::StandardDefault);
    const bool isCustom = (m_stagedSource == AccountSkinSource::Custom);
    const bool isAuto = (m_stagedSource == AccountSkinSource::AutoDefault);

    m_defaultCharCombo->setEnabled(isStandard);
    m_modelCombo->setEnabled(!isAuto);

    const int cachedDefaults = m_state ? m_state->localSkinService().availableDefaultSkinCount() : 0;
    const bool needsDefaultFetch = (cachedDefaults < 18) && !isCustom;
    m_fetchDefaultsBtn->setVisible(needsDefaultFetch);
    if (m_state && m_state->localSkinService().isDefaultSkinFetchActive()) {
        m_fetchDefaultsBtn->setEnabled(false);
        m_fetchDefaultsBtn->setText("Fetching Official Minecraft Default Skins...");
    } else {
        m_fetchDefaultsBtn->setEnabled(true);
        m_fetchDefaultsBtn->setText(cachedDefaults > 0
                                        ? QString("Fetch Remaining Official Default Skins (%1/18 cached)").arg(cachedDefaults)
                                        : QStringLiteral("Fetch Official Minecraft Default Skins"));
    }

    if (isCustom) {
        m_preview->setSkinModel(m_stagedModel);
        if (m_customBytesDirty && !m_stagedPngBytes.isEmpty()) {
            m_preview->setSkinFromPngBytes(m_stagedPngBytes, "Custom Skin");
            m_skinStatusLbl->setText(QString("Pending custom skin (%1) — %2. Click Save to apply.")
                                         .arg(skinModelName(m_stagedModel), m_stagedInfoText));
        } else if (!m_existingCustomSkinPath.isEmpty() && QFileInfo::exists(m_existingCustomSkinPath)) {
            m_preview->setSkinFromFile(m_existingCustomSkinPath, "Custom Skin");
            m_skinStatusLbl->setText(QString("Active custom skin stored in managed storage (%1).")
                                         .arg(skinModelName(m_stagedModel)));
        } else {
            m_preview->setUnavailableTexture(
                "No custom PNG selected yet.\nClick 'Import Skin PNG...' or 'Import from URL...'.",
                "Custom Skin");
            m_skinStatusLbl->setText("Select a 64×64 or 64×32 PNG file or HTTPS URL, or choose a default Minecraft character above.");
        }
        return;
    }

    const QString uname = m_usernameEdit->text().trimmed();
    const QString mcVer = activeMcVersionHint();
    const auto eff = m_state
                         ? m_state->localSkinService().resolveDefaultSkinSelection(
                               m_stagedSource, uname, m_stagedDefaultCharId, m_stagedModel, mcVer)
                         : EffectiveAccountSkin{};

    // In Automatic Default mode, display the exact model computed from the account's UUID
    if (isAuto) {
        m_modelCombo->blockSignals(true);
        m_modelCombo->setCurrentIndex(eff.model == SkinModel::Slim ? 1 : 0);
        m_modelCombo->blockSignals(false);
    }

    m_preview->setSkinModel(eff.model);
    const QString cleanCap = isAuto
                                 ? QString("Auto: %1").arg(LocalSkinService::defaultCharacterDisplayName(eff.characterId))
                                 : LocalSkinService::defaultCharacterDisplayName(eff.characterId);
    if (eff.hasTextureFile) {
        m_preview->setSkinFromFile(eff.pngFilePath, cleanCap);
    } else {
        m_preview->setUnavailableTexture(
            "Authentic Minecraft default textures are not cached locally yet.\n"
            "Click 'Fetch Official Minecraft Default Skins' or install any Minecraft version.",
            cleanCap);
    }

    if (isAuto) {
        m_skinStatusLbl->setText(QString("Using Minecraft automatic UUID default: <b>%1</b>%2.")
                                     .arg(eff.displayLabel.toHtmlEscaped(),
                                          eff.hasTextureFile ? QString() : QStringLiteral(" (texture not cached yet)")));
    } else {
        m_skinStatusLbl->setText(QString("Selected standard Minecraft character: <b>%1</b>%2.")
                                     .arg(eff.displayLabel.toHtmlEscaped(),
                                          eff.hasTextureFile ? QString() : QStringLiteral(" (texture not cached yet)")));
    }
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

    m_stagedSource = AccountSkinSource::Custom;
    m_customBytesDirty = true;
    m_stagedPngBytes = val.normalizedPng64x64;
    m_stagedInfoText = val.wasLegacy64x32
                           ? QString("Imported legacy 64×32 PNG '%1' (converted to 64×64)").arg(QFileInfo(chosen).fileName())
                           : QString("Imported 64×64 PNG '%1'").arg(QFileInfo(chosen).fileName());

    m_sourceCombo->blockSignals(true);
    for (int i = 0; i < m_sourceCombo->count(); ++i) {
        if (m_sourceCombo->itemData(i).toInt() == static_cast<int>(AccountSkinSource::Custom)) {
            m_sourceCombo->setCurrentIndex(i);
            break;
        }
    }
    m_sourceCombo->blockSignals(false);
    refreshPreviewAndStatus();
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
        refreshPreviewAndStatus();
        return;
    }
    m_stagedSource = AccountSkinSource::Custom;
    m_customBytesDirty = true;
    m_stagedPngBytes = result.normalizedPng64x64;
    m_stagedInfoText = result.wasLegacy64x32
                           ? "Imported legacy 64×32 PNG from HTTPS URL (converted to 64×64)"
                           : "Imported 64×64 PNG from HTTPS URL";
    m_sourceCombo->blockSignals(true);
    for (int i = 0; i < m_sourceCombo->count(); ++i) {
        if (m_sourceCombo->itemData(i).toInt() == static_cast<int>(AccountSkinSource::Custom)) {
            m_sourceCombo->setCurrentIndex(i);
            break;
        }
    }
    m_sourceCombo->blockSignals(false);
    refreshPreviewAndStatus();
}

void AccountSkinDialog::onUrlSkinFailed(const QString& err) {
    m_importUrlBtn->setEnabled(true);
    QMessageBox::warning(this, "Skin Download Failed", err);
    refreshPreviewAndStatus();
}

void AccountSkinDialog::onResetSkinClicked() {
    m_stagedSource = AccountSkinSource::AutoDefault;
    m_customBytesDirty = false;
    m_stagedPngBytes.clear();
    m_stagedInfoText.clear();
    m_sourceCombo->blockSignals(true);
    for (int i = 0; i < m_sourceCombo->count(); ++i) {
        if (m_sourceCombo->itemData(i).toInt() == static_cast<int>(AccountSkinSource::AutoDefault)) {
            m_sourceCombo->setCurrentIndex(i);
            break;
        }
    }
    m_sourceCombo->blockSignals(false);
    refreshPreviewAndStatus();
}

void AccountSkinDialog::onFetchDefaultSkinsClicked() {
    if (!m_state) return;
    QString err;
    if (!m_state->localSkinService().acquireDefaultSkinsFromOfficialMinecraft(
            &m_state->versionService(), m_state->isOfflineMode(), &err)) {
        QMessageBox::warning(this, "Official Default Skins", err);
        return;
    }
    refreshPreviewAndStatus();
}

void AccountSkinDialog::onDefaultSkinsUpdated(int) {
    refreshPreviewAndStatus();
}

void AccountSkinDialog::onDefaultSkinsFetchFailed(const QString& err) {
    QMessageBox::warning(this, "Official Default Skins", err);
    refreshPreviewAndStatus();
}

void AccountSkinDialog::onSaveClicked() {
    if (!m_state) return;
    const QString uname = m_usernameEdit->text().trimmed();
    QString err;
    if (!AccountRepository::validateUsername(uname, &err)) {
        QMessageBox::warning(this, "Invalid Username", err);
        return;
    }
    if (m_stagedSource == AccountSkinSource::Custom && !m_customBytesDirty
        && (m_existingCustomSkinPath.isEmpty() || !QFileInfo::exists(m_existingCustomSkinPath))) {
        QMessageBox::warning(this, "No Custom Skin Imported",
                             "Import a valid 64×64 or 64×32 PNG skin first, or choose Automatic / Standard Minecraft Character.");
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

    // Apply staged skin selection atomically!
    if (m_stagedSource == AccountSkinSource::AutoDefault) {
        if (!m_state->localSkinService().resetAccountSkin(targetId, &err)) {
            QMessageBox::warning(this, "Reset Skin Failed", err);
            return;
        }
    } else if (m_stagedSource == AccountSkinSource::StandardDefault) {
        if (!m_state->localSkinService().setAccountStandardDefaultSkin(targetId, m_stagedDefaultCharId, m_stagedModel, &err)) {
            QMessageBox::warning(this, "Save Default Skin Failed", err);
            return;
        }
    } else if (m_stagedSource == AccountSkinSource::Custom) {
        if (m_customBytesDirty && !m_stagedPngBytes.isEmpty()) {
            if (!m_state->localSkinService().setAccountSkinFromBytes(targetId, m_stagedPngBytes, m_stagedModel, &err)) {
                QMessageBox::warning(this, "Save Skin Failed", err);
                return;
            }
        } else {
            if (!m_state->localSkinService().setAccountSkinModel(targetId, m_stagedModel, &err)) {
                QMessageBox::warning(this, "Save Skin Model Failed", err);
                return;
            }
        }
    }

    // Push updated skin/model/reset immediately to any running local servers with skin sync enabled (Milestone 5.0A)
    m_state->syncAccountSkinToRunningServers(targetId);

    m_savedAccountId = targetId;
    accept();
}

} // namespace hiko
