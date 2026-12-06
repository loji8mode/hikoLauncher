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

// Native Qt Widgets Local Account & Custom Skin Editor Dialog (§15-§21).
// Supports creating new local accounts and editing existing local accounts
// (username, avatar accent color, Classic/Slim model, PNG import, HTTPS URL import,
// interactive 3D rotatable preview, and Reset to Default Skin).
class AccountSkinDialog : public QDialog {
    Q_OBJECT
public:
    explicit AccountSkinDialog(AppState* state,
                               const Account* existingAccount = nullptr,
                               QWidget* parent = nullptr);
    ~AccountSkinDialog() override;

    QString savedAccountId() const { return m_savedAccountId; }

private slots:
    void onImportPngClicked();
    void onImportUrlClicked();
    void onResetSkinClicked();
    void onUrlSkinReady(const SkinValidationResult& result);
    void onUrlSkinFailed(const QString& err);
    void onSaveClicked();

private:
    void updateSkinStatusText();

    AppState* m_state = nullptr;
    bool m_isEdit = false;
    QString m_accountId;
    QString m_savedAccountId;

    // Staged skin edits (only committed on Save — Cancel discards cleanly!)
    bool m_skinDirty = false;
    bool m_stagedResetToDefault = false;
    QByteArray m_stagedPngBytes;
    QString m_stagedInfoText;
    SkinModel m_stagedModel = SkinModel::Classic;

    QLineEdit* m_usernameEdit = nullptr;
    QComboBox* m_colorCombo = nullptr;
    QComboBox* m_modelCombo = nullptr;
    SkinPreviewWidget* m_preview = nullptr;
    QCheckBox* m_overlaysChk = nullptr;
    QLabel* m_skinStatusLbl = nullptr;
    QPushButton* m_importPngBtn = nullptr;
    QPushButton* m_importUrlBtn = nullptr;
    QPushButton* m_resetSkinBtn = nullptr;
    QPushButton* m_saveBtn = nullptr;
};

} // namespace hiko
