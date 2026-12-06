# hikoLauncher — Development Status (`DEVELOPMENT_STATUS.md`)

**Date:** 2026-12-07  
**Current Milestone:** Milestone 4.2 — ZeroTier Networking, Persistent Background Hosting & Real-Time Resource Monitoring (`v0.4.2`)  
**Status:** Complete, Automated-Tested (**150 Suites + 180-File & 50/100/250/500-Mod Benchmarks**), Live Two-Process Verified on Arch Linux (Real Simultaneous **Vanilla `1.21.4` + Fabric `26.3`** Background Servers + Live Connected Minecraft Client Surviving Complete GUI Exit + Fresh GUI #2 Reconnection, Independent `ps` RSS Cross-Check, Separate GUI vs Supervisor CPU/RSS Benchmarks, Non-Destructive ZeroTier Host Inspection, and `0` Hidden Graph Repaints under Inherited `SIGCHLD=SIG_IGN`), Visually Inspected (**9 Polished & Privacy-Redacted Screenshots**), Independent Source-Archive Clean-Build Verified, & Gitleaks-Audited — Ready for User Review Before Milestone 5.0

---

## 1. Verified Build & Automated Test Results

- **Environment:** Arch Linux, X11 (KohikoDE), AMD Ryzen 3 3200G (4 cores / 4 threads, Radeon Vega 8 iGPU), 16 GB RAM (`13.9 GB` usable after iGPU reservation)
- **Toolchain:** GCC 16.2.1 (`-std=c++20 -Wall -Wextra`), CMake, Ninja, Qt 6.12.1 (`Core`, `Gui`, `Widgets`, `Svg`, `Sql`, `Network` + OpenSSL TLS), `zlib`, `minizip`
- **Executables Built:**
  - `build/hikoLauncher` — Native Qt 6 Widgets desktop launcher
  - `build/hikoServerSupervisor` — Headless native C++20 background server supervisor (`ldd` verified: **zero** `Qt6Widgets`, `Qt6Gui`, or `libX11` dependencies)
- **Build Command:**
  ```bash
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j4
  ```
- **Build Result:** Clean compilation — **0 errors, 0 warnings** (also independently verified by extracting `archives/hikoLauncher-milestone4.2-src.tar.gz` into a clean temporary directory and running full configure + build + `ctest`)
- **Test Command:**
  ```bash
  ctest --test-dir build --output-on-failure -V
  ```
- **Test Result:** `1/1 Test #1: hiko_models_test — Passed` — **150/150 automated suites passed, 0 runtime warnings**:
  - Suites 1–133: All Milestone 2.0–4.1 client, accounts/skins, `SIGCHLD`, Java, Mojang/Fabric/Forge/NeoForge, local content, multi-provider browsing, dependency solver, transactions, updates/pins, modpacks, presets, 3D skin preview, tray visibility policy, dedicated server hosting, and evidence-based server mod classification suites retained and passing.
  - Suites 134–138 (**Stage 4.2A — Real-Time Server Resource Monitoring**):
    - Suite 134: Linux `/proc/<pid>/stat` & `/proc/<pid>/status` parsing, child process aggregation, PID-reuse protection via `startTimeTicks`, exact Process Core CPU % vs Host Total CPU % calculation, and Process RSS vs `-Xmx` separation.
    - Suite 135: Player join/leave/max-players log parsing, non-intrusive Minecraft SLP status ping parsing, explicit `/tick query` TPS/MSPT parsing, and honest `Unavailable` distinction when unmeasured.
    - Suite 136: Bounded 1-hour (`3,600`-point) ring-buffer retention and window slicing (`1m / 5m / 15m / 1h`).
    - Suite 137: Debounced resource warning evaluation (sustained CPU, low available RAM, excessive heap allocation, low TPS / high MSPT when measured, low disk space, simultaneous client+server memory pressure).
    - Suite 138: Live process monitoring end-to-end against real spawned Linux processes + clean zeroing on stop.
  - Suites 139–144 (**Stage 4.2B — Persistent Background Hosting & Supervisor IPC**):
    - Suite 139: `ServerSupervisorProtocol` bounded (`≤1 MiB`) versioned JSON framing, malformed/oversized frame rejection, and strict command allowlist.
    - Suite 140: Local Unix-domain socket directory (`0700`), socket permissions (`0600`), and Linux `SO_PEERCRED` same-user UID verification.
    - Suite 141: Single-supervisor lock enforcement preventing duplicate supervisors per `--data-dir`.
    - Suite 142: Real headless `hikoServerSupervisor` spawn, `ServerProcessManager` delegation, live console/metrics streaming, and idle shutdown.
    - Suite 143: Complete client disconnect + fresh second `ServerSupervisorClient` reconnection restoring running server state, PID, `startTimeTicks`, uptime, logs, and metrics history.
    - Suite 144: `BackgroundHostingPreferences` settings persistence and exit policy behavior.
  - Suites 145–150 (**Stage 4.2C — ZeroTier Integration & Safe Server Networking**):
    - Suite 145: Additive SQLite **Schema v9 → v10** migration (`network_mode`, `zerotier_network_id`, `zerotier_interface`) preserving all prior servers, accounts, skins, and profiles.
    - Suite 146: `ZeroTierService` CLI JSON parsing (`listnetworks -j` / `info -j`), permission-denied Arch Linux `0600 authtoken.secret` classification, read-only `identity.public` parsing, and 16-hex network ID validation.
    - Suite 147: Localhost, LAN, ZeroTier, and Manual bind address resolution + strict refusal of silent `0.0.0.0` fallback when a ZeroTier/LAN IP disappears.
    - Suite 148: `online-mode=false` safety warnings when hosting beyond localhost + running-server network/Leave warnings.
    - Suite 149: Secret-free `ServerInvitationDialog` text generation (verifying zero tokens/private keys/paths leaked).
    - Suite 150: `ConnectToServerDialog` advisory compatibility wiring & Quick Play support.

---

## 2. Live Stage 4.2D Two-Process Persistent Hosting, Monitoring & ZeroTier Verification (`Exit Code 0`)

Executed in completely isolated `--data-dir` temporary storage under inherited `SIGCHLD=SIG_IGN` (cleaned up afterward), **never modifying** `~/.minecraft`, `~/.tlauncher`, Prism Launcher, `~/.local/share/hikoLauncher-dev`, system Java, KohikoDE configuration, or the user's ZeroTier memberships.

### 2.1 Non-Destructive Real Host ZeroTier Discovery (Arch Linux)
- Detected `/usr/bin/zerotier-cli` (`cliInstalled=1`), `/usr/bin/zerotier-one` (`daemonInstalled=1`), active `zerotier-one.service` (`serviceRunning=1`).
- Accurately detected Arch Linux's `0600 zerotier-one:zerotier-one` protection on `/var/lib/zerotier-one/authtoken.secret` (`availability='Running (CLI Requires Elevation)'`, `cliPermDenied=1`) **without weakening permissions, reading `authtoken.secret`, running `sudo`, or touching any existing network memberships**.
- Read Node ID read-only from `0644 /var/lib/zerotier-one/identity.public` and discovered live `zt*` virtual interfaces (`ztInterfaces=2`) plus real LAN interface (`lanInterfaces=1`) via `QNetworkInterface`.

### 2.2 Separate GUI vs Supervisor Performance Benchmarks (`2.0s–2.5s` Linux `/proc` Windows)

| Process & Workload | Measured Host CPU % | Measured Core CPU % | Resident Memory (RSS) |
|---|---|---|---|
| **`hikoLauncher` GUI (Visible Idle)** | **`0.00%`** | `0.00%` | `97,108 KB` (`94.8 MB`) |
| **`hikoLauncher` GUI (Hidden / Suspended)** | **`0.00%`** | `0.00%` | `97,108 KB` (`94.8 MB`) |
| **`hikoServerSupervisor` (Idle, 0 servers)** | **`0.00%`** | `0.00%` | `26,416 KB` (`25.8 MB`) |
| **`hikoServerSupervisor` (Active, hosting 2 live MC servers)** | **`0.00%`** *(≤0.11% across runs)* | `0.00%` *(≤0.42% across runs)* | `27,332 KB` (`26.7 MB`) |

- **Hidden GUI Repaint Verification:** `ServerResourceGraphWidget` (CPU graph) performed exactly **`0` `paintEvent`s** over a `2.5 s` active-server monitoring window while hidden/suspended.

### 2.3 Simultaneous Background Servers, Independent `ps` Cross-Check & Real Two-Process Reconnection

| Verification Check | Observed Live Result | Status |
|---|---|---|
| **Simultaneous Vanilla `1.21.4` Server** | `PID=489827`, `5.3% host / 21.0% core`, `RSS=743.8 MiB (-Xmx 1024 MiB)`, `41` threads, explicit `/tick query` = **`20.0 TPS` / `10.8 ms/tick`** | **PASS** |
| **Simultaneous Fabric `26.3` Server** | `PID=489829`, `0.8% host / 3.0% core`, `RSS=796.5 MiB (-Xmx 1024 MiB)`, `41` threads, explicit `/tick query` = **`20.0 TPS` / `3.6 ms/tick`** | **PASS** |
| **Independent Linux `ps` Cross-Check** | `ps -p 489827 -o rss=,nlwp=` reported **`743.9 MiB` / `41` threads** vs `ServerMetricsService` **`743.8 MiB` / `41` threads** (**`0.0%` difference**) | **PASS** |
| **Real Vanilla `1.21.4` Client Join** | Client (`PID=492853`) connected live into background Vanilla server; live monitoring updated **`0 → 1 / 5` (`HikoM42Player`)** | **PASS** |
| **Complete GUI #1 Exit + OS Survival Proof** | GUI #1 (`PID=489359`) executed `Keep Servers Running & Exit` and terminated; external Python check verified `kill -0 489359` FAILED (GUI #1 dead) while `hikoServerSupervisor` (`489545`), Vanilla (`489827`), Fabric `26.3` (`489829`), and Live Client (`492853`) **ALL SURVIVED** | **PASS** |
| **Fresh GUI #2 Reconnection** | Brand-new `hikoLauncher` (`PID=493613`) launched, auto-connected to Supervisor `489545`, restored identical PIDs (`489827`, `489829`), advancing uptime (`162s → 169s`), graph history, console history, running locks, and confirmed live client still connected (`players=1`, `clientAlive=1`) | **PASS** |
| **Post-Reconnection Control & Graceful Stop** | Delivered live console commands to **both** reconnected servers, observed player count drop **`1 → 0`** upon client exit, gracefully stopped both servers with verified `world/level.dat` persistence, confirmed stopped metrics cleared to `0`, and cleanly stopped idle supervisor | **PASS** |

---

## 3. Visual Polish Fixes Caught During Screenshot Inspection

Visual inspection of all 9 Stage 4.2D screenshots (`m42_01..09.png`) caught and fixed 4 UI & privacy details before final checkpointing:
1. **Unescaped Mnemonic (`SettingsPage.cpp`):** `"Work Offline (use cached Minecraft version & mod metadata...)"` rendered `& mod` as `_mod` → escaped to `&&`.
2. **Reactive Supervisor Status (`SettingsPage.cpp`):** Wired `Supervisor Status` label to update live on `AppState::serversChanged` (showing `Connected • PID <N> (2 active server(s))`).
3. **ZeroTier Action Buttons Visibility (`SettingsPage.cpp`):** Adjusted `ztTable` max height (`130 px`) so `Join Network...`, `Copy Network ID`, `Copy Assigned IP`, and `Leave Selected...` remain immediately visible without scrolling.
4. **Compact Header/Graph Layout & Privacy Redaction (`LocalServersPage.cpp`, `ServerResourceGraphWidget.h`, `VerifyM42.cpp`):** Tightened header button padding (`Force`, `Copy`) and graph minimum hints, and cleanly redacted the host Node ID, local `zt*` interface names/IPs, and LAN IP in `m42_03_settings_zerotier_network.png`.

---

## 4. Known Remaining Limitations (Honest)

- **Remote Second-Peer ZeroTier Multiplayer (Explicitly Unverified):** Non-destructive ZeroTier detection, Arch Linux `0600 authtoken.secret` permission handling, live `zt*` interface discovery, strict bind validation, and secret-free invitations were verified locally. **A live multiplayer join from a remote second peer over an authorized test ZeroTier network was NOT executed** because no authorized test ZeroTier network and second remote machine were available without modifying the user's personal ZeroTier memberships.
- **Persistent Hosting Session Scope:** `hikoServerSupervisor` runs strictly inside the current Linux user session without root privileges or silent `loginctl enable-linger` changes. Closing or exiting `hikoLauncher` keeps dedicated servers running; logging out of the Linux desktop session or rebooting the machine terminates user-session processes.
- **Live JVM Heap vs Process RSS:** Linux `/proc` accurately reports OS Process Resident Set Size (RSS) and configured `-Xms`/`-Xmx` bounds, not internal live JVM Eden/Old-Gen heap occupancy (which would require JMX/JVMTI instrumentation that hikoLauncher intentionally does not enable silently). The UI explicitly labels Process RSS separately from `-Xmx`.
- **TPS/MSPT Without `/tick query`:** Modern Minecraft (`1.20.3+`) supports explicit user-triggered `/tick query`. Older versions or servers where `/tick query` is unavailable honestly display `Unavailable` rather than fabricated tick rates.
- **Forge/NeoForge Background Hosting:** Forge `1.20.1` and NeoForge `1.21.1` server invocation (`@unix_args.txt nogui`) executes through the exact same `ServerProcessManager` owned by `hikoServerSupervisor` (already live-verified across all 4 loaders in Milestones 4.0 and 4.1; Stage 4.2D live two-process testing focused on simultaneous Vanilla `1.21.4` + Fabric `26.3`).
- **Scheduled for Milestone 5.0+:** Microsoft OAuth device-code sign-in, scheduled world/server backups, player management UI (`ops`/`whitelist`/`bans`), and CurseForge live API verification once personal API access is configured.
