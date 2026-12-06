#pragma once

#include "core/AppState.h"
#include "mainwindow/MainWindow.h"
#include "theme/ThemeManager.h"

#include <QApplication>
#include <QString>

void runVerifyM40ATray(QApplication& app,
                       hiko::AppState& state,
                       hiko::MainWindow& win,
                       hiko::ThemeManager& themeManager,
                       const QString& outDir,
                       bool expectNoTray = false);
