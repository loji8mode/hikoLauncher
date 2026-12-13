Name:           hikolauncher
Version:        0.6.0
Release:        1%{?dist}
Summary:        Lightweight native C++20/Qt6 Linux Minecraft launcher and local server manager
License:        GPL-3.0-only
URL:            https://github.com/loji8mode/hikoLauncher
Source0:        hikoLauncher-%{version}.tar.gz

BuildRequires:  cmake >= 3.21
BuildRequires:  gcc-c++
BuildRequires:  ninja
BuildRequires:  pkg-config
BuildRequires:  qt6-base-devel
BuildRequires:  qt6-svg-devel
BuildRequires:  qt6-sql-sqlite
BuildRequires:  libopenssl-devel
BuildRequires:  zlib-devel
BuildRequires:  minizip-devel
BuildRequires:  libxml2-devel
BuildRequires:  libsecret-devel
BuildRequires:  java-21-openjdk-devel

Requires:       libQt6Widgets6
Requires:       libQt6Svg6
Requires:       libQt6Sql6
Requires:       qt6-sql-sqlite
Requires:       libQt6Network6
Requires:       libQt6DBus6
Requires:       qt6-wayland
Requires:       libsecret-1-0
Requires:       xdg-utils
Requires:       ca-certificates

%description
hikoLauncher is a lightweight, native C++20 and Qt 6 Widgets Linux-first
Minecraft launcher with unified profile management, Fabric/Forge/NeoForge
mod loader integration, Modrinth content browsing, deterministic dependency
resolution, verified backups, Microsoft OAuth 2.0 + PKCE authentication,
encrypted ZeroTier cosmetic skin synchronization, and a headless persistent
dedicated server supervisor.

%prep
%autosetup -n hikoLauncher-%{version}

%build
CXX_BIN="g++"
if command -v g++-13 >/dev/null 2>&1; then CXX_BIN="g++-13"; elif command -v g++-12 >/dev/null 2>&1; then CXX_BIN="g++-12"; fi
cmake -S . -B build -G Ninja \
    -DCMAKE_CXX_COMPILER="${CXX_BIN}" \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_INSTALL_PREFIX=%{_prefix}
cmake --build build %{?_smp_mflags}

%check
QT_QPA_PLATFORM=offscreen HIKO_OFFLINE_ONLY=1 ctest --test-dir build --output-on-failure

%install
DESTDIR=%{buildroot} cmake --install build

%post
/usr/bin/update-desktop-database -q %{_datadir}/applications 2>/dev/null || :
/usr/bin/gtk-update-icon-cache -q %{_datadir}/icons/hicolor 2>/dev/null || :

%postun
# Never modifies or removes personal Minecraft data under ~/.local/share/hikoLauncher
/usr/bin/update-desktop-database -q %{_datadir}/applications 2>/dev/null || :
/usr/bin/gtk-update-icon-cache -q %{_datadir}/icons/hicolor 2>/dev/null || :

%files
%license LICENSE
%{_bindir}/hikoLauncher
%{_bindir}/hikoServerSupervisor
%dir %{_datadir}/hikolauncher
%{_datadir}/hikolauncher/hiko-cosmetic-agent.jar
%{_datadir}/applications/org.hikolauncher.hikoLauncher.desktop
%{_datadir}/icons/hicolor/scalable/apps/org.hikolauncher.hikoLauncher.svg
%{_datadir}/metainfo/org.hikolauncher.hikoLauncher.metainfo.xml

%changelog
* Sun Dec 13 2026 hikoLauncher Maintainers <https://github.com/loji8mode/hikoLauncher> - 0.6.0-1
- v0.6.0: Microsoft OAuth 2.0 + PKCE, ZeroTier TLS cosmetic sync, openSUSE packaging.
