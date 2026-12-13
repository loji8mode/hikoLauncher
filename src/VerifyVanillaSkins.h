#pragma once

#include <QApplication>
#include <QString>

namespace hiko {
class AppState;
class MainWindow;
class ThemeManager;
}

// v0.5.3 Experimental Vanilla Skin Support live in-game verification harness (§23, §24).
// Runs strictly against an isolated --data-dir inside a private Xvfb display; never modifies personal profiles.
void runVerifyVanillaSkins(QApplication& app,
                           hiko::AppState& state,
                           hiko::MainWindow& win,
                           hiko::ThemeManager& themeManager,
                           const QString& outDir);
