# Contributing to hikoLauncher

Thank you for your interest in contributing to **hikoLauncher** (`GPL-3.0-only`).

## Architecture & Engineering Rules

1. **Strict Headless Core Boundary:** `hiko_core` (`src/core/`) and `hikoServerSupervisor` (`src/supervisor/`) MUST remain completely free of `Qt6::Widgets`, `Qt6::Gui`, and `X11` dependencies.
2. **Zero Shell Execution:** Always launch external tools via structured `QProcess` program + `QStringList` argument vectors and `ProcessSignalGuard::cleanChildEnvironment()`. Never use `system()`, `popen()`, or `/bin/sh -c` with user-controlled strings.
3. **Parameterized SQLite Only:** Use bound parameters (`QSqlQuery::prepare` / `addBindValue`) for all SQL queries and strictly additive transactional migrations in [`Database.cpp`](src/core/Database.cpp).
4. **License & Attribution:** All contributions are licensed under `GPL-3.0-only`. Never embed third-party API keys, copyrighted Mojang/Microsoft assets, or proprietary binaries.
5. **Security & Verification:** Changes to parsers, networking, IPC, backups, skins, or updater code must include regression tests in [`tests/test_models.cpp`](tests/test_models.cpp) and pass under Clang AddressSanitizer + UndefinedBehaviorSanitizer.

## Building & Testing Locally

### Dependencies (Arch Linux)
```bash
sudo pacman -S --needed cmake ninja pkgconf qt6-base qt6-svg zlib minizip openssl libxml2
```

### Dependencies (Ubuntu / Debian)
```bash
sudo apt install build-essential cmake ninja-build pkg-config \
  qt6-base-dev qt6-svg-dev libqt6sql6-sqlite libssl-dev zlib1g-dev libminizip-dev libxml2-dev
```

### Build & Test
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

### Sanitizer Build (Recommended Before Submitting PRs)
```bash
cmake -S . -B /tmp/hiko-asan -G Ninja \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build /tmp/hiko-asan -j"$(nproc)"
ASAN_OPTIONS=halt_on_error=1:detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
  ctest --test-dir /tmp/hiko-asan --output-on-failure
```
