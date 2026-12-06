# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-06  
**Current Milestone:** Milestone 4.0 — Local Dedicated Server Management & Native System Tray Integration (`v0.4.0`)  
**Status:** Complete, Automated-Tested (**121 Suites + 180-File Benchmark**), Live End-to-End Verified on Arch Linux (**Real KohikoDE System Tray + Missing-Tray Fallback** and **6 Real Dedicated Servers + 5 Real Multiplayer Client Connections** across Vanilla `1.21.4`, World Import, Fabric `26.3`, Fabric `1.21.1`, Forge `1.20.1`, and NeoForge `1.21.1` under inherited `SIGCHLD=SIG_IGN`), Visually Inspected (**18 Screenshots** across KohikoDE Tray, Dark/Light/Narrow `1024×640` GUI, and Real In-Game Multiplayer), & Gitleaks-Audited — Ready for User Review Before Milestone 4.1

---

## 1. Verified Build & Automated Test Results

- **Environment:** Arch Linux, X11 (KohikoDE), AMD Ryzen 3 3200G (Radeon Vega 8 iGPU), 13.9 GB RAM
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake, Ninja, Qt 6.12.1 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` + OpenSSL TLS), `zlib`, `minizip`
- **Build Command:**
  ```bash
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4
  ```
- **Build Result:** Clean compilation — **0 errors, 0 warnings**
- **Test Command:**
  ```bash
  ctest --test-dir build --output-on-failure -V
  ```
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` — **121/121 automated suites passed, 0 runtime warnings**:
  - Suites 1–107: All Milestone 2.0–3.4 client persistence, accounts/skins, `SIGCHLD` guard, Java discovery/Adoptium, KohikoDE `DirectoryOpener`, Mojang metadata, `DownloadManager`, Vanilla/Fabric/Forge/NeoForge launching, nested Jar-in-Jar local content analysis, 180-archive benchmark, multi-provider browsing, dependency solver, journaled transactions, safe updates/pinning, modpacks, presets, authentic 9-character default skins, 3D Z-buffered skin preview, and Browse `Install Missing Dependencies` retained and passing.
  - Suites 108–112 (**Stage 4.0A — Native System Tray Policy**):
    - Suite 108: Auto-hide strictly on game start (never before), auto-restore on exit, crash/failure recovery.
    - Suite 109: Multi-game tracking (stays hidden until final game exits) & manual user restore/hide respect.
    - Suite 110: Disabled tray preferences & missing-tray safe `MinimizeFallback` + mid-session tray loss restore.
    - Suite 111: Persistent 5 tray settings round-trip in `settings.ini`.
    - Suite 112: Active-operation close/quit protection (games, dedicated servers, active transactions).
  - Suites 113–121 (**Stage 4.0B — Dedicated Server Core Architecture**):
    - Suite 113: Additive SQLite `v8 → v9` migration preserving existing accounts/skins/profiles/presets/pins, `ServerRepository` CRUD, rename without moving directory, deep duplicate without symlinks, metadata-only vs delete-files removal, interrupted-install journal recovery (never persisting stale `Running`).
    - Suite 114: Mojang `downloads.server` metadata parsing & official Fabric server launcher URL generation.
    - Suite 115: Round-trip `server.properties` preserving comments, ordering, and unknown keys; safe `127.0.0.1` + `online-mode=true` defaults; explicit EULA read/write.
    - Suite 116: `QTcpServer` live TCP port conflict detection without silently mutating configured ports.
    - Suite 117: World NBT inspection, multi-dimension detection, unsafe-downgrade detection (`1.21.4 → 1.20.1`), isolated world copy, and multi-dimension ZIP export.
    - Suite 118: Conservative profile-to-server mod/config copy analysis (client-only flagging, allowlisted relative paths, deep copy without modifying source client profile).
    - Suite 119: Independent server mod scan, add, enable/disable toggle, and remove.
    - Suite 120: Loader-specific structured `ServerLaunchCommand` generation (Vanilla `-jar server.jar nogui`, Fabric `-jar fabric-server-launch.jar nogui`, Forge/NeoForge `@unix_args.txt nogui`), Java selection, RAM headroom warnings, readiness parser (`Done (...)! For help`), and console command sanitization.
    - Suite 121: `ServerProcessManager` EULA block, duplicate-launch lock, running-server lock, interactive stdin/stdout echo, bounded `1,500`-line ring buffer, full disk log, graceful stop, and explicit force-kill.

