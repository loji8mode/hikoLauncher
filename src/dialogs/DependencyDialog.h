#pragma once

#include "../core/AppState.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QListWidget>

namespace hiko {

// §22 Dependency Resolution & Compatibility Preview Dialog (Mock)
class DependencyDialog : public QDialog {
    Q_OBJECT
public:
    explicit DependencyDialog(const ContentProject& project,
                              const LaunchTarget* target,
                              QWidget* parent = nullptr);
    QString selectedVersion() const;

private:
    QComboBox* m_versionCombo = nullptr;
    QLabel* m_summaryLabel = nullptr;
};

// §23 Bulk Content Installation Target Dialog
class BulkInstallDialog : public QDialog {
    Q_OBJECT
public:
    explicit BulkInstallDialog(const ContentProject& project,
                               AppState* state,
                               QWidget* parent = nullptr);
    QStringList selectedTargetNames() const;

private slots:
    void updateSummary();

private:
    ContentProject m_project;
    AppState* m_state = nullptr;
    QListWidget* m_targetList = nullptr;
    QLabel* m_summaryLbl = nullptr;
};

} // namespace hiko
