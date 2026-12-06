#pragma once

#include <QApplication>
#include <QString>

namespace hiko {
class AppState;
class MainWindow;
class ThemeManager;
}

// Milestone 4.2D two-process live verification harness:
// Phase 1 (--verify-m42-phase1 <outDir>):
//   - Measures GUI Visible Idle CPU/RSS, GUI Hidden Idle CPU/RSS, Supervisor Idle CPU/RSS.
//   - Installs & starts TWO simultaneous real dedicated servers (Vanilla 1.21.4 + Fabric 26.3) inside hikoServerSupervisor.
//   - Verifies /proc RSS & threads against independent Linux `ps`, runs real `/tick query` for TPS & MSPT,
//     measures Supervisor Active-Hosting CPU/RSS separately from Java, verifies 0 hidden graph repaints.
//   - Launches a real Vanilla 1.21.4 Minecraft client connected via Quick Play, verifies live player count 0 -> 1.
//   - Captures Dark/Light/1024x640 Monitoring, Background Settings, ZeroTier (redacted), Network Config, Share Invitation,
//     and Connect dialog screenshots.
//   - Completely EXITS GUI #1 while keeping hikoServerSupervisor, both servers, AND the live Minecraft client running!
// Phase 2 (--verify-m42-phase2 <outDir>):
//   - Brand-new hikoLauncher GUI #2 starts up, reconnects automatically to the existing supervisor,
//     verifies IDENTICAL server PIDs, IDENTICAL startTimeTicks, ADVANCED uptime, live client still connected (1 player!),
//     restored console history, running-server locks, sends live console commands, captures reconnected screenshot,
//     stops client (verifies player count 1 -> 0), gracefully stops both servers, verifies world persistence,
//     verifies stopped metrics clear cleanly, and shuts down supervisor!
void runVerifyM42Phase1(QApplication& app,
                        hiko::AppState& state,
                        hiko::MainWindow& win,
                        hiko::ThemeManager& themeManager,
                        const QString& outDir);

void runVerifyM42Phase2(QApplication& app,
                        hiko::AppState& state,
                        hiko::MainWindow& win,
                        hiko::ThemeManager& themeManager,
                        const QString& outDir);
