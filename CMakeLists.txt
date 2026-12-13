cmake_minimum_required(VERSION 3.21)
project(hikoLauncher VERSION 0.6.0 LANGUAGES CXX)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Optional owner-provided Microsoft Entra public native Client ID (never defaults to third-party IDs! §4)
set(HIKO_MS_CLIENT_ID "" CACHE STRING "Optional hikoLauncher Microsoft OAuth 2.0 public Client ID (UUID)")

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg Sql Network Test)
find_package(Qt6 QUIET COMPONENTS DBus)
find_package(OpenSSL REQUIRED)
find_package(ZLIB REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MINIZIP REQUIRED IMPORTED_TARGET minizip)
pkg_check_modules(LIBXML2 REQUIRED IMPORTED_TARGET libxml-2.0)
pkg_check_modules(LIBSECRET QUIET IMPORTED_TARGET libsecret-1)

set(HIKO_CORE_SOURCES
    src/core/Models.h
    src/core/TaskManager.h
    src/core/TaskManager.cpp
    src/core/SystemProbe.h
    src/core/SystemProbe.cpp
    src/core/DataPaths.h
    src/core/DataPaths.cpp
    src/core/ProcessSignalGuard.h
    src/core/ProcessSignalGuard.cpp
    src/core/DirectoryOpener.h
    src/core/DirectoryOpener.cpp
    src/core/Database.h
    src/core/Database.cpp
    src/core/AccountRepository.h
    src/core/AccountRepository.cpp
    src/core/SecretStore.h
    src/core/SecretStore.cpp
    src/core/MicrosoftAuthService.h
    src/core/MicrosoftAuthService.cpp
    src/core/CosmeticSyncBridge.h
    src/core/CosmeticSyncBridge.cpp
    src/core/MinecraftVersionService.h
    src/core/MinecraftVersionService.cpp
    src/core/MinecraftMetadata.h
    src/core/MinecraftMetadata.cpp
    src/core/LoaderMetadataService.h
    src/core/LoaderMetadataService.cpp
    src/core/ForgeInstallerProcessor.h
    src/core/ForgeInstallerProcessor.cpp
    src/core/DownloadManager.h
    src/core/DownloadManager.cpp
    src/core/NetworkRetryPolicy.h
    src/core/NetworkRetryPolicy.cpp
    src/core/ArchiveExtractor.h
    src/core/ArchiveExtractor.cpp
    src/core/ContentArchiveReader.h
    src/core/ContentArchiveReader.cpp
    src/core/ContentMetadataParser.h
    src/core/ContentMetadataParser.cpp
    src/core/InstalledContentService.h
    src/core/InstalledContentService.cpp
    src/core/ContentProviderModels.h
    src/core/ProviderCache.h
    src/core/ProviderCache.cpp
    src/core/RemoteMediaCache.h
    src/core/RemoteMediaCache.cpp
    src/core/ContentProvider.h
    src/core/ContentProvider.cpp
    src/core/ModrinthProvider.h
    src/core/ModrinthProvider.cpp
    src/core/CurseForgeProvider.h
    src/core/CurseForgeProvider.cpp
    src/core/HtmlSanitizer.h
    src/core/HtmlSanitizer.cpp
    src/core/RepoDirectProvider.h
    src/core/RepoDirectProvider.cpp
    src/core/ContentInstallService.h
    src/core/ContentInstallService.cpp
    src/core/ContentBrowserManager.h
    src/core/ContentBrowserManager.cpp
    src/core/DependencyModels.h
    src/core/DependencyResolver.h
    src/core/DependencyResolver.cpp
    src/core/MissingDependencyService.h
    src/core/MissingDependencyService.cpp
    src/core/ContentTransactionService.h
    src/core/ContentTransactionService.cpp
    src/core/ContentUpdateService.h
    src/core/ContentUpdateService.cpp
    src/core/ModpackModels.h
    src/core/ModpackManifestParser.h
    src/core/ModpackManifestParser.cpp
    src/core/ModpackService.h
    src/core/ModpackService.cpp
    src/core/PresetModels.h
    src/core/PresetService.h
    src/core/PresetService.cpp
    src/core/LocalSkinService.h
    src/core/LocalSkinService.cpp
    src/core/VanillaSkinSessionService.h
    src/core/VanillaSkinSessionService.cpp
    src/core/SkinModelGeometry.h
    src/core/MinecraftLaunchBuilder.h
    src/core/MinecraftLaunchBuilder.cpp
    src/core/MinecraftLauncherService.h
    src/core/MinecraftLauncherService.cpp
    src/core/JavaRuntimeService.h
    src/core/JavaRuntimeService.cpp
    src/core/JavaInstallerService.h
    src/core/JavaInstallerService.cpp
    src/core/LaunchConfig.h
    src/core/LaunchConfig.cpp
    src/core/ProfileRepository.h
    src/core/ProfileRepository.cpp
    src/core/ServerModels.h
    src/core/ServerModClassifier.h
    src/core/ServerModClassifier.cpp
    src/core/ServerCompatibilityService.h
    src/core/ServerCompatibilityService.cpp
    src/core/ServerRepository.h
    src/core/ServerRepository.cpp
    src/core/ServerConfigService.h
    src/core/ServerConfigService.cpp
    src/core/ServerInstallerService.h
    src/core/ServerInstallerService.cpp
    src/core/ServerMetricsService.h
    src/core/ServerMetricsService.cpp
    src/core/ServerSkinSyncService.h
    src/core/ServerSkinSyncService.cpp
    src/core/BackupService.h
    src/core/BackupService.cpp
    src/core/LauncherUpdateService.h
    src/core/LauncherUpdateService.cpp
    src/core/StorageAuditService.h
    src/core/StorageAuditService.cpp
    src/core/ServerSupervisorProtocol.h
    src/core/ServerSupervisorProtocol.cpp
    src/core/ServerSupervisorClient.h
    src/core/ServerSupervisorClient.cpp
    src/core/ZeroTierService.h
    src/core/ZeroTierService.cpp
    src/core/ServerProcessManager.h
    src/core/ServerProcessManager.cpp
    src/core/TrayVisibilityPolicy.h
    src/core/AppState.h
    src/core/AppState.cpp
)

