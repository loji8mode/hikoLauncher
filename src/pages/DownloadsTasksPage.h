#pragma once

#include "../core/AppState.h"
#include <QComboBox>
#include <QVBoxLayout>
#include <QWidget>

namespace hiko {

// §35 Unified Downloads & Task Management Page
class DownloadsTasksPage : public QWidget {
    Q_OBJECT
public:
    explicit DownloadsTasksPage(AppState* state, QWidget* parent = nullptr);

public slots:
    void rebuildTasks();

private:
    AppState* m_state = nullptr;
    QComboBox* m_stateFilter = nullptr;
    QVBoxLayout* m_cardsLay = nullptr;
};

} // namespace hiko
