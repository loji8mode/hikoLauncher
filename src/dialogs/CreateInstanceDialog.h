#pragma once

#include "../core/AppState.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QSpinBox>

namespace hiko {

// §14 Complete Instance Creation Dialog
class CreateInstanceDialog : public QDialog {
    Q_OBJECT
public:
    explicit CreateInstanceDialog(AppState* state,
                                  const QString& presetTemplateId = QString(),
                                  QWidget* parent = nullptr);
    QString createdInstanceId() const { return m_createdId; }

private slots:
    void rebuildVersions();
    void updateLoaderVersions();

private:
    AppState* m_state = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QComboBox* m_iconCombo = nullptr;
    QComboBox* m_groupCombo = nullptr;
    QLineEdit* m_versionSearch = nullptr;
    QCheckBox* m_chkRelease = nullptr;
    QCheckBox* m_chkSnapshot = nullptr;
    QCheckBox* m_chkHistorical = nullptr;
    QListWidget* m_versionList = nullptr;

    QComboBox* m_loaderCombo = nullptr;
    QComboBox* m_loaderVersionCombo = nullptr;
    QComboBox* m_templateCombo = nullptr;
    QLineEdit* m_importPathEdit = nullptr;

    QCheckBox* m_globalJavaCheck = nullptr;
    QComboBox* m_javaCombo = nullptr;
    QCheckBox* m_globalMemCheck = nullptr;
    QSpinBox* m_minRamSpin = nullptr;
    QSpinBox* m_maxRamSpin = nullptr;

    QString m_createdId;
};

} // namespace hiko