set(HIKO_GUI_SOURCES
    src/theme/ThemeManager.h
    src/theme/ThemeManager.cpp
    src/widgets/IconFactory.h
    src/widgets/IconFactory.cpp
    src/widgets/ProfileMediaManager.h
    src/widgets/ProfileMediaManager.cpp
    src/widgets/SkinPreviewWidget.h
    src/widgets/SkinPreviewWidget.cpp
    src/widgets/Badge.h
    src/widgets/Badge.cpp
    src/widgets/EmptyErrorLoading.h
    src/widgets/LogViewerWidget.h
    src/widgets/LogViewerWidget.cpp
    src/widgets/SettingsSection.h
    src/widgets/SettingsSection.cpp
    src/widgets/ServerResourceGraphWidget.h
    src/widgets/ServerResourceGraphWidget.cpp
    src/widgets/TrayManager.h
    src/widgets/TrayManager.cpp
    src/dialogs/SystemDialogs.h
    src/dialogs/SystemDialogs.cpp
    src/dialogs/AccountSkinDialog.h
    src/dialogs/AccountSkinDialog.cpp
    src/dialogs/MicrosoftAuthDialog.h
    src/dialogs/MicrosoftAuthDialog.cpp
    src/dialogs/SecondaryManagerDialogs.h
    src/dialogs/SecondaryManagerDialogs.cpp
    src/dialogs/CreateInstanceDialog.h
    src/dialogs/CreateInstanceDialog.cpp
    src/dialogs/JavaInstallDialog.h
    src/dialogs/JavaInstallDialog.cpp
    src/dialogs/DependencyDialog.h
    src/dialogs/DependencyDialog.cpp
    src/dialogs/MissingDependenciesDialog.h
    src/dialogs/MissingDependenciesDialog.cpp
    src/dialogs/ContentUpdateDialog.h
    src/dialogs/ContentUpdateDialog.cpp
    src/dialogs/ModpackInstallDialog.h
    src/dialogs/ModpackInstallDialog.cpp
    src/dialogs/ProfileExportDialog.h
    src/dialogs/ProfileExportDialog.cpp
    src/dialogs/ContentDetailDialog.h
    src/dialogs/ContentDetailDialog.cpp
    src/dialogs/CopyContentDialog.h
    src/dialogs/CopyContentDialog.cpp
    src/dialogs/TemplateEditorDialog.h
    src/dialogs/TemplateEditorDialog.cpp
    src/dialogs/ServerCompatibilityDialog.h
    src/dialogs/ServerCompatibilityDialog.cpp
    src/dialogs/ServerNetworkDialogs.h
    src/dialogs/ServerNetworkDialogs.cpp
    src/dialogs/CreateServerWizard.h
    src/dialogs/CreateServerWizard.cpp
    src/dialogs/InstanceVersionEditorDialog.h
    src/dialogs/InstanceVersionEditorDialog.cpp
    src/pages/HomePlayPage.h
    src/pages/HomePlayPage.cpp
    src/pages/ContentBrowserPage.h
    src/pages/ContentBrowserPage.cpp
    src/pages/LocalServersPage.h
    src/pages/LocalServersPage.cpp
    src/pages/SettingsPage.h
    src/pages/SettingsPage.cpp
    src/mainwindow/MainWindow.h
    src/mainwindow/MainWindow.cpp
    assets/resources.qrc
)

