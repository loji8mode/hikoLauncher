#pragma once

#include "../core/AppState.h"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace hiko {

// Real Application-Wide Download & Task Queue Dialog (v0.5.2 — §11).
// Connected strictly to TaskManager: displays only real active and recently completed
// operations (Minecraft files, Java runtimes, loaders, mods/content, dependencies,
// modpacks, dedicated server installs, backups/restores, launcher updates).
// Closing this window never cancels background tasks.
class DownloadsManagerDialog : public QDialog {
    Q_OBJECT
public:
    explicit DownloadsManagerDialog(AppState* state, QWidget* parent = nullptr);

private slots:
    void rebuildTasks();

private:
    AppState* m_state = nullptr;
    QComboBox* m_stateFilter = nullptr;
    QLabel* m_summaryLbl = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QVBoxLayout* m_cardsLay = nullptr;
};

} // namespace hiko
