#pragma once

#include "ModpackModels.h"

#include <QByteArray>
#include <QString>

namespace hiko {

// Bounded, untrusted-archive-safe modpack format detector & manifest normalizer (§7-§9, §12, §25).
// Supports Modrinth .mrpack, CurseForge .zip, and hikoLauncher native .hikoprofile.zip.
// Explicitly identifies unsupported third-party formats and rejects unsafe/malformed archives.
class ModpackManifestParser {
public:
    static constexpr qint64 kMaxManifestBytes = 8LL * 1024 * 1024;           // 8 MiB manifest JSON cap
    static constexpr qint64 kMaxArchiveExtractBytes = 1024LL * 1024 * 1024;  // 1 GiB override/archive cap
    static constexpr int kMaxArchiveEntries = 25000;

    // Inspect a local archive (.mrpack, .zip, .hikoprofile.zip) without extracting to disk.
    static ModpackManifest inspectArchive(const QString& archivePath);

    // Pure manifest JSON parsers (useful for unit tests and online metadata validation).
    static ModpackManifest parseModrinthIndexJson(const QByteArray& jsonBytes,
                                                  const QVector<ModpackOverrideEntry>& overrides = {},
                                                  int excludedServerOverrides = 0);

    static ModpackManifest parseCurseForgeManifestJson(const QByteArray& jsonBytes,
                                                       const QVector<ModpackOverrideEntry>& overrides = {});

    static ModpackManifest parseHikoProfileJson(const QByteArray& jsonBytes,
                                                const QVector<ModpackOverrideEntry>& overrides = {});

    // Validate a manifest target relative path (must stay strictly inside profile gameDir, no traversal/absolute/NUL).
    static bool isSafeModpackRelativePath(const QString& rawPath, QString* normalizedOut = nullptr);

    // Parse CurseForge loader id strings (e.g., "forge-47.3.0", "fabric-0.16.10", "neoforge-21.1.219").
    static bool parseCurseForgeLoaderId(const QString& rawId,
                                        LoaderType* loaderOut,
                                        QString* loaderVersionOut);

    // Compute conservative recommended Java major version for a Minecraft version string.
    static int recommendedJavaMajorForMc(const QString& mcVersion);
};

} // namespace hiko
