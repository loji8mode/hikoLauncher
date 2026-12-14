Name:           hikolauncher
Version:        0.7.0
Release:        1%{?dist}
Summary:        Lightweight native C++20/Qt6 Linux Minecraft launcher and local server manager
License:        GPL-3.0-only
URL:            https://github.com/loji8mode/hikoLauncher
Source0:        hikoLauncher-%{version}.tar.gz

BuildRequires:  cmake >= 3.21
BuildRequires:  gcc-c++
BuildRequires:  ninja-build
BuildRequires:  pkgconfig
BuildRequires:  qt6-qtbase-devel
BuildRequires:  qt6-qtsvg-devel
BuildRequires:  openssl-devel
BuildRequires:  zlib-devel
BuildRequires:  minizip-ng-compat-devel
BuildRequires:  libxml2-devel
BuildRequires:  libsecret-devel
BuildRequires:  java-21-openjdk-devel

Requires:       qt6-qtbase
Requires:       qt6-qtbase-gui
Requires:       qt6-qtsvg
Requires:       qt6-qtwayland
Requires:       libsecret
Requires:       libxml2
Requires:       openssl-libs
Requires:       xdg-utils
Requires:       ca-certificates
Recommends:     gamemode
Recommends:     mangohud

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
cmake -S . -B build -G Ninja \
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
* Mon Dec 14 2026 hikoLauncher Maintainers <https://github.com/loji8mode/hikoLauncher> - 0.7.0-1
- v0.7.0: Primary official Microsoft-only edition, core ownership enforcement, production CI/packaging.
* Sun Dec 13 2026 hikoLauncher Maintainers <https://github.com/loji8mode/hikoLauncher> - 0.6.0-1
- v0.6.0: Microsoft OAuth 2.0 + PKCE, ZeroTier TLS cosmetic sync, universal Linux packages.
