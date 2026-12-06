#pragma once

#include <QApplication>
#include <QString>

namespace hiko {
class AppState;
class MainWindow;
class ThemeManager;
}

// Milestone 4.1D live real-mod classification, 4-loader mixed-profile server creation,
// real multiplayer connection, CPU visible-vs-hidden benchmark & GUI screenshot harness (--verify-m41 <outDir>).
void runVerifyM41(QApplication& app,
                  hiko::AppState& state,
                  hiko::MainWindow& win,
                  hiko::ThemeManager& themeManager,
                  const QString& outDir,
                  bool guiOnly = false);
