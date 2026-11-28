#pragma once

#include "../core/AppState.h"
#include <QComboBox>
#include <QGridLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QStackedWidget>
#include <QTableWidget>
#include <QWidget>

namespace hiko {

// §13 Dedicated Instance Management Page (Grid + List Views, Grouping, Context Menus)
class InstancesPage : public QWidget {
    Q_OBJECT
public:
    explicit InstancesPage(AppState* state, QWidget* parent = nullptr);

public slots:
    void rebuildView();

private:
    void showInstanceMenu(const QString& targetId, const QPoint& globalPos);

    AppState* m_state = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_loaderFilter = nullptr;
    QComboBox* m_groupFilter = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QPushButton* m_gridBtn = nullptr;
    QPushButton* m_listBtn = nullptr;

    QStackedWidget* m_viewStack = nullptr;
    QWidget* m_gridContainer = nullptr;
    QGridLayout* m_gridLay = nullptr;
    QTableWidget* m_listTable = nullptr;
};

} // namespace hiko