add_library(hiko_core STATIC ${HIKO_CORE_SOURCES})
target_link_libraries(hiko_core PUBLIC Qt6::Core Qt6::Sql Qt6::Network OpenSSL::Crypto ZLIB::ZLIB PkgConfig::MINIZIP PkgConfig::LIBXML2)
if(LIBSECRET_FOUND)
    target_link_libraries(hiko_core PUBLIC PkgConfig::LIBSECRET)
    target_compile_definitions(hiko_core PUBLIC HIKO_HAS_LIBSECRET=1)
endif()
if(Qt6DBus_FOUND)
    target_link_libraries(hiko_core PUBLIC Qt6::DBus)
    target_compile_definitions(hiko_core PUBLIC HIKO_HAS_QTDBUS=1)
endif()
if(NOT "${HIKO_MS_CLIENT_ID}" STREQUAL "")
    target_compile_definitions(hiko_core PRIVATE HIKO_MS_CLIENT_ID="${HIKO_MS_CLIENT_ID}")
endif()
target_include_directories(hiko_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(hiko_core PRIVATE -Wall -Wextra)

# Optional lightweight cosmetic-only JVM agent for "Vanilla + hiko Cosmetic Support" (§9-§11)
find_program(HIKO_JAVAC_EXECUTABLE javac)
find_program(HIKO_JAR_EXECUTABLE jar)
set(HIKO_COSMETIC_AGENT_JAR "${CMAKE_CURRENT_BINARY_DIR}/hiko-cosmetic-agent.jar")
if(HIKO_JAVAC_EXECUTABLE AND HIKO_JAR_EXECUTABLE)
    set(HIKO_AGENT_CLASSES_DIR "${CMAKE_CURRENT_BINARY_DIR}/cosmetic-agent-classes")
    add_custom_command(
        OUTPUT "${HIKO_COSMETIC_AGENT_JAR}"
        COMMAND ${CMAKE_COMMAND} -E remove_directory "${HIKO_AGENT_CLASSES_DIR}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${HIKO_AGENT_CLASSES_DIR}"
        COMMAND "${HIKO_JAVAC_EXECUTABLE}" --release 17 -Xlint:all -d "${HIKO_AGENT_CLASSES_DIR}"
                "${CMAKE_CURRENT_SOURCE_DIR}/java/cosmetic-agent/org/hikolauncher/cosmetic/HikoCosmeticHook.java"
                "${CMAKE_CURRENT_SOURCE_DIR}/java/cosmetic-agent/org/hikolauncher/cosmetic/HikoCosmeticAgent.java"
        COMMAND "${HIKO_JAR_EXECUTABLE}" cfm "${HIKO_COSMETIC_AGENT_JAR}"
                "${CMAKE_CURRENT_SOURCE_DIR}/java/cosmetic-agent/MANIFEST.MF"
                -C "${HIKO_AGENT_CLASSES_DIR}" org
        DEPENDS
            "${CMAKE_CURRENT_SOURCE_DIR}/java/cosmetic-agent/org/hikolauncher/cosmetic/HikoCosmeticHook.java"
            "${CMAKE_CURRENT_SOURCE_DIR}/java/cosmetic-agent/org/hikolauncher/cosmetic/HikoCosmeticAgent.java"
            "${CMAKE_CURRENT_SOURCE_DIR}/java/cosmetic-agent/MANIFEST.MF"
        COMMENT "Building lightweight hiko-cosmetic-agent.jar (Java 17+)"
    )
    add_custom_target(hiko_cosmetic_agent ALL DEPENDS "${HIKO_COSMETIC_AGENT_JAR}")
    install(FILES "${HIKO_COSMETIC_AGENT_JAR}"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/hikolauncher")
endif()

add_executable(hikoLauncher
    src/main.cpp
    src/VerifyM32.cpp
    src/VerifyM33.cpp
    src/VerifyM34.cpp
    src/VerifyM40A.cpp
    src/VerifyM40D.cpp
    src/VerifyM41.cpp
    src/VerifyM42.cpp
    src/VerifyM50A.cpp
    src/VerifyVanillaSkins.cpp
    ${HIKO_GUI_SOURCES}
)
target_link_libraries(hikoLauncher PRIVATE hiko_core Qt6::Widgets Qt6::Gui Qt6::Svg)
target_compile_options(hikoLauncher PRIVATE -Wall -Wextra)

# Headless persistent local dedicated server supervisor (ZERO Qt6::Widgets / Qt6::Gui / X11)
add_executable(hikoServerSupervisor
    src/supervisor/ServerSupervisorDaemon.h
    src/supervisor/ServerSupervisorDaemon.cpp
    src/supervisor/main_supervisor.cpp
)
target_link_libraries(hikoServerSupervisor PRIVATE hiko_core Qt6::Core Qt6::Sql Qt6::Network)
target_compile_options(hikoServerSupervisor PRIVATE -Wall -Wextra)
add_dependencies(hikoLauncher hikoServerSupervisor)

# Portable Linux freedesktop desktop entry & icon installation (no hardcoded personal paths)
set(HIKO_DESKTOP_EXEC "hikoLauncher")
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/org.hikolauncher.hikoLauncher.desktop.in
    ${CMAKE_CURRENT_BINARY_DIR}/org.hikolauncher.hikoLauncher.desktop
    @ONLY
)
install(TARGETS hikoLauncher hikoServerSupervisor RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.hikolauncher.hikoLauncher.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/hikolauncher-logo.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
        RENAME org.hikolauncher.hikoLauncher.svg)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/org.hikolauncher.hikoLauncher.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)

