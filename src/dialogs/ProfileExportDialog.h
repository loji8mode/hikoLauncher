#pragma once

#include "../core/AppState.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

namespace hiko {

// Native Qt 6 Profile Export Dialog (§14).
// Supports hikoLauncher Native Profile (.hikoprofile.zip) and Modrinth Modpack (.mrpack).
// Worlds are explicitly optional & excluded by default; credentials/secrets are never exported.
class ProfileExportDialog : public QDialog {
    Q_OBJECT
public:
    explicit ProfileExportDialog(AppState* state, const QString& profileId, QWidget* parent = nullptr);

    QString exportedPath() const { return m_exportedPath; }

private slots:
    void onFormatChanged(int idx);
    void onBrowseDestClicked();
    void onExportClicked();

private:
    AppState* m_state = nullptr;
    QString m_profileId;
    QString m_exportedPath;

    QComboBox* m_formatCombo = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QLineEdit* m_versionEdit = nullptr;
    QLineEdit* m_summaryEdit = nullptr;
    QLineEdit* m_destEdit = nullptr;

    QCheckBox* m_modsChk = nullptr;
    QCheckBox* m_rpChk = nullptr;
    QCheckBox* m_spChk = nullptr;
    QCheckBox* m_dpChk = nullptr;
    QCheckBox* m_cfgChk = nullptr;
    QCheckBox* m_mediaChk = nullptr;
    QCheckBox* m_worldsChk = nullptr;
    QCheckBox* m_unattrOverridesChk = nullptr;
    QLabel* m_formatHintLbl = nullptr;
};

} // namespace hiko
