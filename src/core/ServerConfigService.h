#pragma once

#include "ContentMetadataParser.h"
#include "DataPaths.h"
#include "ServerModels.h"

#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

// Stateless/core configuration, EULA, port-probe, world import/export, profile-copy,
// and independent server mod-inspection service (Milestone 4.0B, §§11, 14, 18, 19, 21-23).
class ServerConfigService {
public:
    static constexpr const char* kMinecraftEulaUrl = "https://aka.ms/MinecraftEULA";

    // --- server.properties round-trip parsing & writing (§18) ---
    static ServerPropertiesDocument parsePropertiesBytes(const QByteArray& rawBytes);
    static bool loadPropertiesFile(const QString& serverRuntimeDir,
                                   ServerPropertiesDocument* outDoc,
                                   QString* errorOut = nullptr);
    static bool savePropertiesFile(const QString& serverRuntimeDir,
                                   const ServerPropertiesDocument& doc,
                                   QString* errorOut = nullptr);
    // Ensures initial server.properties exists without overwriting an existing file.
    static bool ensureInitialProperties(const QString& serverRuntimeDir,
                                        const ServerPropertiesConfig& initialCfg,
                                        bool overwriteExisting = false,
                                        QString* errorOut = nullptr);

    // --- Explicit Minecraft EULA handling (§14) ---
    static QString eulaFilePath(const QString& serverRuntimeDir);
    static bool isEulaAcceptedOnDisk(const QString& serverRuntimeDir);
    // Only writes eula=true when accepted == true; never silently accepts on user's behalf.
    static bool writeEulaFile(const QString& serverRuntimeDir,
                              bool accepted,
                              QString* errorOut = nullptr);

    // --- Network Port Availability Check (§19) ---
    // Tests binding via QTcpServer without silently modifying the configured port.
    static bool checkPortAvailable(const QString& bindAddress,
                                   int port,
                                   QString* reasonOut = nullptr);

    // --- World Inspection, Compatibility & Isolated Copy Import/Export (§11C, §22, §23) ---
    static ServerWorldInspection inspectWorldSource(const QString& sourcePath,
                                                    const QString& targetMcVersion = QString());
    static bool copyWorldToServer(const QString& sourcePath,
                                  const QString& serverRuntimeDir,
                                  const QString& levelName,
                                  bool overwriteExisting,
                                  QString* errorOut = nullptr);
    static bool exportServerWorldToZip(const QString& serverRuntimeDir,
                                       const QString& levelName,
                                       const QString& destZipPath,
                                       QString* errorOut = nullptr);
    static QVector<ServerWorldInspection> listServerWorlds(const QString& serverRuntimeDir,
                                                           const QString& targetMcVersion = QString());

    // --- Conservative Client-Profile-to-Server Mod & Config Copy (§11B, §21, §23) ---
    static QVector<ProfileModCopyCandidate> analyzeProfileModsForServerCopy(
        const QVector<InstalledContentItem>& installedMods);
    static QStringList listCopyableProfileConfigs(const QString& profileGameDir);
    // Deep-copies ONLY explicitly selected mods & configs (never symlinks, never options.txt/saves/shaders/RPs).
    static bool copySelectedProfileContentToServer(const QString& profileGameDir,
                                                   const QString& serverRuntimeDir,
                                                   const QStringList& selectedModRelPaths,
                                                   const QStringList& selectedConfigRelPaths,
                                                   int* copiedFilesOut = nullptr,
                                                   QString* errorOut = nullptr);

    // --- Independent Server Mod Management (§21) ---
    static GameProfile makeSyntheticServerProfile(const DedicatedServerRecord& server);
    static QVector<InstalledContentItem> scanServerMods(const DedicatedServerRecord& server);
    static bool addLocalServerMod(const DedicatedServerRecord& server,
                                  const QString& sourceJarPath,
                                  QString* installedPathOut = nullptr,
                                  QString* errorOut = nullptr);
    static bool setServerModEnabled(const DedicatedServerRecord& server,
                                    const QString& relativePath,
                                    bool enabled,
                                    QString* newRelativePathOut = nullptr,
                                    QString* errorOut = nullptr);
    static bool removeServerMod(const DedicatedServerRecord& server,
                                const QString& relativePath,
                                QString* errorOut = nullptr);
};

} // namespace hiko
