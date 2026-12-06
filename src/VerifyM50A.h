#pragma once

#include <QApplication>
#include <QString>

namespace hiko {
class AppState;
class MainWindow;
class ThemeManager;
}

// Stage 5.0A mandatory live two-client mutual multiplayer skin synchronization
// verification harness (§11, §12).
void runVerifyM50AHost(QApplication& app,
                       hiko::AppState& state,
                       hiko::MainWindow& win,
                       hiko::ThemeManager& themeManager,
                       const QString& outDir);

void runVerifyM50APhase2(QApplication& app,
                         hiko::AppState& state,
                         hiko::MainWindow& win,
                         hiko::ThemeManager& themeManager,
                         const QString& outDir);
