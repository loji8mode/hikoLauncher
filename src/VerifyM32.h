#pragma once
#include <QString>
class QApplication;
namespace hiko { class AppState; class MainWindow; class ThemeManager; }
void runVerifyM32(QApplication& app, hiko::AppState& state, hiko::MainWindow& win,
                  hiko::ThemeManager& themeManager, const QString& outDir);
