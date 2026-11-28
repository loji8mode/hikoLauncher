#pragma once

#include "../core/AppState.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>

namespace hiko {

// Visual Minecraft version & instance selector popup inspired by TLauncher (§11)
class VersionSelectorPopup : public QDialog {
    Q_OBJECT
public:
    explicit VersionSelectorPopup(AppState* state, QWidget* parent = nullptr);

signals:
    void targetSelected(const QString& targetId);

private slots:
    void rebuildList();

private:
    AppState* m_state = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_loaderFilter = nullptr;
    QCheckBox* m_installedOnly = nullptr;
    QPushButton* m_chipAll = nullptr;
    QPushButton* m_chipInstances = nullptr;
    QPushButton* m_chipRelease = nullptr;
    QPushButton* m_chipModded = nullptr;
    QPushButton* m_chipSnapshot = nullptr;
    QPushButton* m_chipHistorical = nullptr;
    QListWidget* m_list = nullptr;
    QLabel* m_countLabel = nullptr;
};

} // namespace hiko