---

## 2. Live Stage 4.0A System Tray Verification (Real KohikoDE `:0` + Headless `Xvfb`)

Executed using isolated `--data-dir` instances without modifying KohikoDE source/config or disturbing any user session (verified under inherited `SIGCHLD=SIG_IGN`):
- **Real KohikoDE (`--verify-tray`):** Confirmed `QSystemTrayIcon::isSystemTrayAvailable() == true`, hikoLauncher icon visible in KohikoDE's top-right system tray bar (`tray_02_kohiko_topbar_icon.png`), native context menu (`tray_03_context_menu.png`), launcher auto-hides from desktop & `wmctrl -l` strictly after Minecraft `QProcess::started` while tray icon remains active (`tray_04_hidden_during_gameplay_topbar.png`, `tray_05_context_menu_running_game.png`), restoring via tray keeps Minecraft running, normal exit restores launcher automatically, failed launch restores and exposes error, disabled tray settings keep launcher visible, and Settings → General displays all 5 persistent toggles + live diagnostic (`tray_01_settings_general.png`).
- **Missing-Tray Fallback (`--verify-tray-notray` in `Xvfb`):** Confirmed safe `MinimizeFallback` (never loses window when desktop tray is unavailable).

---

## 3. Live Stage 4.0D Dedicated Server & Real Multiplayer Matrix (`--verify-m40d`, 768.0 s, Exit Code 0)

All live tests were executed in completely isolated `--data-dir` temporary directories inside `xvfb-run` under inherited `SIGCHLD=SIG_IGN` (cleaned up afterward), **never modifying** `~/.minecraft`, `~/.tlauncher`, Prism Launcher, `~/.local/share/hikoLauncher-dev`, system Java, or `~/.config/kohiko/kohiko.conf`.

*Authentication note:* Production servers default to `online-mode=true` and `127.0.0.1` loopback binding. Because disposable local test accounts are offline accounts (Microsoft OAuth is scheduled for a future milestone), `online-mode=false` was configured strictly on the disposable `127.0.0.1` loopback test servers after verifying the `online-mode=true` default.

| Part | Dedicated Server & Client Scenario | Real Evidence Observed | Result |
|---|---|---|---|
| **1** | **Vanilla `1.21.4` Dedicated Server (From Scratch)** | Official Mojang `server.jar` installed (`5.3 s` cold / `0.13 s` warm cache); unaccepted EULA blocked launch; safe `127.0.0.1` + `online-mode=true` defaults verified; booted to `Done!` (`28.4 s`); live port conflict detected on `25571`; interactive console (`gamerule`, `time`, `seed`, `say`, `list`) verified; **real Vanilla `1.21.4` client joined `127.0.0.1:25571`** & captured in-game F2 screenshot (`m40_12_ingame_vanilla_multiplayer.png`); graceful `stop` exited `0`; unknown `server.properties` key preserved; restart confirmed persisted `doDaylightCycle=false` | **PASS** |
| **2** | **World Import & Strict SHA-1 Isolation (From Existing World)** | Inspected real `1.21.4` world (`level.dat`), triggered explicit `UNSAFE DOWNGRADE` warning for `1.21.4 → 1.20.1`, copied world into independent server, ran & mutated server copy, exported world to `.zip`, verified **all 22 client world files 100% SHA-1 identical** before & after | **PASS** |
| **3** | **Fabric `26.3` Dedicated Server + Mod + Real Client** | Official Fabric `26.3` server installed & booted (`28.4 s`) with Modrinth `ferritecore` loaded; **real Fabric `26.3` client joined `127.0.0.1:25572`**; graceful `stop` exited `0` | **PASS** |
| **4** | **Fabric `1.21.1` Server From Client Profile + Hash Isolation + Real Client** | Conservative profile analysis flagged client-only `Sodium` unchecked by default and copied 4 server files (`Fabric API`, `Balm`, `Waystones`, `config/hiko_test_sentinel.toml`); booted with `waystones`+`balm` loaded; **real Fabric `1.21.1` client joined `127.0.0.1:25573`** & captured in-game F2 screenshot (`m40_13_ingame_modded_multiplayer.png`); server mod toggle & config mutation verified **100% unchanged client profile SHA-1 hashes** | **PASS** |
| **5** | **Forge `1.20.1` Dedicated Server (Managed Java 17) + Real Client** | Auto-installed Managed Eclipse Temurin Java 17 into isolated `--data-dir`; executed real Forge `1.20.1-47.4.29` `--installServer` processors (`147.6 s`) producing `libraries/net/minecraftforge/forge/1.20.1-47.4.29/unix_args.txt`; booted (`77.1 s`) directly via `@unix_args.txt nogui` with `Waystones`+`Balm`; **real Forge `1.20.1` client joined `127.0.0.1:25574`**; graceful `stop` exited `0` | **PASS** |
| **6** | **NeoForge `1.21.1` Dedicated Server (Java 21) + Real Client** | Executed real NeoForge `21.1.268` `--installServer` processors (`26.8 s`) producing `libraries/net/neoforged/neoforge/21.1.268/unix_args.txt`; booted (`43.3 s`) directly via `@unix_args.txt nogui` with `Waystones`+`Balm`; **real NeoForge `1.21.1` client joined `127.0.0.1:25575`**; graceful `stop` exited `0` | **PASS** |

