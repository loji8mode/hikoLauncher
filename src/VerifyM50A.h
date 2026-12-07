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

// Stage 5.0F live real-world Minecraft server backup (save-off/save-all flush/save-on)
// + non-destructive restore into independent server + live in-world progress verification
// + v0.5.0 GUI screenshot capture (§17, §34).
void runVerifyM50F(QApplication& app,
                   hiko::AppState& state,
                   hiko::MainWindow& win,
                   hiko::ThemeManager& themeManager,
                   const QString& outDir);

// Stage 5.1F high-resolution privacy-redacted v0.5.2 GUI screenshot capture for release & website.
void runCaptureV051Screenshots(QApplication& app,
                               hiko::AppState& state,
                               hiko::MainWindow& win,
                               hiko::ThemeManager& themeManager,
                               const QString& outDir);
