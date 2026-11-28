#pragma once

#include "../core/AppState.h"
#include <QLabel>
#include <QProgressBar>
#include <QVBoxLayout>
#include <QWidget>

namespace hiko {

// §28, §29, §30, §31, §32, §33 Dedicated Local Minecraft Server Hosting Manager
class LocalServersPage : public QWidget {
    Q_OBJECT
public:
    explicit LocalServersPage(AppState* state, QWidget* parent = nullptr);

signals:
    void openServerPolicySettingsRequested();

public slots:
    void rebuildView();
    void openServerManager(const QString& serverId, int initialTab = 0);

private:
    AppState* m_state = nullptr;
    QLabel* m_policyLabel = nullptr;
    QLabel* m_resourceSummaryLbl = nullptr;
    QProgressBar* m_ramBar = nullptr;
    QVBoxLayout* m_cardsLay = nullptr;
};

} // namespace hiko
