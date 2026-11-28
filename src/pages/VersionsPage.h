#pragma once

#include "../core/AppState.h"
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QWidget>

namespace hiko {

// §11 & §12 Dedicated Minecraft Version Management Page
class VersionsPage : public QWidget {
    Q_OBJECT
public:
    explicit VersionsPage(AppState* state, QWidget* parent = nullptr);

public slots:
    void rebuildTable();

private:
    QString currentTargetId() const;
    void openEditorForSelected(int section);

    AppState* m_state = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_categoryFilter = nullptr;
    QComboBox* m_loaderFilter = nullptr;
    QCheckBox* m_installedOnly = nullptr;
    QTableWidget* m_table = nullptr;
};

} // namespace hiko
