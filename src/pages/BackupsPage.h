#pragma once

#include "../core/AppState.h"
#include <QComboBox>
#include <QLabel>
#include <QTableWidget>
#include <QWidget>

namespace hiko {

// §36 Backup & Recovery Management Page
class BackupsPage : public QWidget {
    Q_OBJECT
public:
    explicit BackupsPage(AppState* state, QWidget* parent = nullptr);

public slots:
    void rebuildTable();

private:
    const BackupItem* selectedBackup() const;

    AppState* m_state = nullptr;
    QComboBox* m_typeFilter = nullptr;
    QLabel* m_policySummary = nullptr;
    QTableWidget* m_table = nullptr;
};

} // namespace hiko
