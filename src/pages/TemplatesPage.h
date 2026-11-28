#pragma once

#include "../core/AppState.h"
#include <QVBoxLayout>
#include <QWidget>

namespace hiko {

// §24 Reusable Content & Configuration Templates Page
class TemplatesPage : public QWidget {
    Q_OBJECT
public:
    explicit TemplatesPage(AppState* state, QWidget* parent = nullptr);

public slots:
    void rebuildCards();

private:
    AppState* m_state = nullptr;
    QVBoxLayout* m_cardsLay = nullptr;
};

} // namespace hiko
