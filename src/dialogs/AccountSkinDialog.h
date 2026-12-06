#pragma once

#include "../core/AppState.h"
#include "../core/LocalSkinService.h"
#include "../widgets/SkinPreviewWidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace hiko {

// Native Qt Widgets Local Account & Skin Editor Dialog (v0.3.4).
// Supports:
// - Automatic Minecraft default skin (derived from offline UUID & Minecraft version)
// - Explicit selection of all 9 official Minecraft default characters (Steve, Alex, Ari, Efe,
//   Kai, Makena, Noor, Sunny, Zuri) with Classic (4px) or Slim (3px) variants
// - Custom 64x64 / legacy 64x32 PNG import (local file or HTTPS URL)
// - Reset to Automatic Default Skin
// - Authentic pixel-perfect Z-buffered 3D rotatable preview with Front / 3/4 / Back & Outer Layers toggle
class AccountSkinDialog : public QDialog {
    Q_OBJECT
public:
    explicit AccountSkinDialog(AppState* state,
                               const Account* existingAccount = nullptr,
                               QWidget* parent = nullptr);
    ~AccountSkinDialog() override;

    QString savedAccountId() const { return m_savedAccountId; }
    SkinPreviewWidget* previewWidget() const { return m_preview; }

private slots:
    void onSkinSourceChanged();
    void onDefaultCharChanged();
    void onSkinModelChanged();
    void onImportPngClicked();
    void onImportUrlClicked();
    void onResetSkinClicked();
    void onFetchDefaultSkinsClicked();
    void onUrlSkinReady(const SkinValidationResult& result);
    void onUrlSkinFailed(const QString& err);
    void onDefaultSkinsUpdated(int count);
    void onDefaultSkinsFetchFailed(const QString& err);
    void onSaveClicked();

private:
    void refreshPreviewAndStatus();
    QString activeMcVersionHint() const;

    AppState* m_state = nullptr;
    bool m_isEdit = false;
    QString m_accountId;
    QString m_savedAccountId;
    QString m_existingCustomSkinPath;

    // Staged skin edits (only committed on Save — Cancel discards cleanly!)
    AccountSkinSource m_stagedSource = AccountSkinSource::AutoDefault;
    QString m_stagedDefaultCharId = QStringLiteral("steve");
    SkinModel m_stagedModel = SkinModel::Classic;
    bool m_customBytesDirty = false;
    QByteArray m_stagedPngBytes;
    QString m_stagedInfoText;

    QLineEdit* m_usernameEdit = nullptr;
    QComboBox* m_colorCombo = nullptr;
    QComboBox* m_sourceCombo = nullptr;
    QComboBox* m_defaultCharCombo = nullptr;
    QComboBox* m_modelCombo = nullptr;
    SkinPreviewWidget* m_preview = nullptr;
    QCheckBox* m_overlaysChk = nullptr;
    QLabel* m_skinStatusLbl = nullptr;
    QPushButton* m_importPngBtn = nullptr;
    QPushButton* m_importUrlBtn = nullptr;
    QPushButton* m_resetSkinBtn = nullptr;
    QPushButton* m_fetchDefaultsBtn = nullptr;
    QPushButton* m_saveBtn = nullptr;
};

} // namespace hiko
