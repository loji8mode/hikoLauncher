#pragma once

#include "../core/AppState.h"
#include <QDialog>
#include <QListWidget>

namespace hiko {

// §25 Account Management Dialog (Local offline + Mock Microsoft)
class AccountManagerDialog : public QDialog {
    Q_OBJECT
public:
    explicit AccountManagerDialog(AppState* state, QWidget* parent = nullptr);

private slots:
    void rebuildList();

private:
    QString selectedAccountId() const;
    AppState* m_state = nullptr;
    QListWidget* m_list = nullptr;
};

} // namespace hiko
