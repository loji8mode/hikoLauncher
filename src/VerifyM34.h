#pragma once

#include <QApplication>
#include <QString>

namespace hiko {
class AppState;
class MainWindow;
class ThemeManager;
}

void runVerifyM34(QApplication& app,
                  hiko::AppState& state,
                  hiko::MainWindow& win,
                  hiko::ThemeManager& themeManager,
                  const QString& outDir);
