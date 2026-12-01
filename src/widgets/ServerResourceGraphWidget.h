#pragma once

#include "../core/AppState.h"
#include <QWidget>

namespace hiko {

// Live-updating dual-series graph showing resource usage attributable specifically
// to running Minecraft Local Servers (CPU in green, RAM in pink).
class ServerResourceGraphWidget : public QWidget {
    Q_OBJECT
public:
    explicit ServerResourceGraphWidget(AppState* state, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;
    QSize sizeHint() const override { return {460, 128}; }

private:
    AppState* m_state = nullptr;
};

} // namespace hiko
