#pragma once

#include "../core/AppState.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>

namespace hiko {

// Real Persistent Profile Creation Dialog (§8, §10, §11, §14)
class CreateInstanceDialog : public QDialog {
    Q_OBJECT
public:
    explicit CreateInstanceDialog(AppState* state,
                                  const QString& presetTemplateId = QString(),
                                  bool selectAsLaunchTarget = true,
                                  QWidget* parent = nullptr);
    QString createdInstanceId() const { return m_createdId; }

private slots:
    void rebuildVersions();
    void updateMetadataStatus();
    void updateLoaderVersions();
    void applyLoaderQueryResult(LoaderType loader, const QString& mcVersion, const LoaderVersionQueryResult& result);
    void refreshVisualPreviews();

private:
    AppState* m_state = nullptr;
    bool m_selectAsLaunchTarget = true;

    QComboBox* m_modeCombo = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QComboBox* m_iconCombo = nullptr;
    QString m_customIconSourcePath;
    QLabel* m_iconPreview = nullptr;

    QComboBox* m_coverCombo = nullptr;
    QString m_customCoverSourcePath;
    QLabel* m_coverPreview = nullptr;

    // Real Mojang Version Metadata Controls
    QLabel* m_metaStatusLbl = nullptr;
    QPushButton* m_refreshMetaBtn = nullptr;
    QLineEdit* m_versionSearch = nullptr;
    QCheckBox* m_chkRelease = nullptr;
    QCheckBox* m_chkSnapshot = nullptr;
    QCheckBox* m_chkHistorical = nullptr;
    QListWidget* m_versionList = nullptr;

    QComboBox* m_loaderCombo = nullptr;
    QComboBox* m_loaderVersionCombo = nullptr;
    QPushButton* m_refreshLoaderBtn = nullptr;
    QLabel* m_loaderStatusLbl = nullptr;
    QComboBox* m_duplicateCombo = nullptr;

    QCheckBox* m_globalJavaCheck = nullptr;
    QComboBox* m_javaCombo = nullptr;
    QCheckBox* m_globalMemCheck = nullptr;
    QSpinBox* m_minRamSpin = nullptr;
    QSpinBox* m_maxRamSpin = nullptr;

    QString m_createdId;
};

} // namespace hiko
