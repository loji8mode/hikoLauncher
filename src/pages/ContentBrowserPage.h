#pragma once

#include "../core/AppState.h"
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QVBoxLayout>
#include <QWidget>

namespace hiko {

// §18, §19, §21, §22, §23 Unified Content Browser
class ContentBrowserPage : public QWidget {
    Q_OBJECT
public:
    explicit ContentBrowserPage(AppState* state, QWidget* parent = nullptr);

public slots:
    void rebuildCards();

private:
    AppState* m_state = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_typeCombo = nullptr;
    QComboBox* m_sourceCombo = nullptr;
    QComboBox* m_mcVerCombo = nullptr;
    QComboBox* m_loaderCombo = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QCheckBox* m_compatOnlyChk = nullptr;
    QLabel* m_statusLabel = nullptr;
    QVBoxLayout* m_cardsLay = nullptr;
};

} // namespace hiko
