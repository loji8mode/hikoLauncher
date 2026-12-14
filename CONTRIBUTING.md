# Contributing to hikoLauncher

Thank you for your interest in contributing to **hikoLauncher** (`GPL-3.0-only`).

## Architecture & Engineering Rules

1. **Strict Headless Core Boundary:** `hiko_core` (`src/core/`) and `hikoServerSupervisor` (`src/supervisor/`) MUST remain completely free of `Qt6::Widgets`, `Qt6::Gui`, and `X11` dependencies.
2. **Official Account & Ownership Enforcement:** The primary public edition (`org.hikolauncher.hikoLauncher`) strictly requires genuine Microsoft authentication and verified Minecraft Java Edition ownership to launch Minecraft. Do not add offline/local account creation, client secrets, `-Dminecraft.api.*` overrides, or any settings flag, environment variable, or CLI bypass.
3. **Zero Shell Execution:** Always launch external tools via structured `QProcess` program + `QStringList` argument vectors and `ProcessSignalGuard::cleanChildEnvironment()`. Never use `system()`, `popen()`, or `/bin/sh -c` with user-controlled strings.
4. **Parameterized SQLite Only:** Use bound parameters (`QSqlQuery::prepare` / `addBindValue`) for all SQL queries and strictly additive transactional migrations in [`Database.cpp`](src/core/Database.cpp). Never silently delete or overwrite user data during migrations.
5. **License & Attribution:** All contributions are licensed under `GPL-3.0-only`. Preserve Prism Launcher / MultiMC attribution and GPL notices. Never embed third-party API secrets, copyrighted Mojang/Microsoft assets, or proprietary binaries.
6. **Security & Verification:** Changes to authentication, credential storage, launch builders, parsers, networking, IPC, backups, skins, or updater code must include regression tests in [`tests/test_models.cpp`](tests/test_models.cpp) and pass under both GCC and Clang AddressSanitizer + UndefinedBehaviorSanitizer.

## Building & Testing Locally

### Dependencies (Arch Linux)
```bash
sudo pacman -S --needed cmake ninja pkgconf qt6-base qt6-svg zlib minizip openssl libxml2 libsecret
```

### Dependencies (Ubuntu / Debian)
```bash
sudo apt install build-essential cmake ninja-build pkg-config \
  qt6-base-dev qt6-svg-dev libqt6sql6-sqlite libssl-dev zlib1g-dev libminizip-dev libxml2-dev libsecret-1-dev
```

### Dependencies (Fedora)
```bash
sudo dnf install gcc-c++ cmake ninja-build pkgconf-pkg-config \
  qt6-qtbase-devel qt6-qtsvg-devel openssl-devel zlib-devel minizip-ng-compat-devel libxml2-devel libsecret-devel
```

### Dependencies (openSUSE)
```bash
sudo zypper install gcc-c++ cmake ninja pkg-config \
  qt6-base-devel qt6-svg-devel libopenssl-devel zlib-devel minizip-devel libxml2-devel libsecret-devel
```

### Build & Test
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j"$(nproc)"
HIKO_OFFLINE_ONLY=1 ctest --test-dir build --output-on-failure
```

### Sanitizer Build (Required Before Submitting PRs)
```bash
cmake -S . -B /tmp/hiko-asan -G Ninja \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build /tmp/hiko-asan -j"$(nproc)"
HIKO_OFFLINE_ONLY=1 ASAN_OPTIONS=halt_on_error=1:detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
  ctest --test-dir /tmp/hiko-asan --output-on-failure
```

## Pull Request Checklist

- [ ] Builds cleanly with `-Wall -Wextra` and zero new compiler warnings.
- [ ] All unit/integration suites (`hiko_models_test`) and GUI regression tests (`hiko_gui_test`) pass.
- [ ] Passes Clang ASan+UBSan (`halt_on_error=1`).
- [ ] Zero secrets, tokens, or personal data committed (verified with `gitleaks`).
- [ ] Preserves strict GPL-3.0-only licensing and attribution notices.
