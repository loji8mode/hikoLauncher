#pragma once

#include "../core/AppState.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QStackedWidget>

namespace hiko {

// §29 Complete Local Server Creation Wizard
class CreateServerWizard : public QDialog {
    Q_OBJECT
public:
    explicit CreateServerWizard(AppState* state,
                                int initialSourceIndex = 0,
                                const QString& presetInstanceOrWorld = QString(),
                                QWidget* parent = nullptr);
    QString createdServerId() const { return m_createdId; }

private slots:
    void updateStepUi();
    void updateSummary();

private:
    AppState* m_state = nullptr;
    QStackedWidget* m_stack = nullptr;
    QLabel* m_stepTitle = nullptr;
    QPushButton* m_backBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;

    // Step 1: Creation Source & Identity
    QComboBox* m_sourceCombo = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QComboBox* m_sourceInstanceCombo = nullptr;
    QComboBox* m_sourceWorldCombo = nullptr;
    QLineEdit* m_importDirEdit = nullptr;
    QComboBox* m_mcVersionCombo = nullptr;
    QComboBox* m_loaderCombo = nullptr;
    QLineEdit* m_loaderVerEdit = nullptr;
    QLabel* m_modAnalysisStatus = nullptr;

    // Step 2: Resources, Networking & Properties
    QComboBox* m_javaCombo = nullptr;
    QSpinBox* m_ramSpin = nullptr;
    QSpinBox* m_portSpin = nullptr;
    QSpinBox* m_maxPlayersSpin = nullptr;
    QComboBox* m_netModeCombo = nullptr;
    QLineEdit* m_motdEdit = nullptr;
    QComboBox* m_difficultyCombo = nullptr;
    QCheckBox* m_onlineModeChk = nullptr;
    QCheckBox* m_whitelistChk = nullptr;

    // Step 3: EULA Review & Preparation Summary
    QCheckBox* m_eulaAcceptChk = nullptr;
    QLabel* m_summaryLbl = nullptr;

    QVector<ModItem> m_stagedMods;
    QString m_createdId;
};

} // namespace hiko