# Automated unit & integration tests (isolated temporary data directories)
enable_testing()
add_executable(hiko_models_test
    tests/test_models.cpp
    src/widgets/ProfileMediaManager.h
    src/widgets/ProfileMediaManager.cpp
    src/widgets/SkinPreviewWidget.h
    src/widgets/SkinPreviewWidget.cpp
)
target_link_libraries(hiko_models_test PRIVATE hiko_core Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Sql Qt6::Network)
target_compile_definitions(hiko_models_test PRIVATE HIKO_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_options(hiko_models_test PRIVATE -Wall -Wextra)
add_dependencies(hiko_models_test hikoServerSupervisor)
add_test(NAME hiko_models_test COMMAND hiko_models_test)

# Real Qt6 Widgets GUI interaction & lifetime regression tests (v0.5.4 — §5, §15)
add_executable(hiko_gui_test
    tests/test_gui.cpp
    src/dialogs/TemplateEditorDialog.h
    src/dialogs/TemplateEditorDialog.cpp
    src/theme/ThemeManager.h
    src/theme/ThemeManager.cpp
)
target_link_libraries(hiko_gui_test PRIVATE hiko_core Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Sql Qt6::Network Qt6::Test)
target_compile_options(hiko_gui_test PRIVATE -Wall -Wextra)
add_test(NAME hiko_gui_test COMMAND hiko_gui_test)
set_tests_properties(hiko_gui_test PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
