#pragma once

#include <QApplication>
#include <QString>

namespace hiko {
class AppState;
class MainWindow;
class ThemeManager;
}

// Milestone 4.0D comprehensive live verification harness (--verify-m40d <outDir>).
// Must be run inside an isolated --data-dir and virtual Xvfb display; never touches user data or :0.
void runVerifyM40D(QApplication& app,
                   hiko::AppState& state,
                   hiko::MainWindow& win,
                   hiko::ThemeManager& themeManager,
                   const QString& outDir);