---

## 4. Measured Performance & Storage Metrics (`--verify-m40d`)

- **Launcher Idle RSS (Visible):** `~91.5 MB` (`91,484 KB`)
- **Launcher Hidden-to-Tray RSS:** `~91.6 MB` (`91,552 KB`, UI refresh timers suspended cleanly while process supervision remains active)
- **Peak End-of-Suite RSS (after 6 servers + 5 client launches):** `~243.4 MB` (console ring buffer strictly capped at `1,500` lines per server)
- **Dedicated Server Install Durations:** Vanilla `1.21.4` (`5.3 s` cold / `0.13 s` warm), Fabric `26.3` (`5.8 s` cold / `0.16 s` warm), NeoForge `1.21.1` (`26.8 s` with `--installServer`), Forge `1.20.1` (`147.6 s` with full `--installServer` deobfuscation/patching)
- **Dedicated Server Boot-to-Ready (`Done!`) Durations:** Vanilla `1.21.4` (`28.4 s`), Fabric `26.3` (`28.4 s`), NeoForge `1.21.1` (`43.3 s`), Forge `1.20.1` (`77.1 s`)
- **Leftover Server Staging Size After Full Run:** **`0 bytes`**

---

## 5. Bugs Caught & Fixed During Live Verification

1. **Warm-Cache Re-Entrant `installFinished` Signal (`ServerInstallerService.cpp`):** Cached Vanilla installs previously emitted `installFinished` synchronously before `startInstall()` returned. Fixed by dispatching installation steps via `QTimer::singleShot(0, ...)`.
2. **GUI Polish Items Caught by Visual Inspection (`LocalServersPage.cpp`, `CreateServerWizard.cpp`):** Fixed unescaped `"Java & Memory"` tab mnemonic (`"Java && Memory"`), improved dark-mode EULA hyperlink contrast (`#10B981`), split the Mods toolbar into two clean rows to prevent clipping, tightened header & left-pane button padding for `1024×640` narrow layouts, and formatted server list rows cleanly to two lines.

---

## 6. Known Remaining Limitations (Honest)

- **Online Authentication (`online-mode=true`):** Production dedicated servers default to `online-mode=true`; local offline accounts require `online-mode=false` on loopback (`127.0.0.1`) or trusted private LAN until Microsoft OAuth is implemented.
- **Profile-to-Server Mod Filtering:** Milestone 4.0 uses conservative client-only warnings (flagging known client-only rendering mods like Sodium unchecked by default) while leaving final selection to the user; comprehensive automatic provider-backed client-only filtering is planned for Milestone 4.1.
- **CurseForge Live API:** Remains unit-tested and ready once a personal API key is entered in **Settings → Content Sources**.
- **Scheduled for Milestone 4.1+:** ZeroTier/LAN remote sharing, UPnP/port forwarding, detached server hosting after launcher exit, live server CPU/RAM graphs, scheduled backups, and Microsoft OAuth.
