#pragma once

#include "MinecraftMetadata.h"

#include <QString>
#include <QStringList>

namespace hiko {

// Safe native JAR extraction (ZIP) and legacy virtual/resources asset reconstruction (§8, §9).
// Pre-validates archive entries against absolute paths, path traversal, and symlinks before extraction.
class ArchiveExtractor {
public:
    static bool validateZipEntry(const QString& zipInfoLine,
                                 QString* entryPathOut = nullptr,
                                 QString* reasonOut = nullptr);

    static bool extractNativeJarSafely(const QString& jarPath,
                                       const QString& targetNativesDir,
                                       const QStringList& excludePrefixes = {"META-INF/"},
                                       QString* errorOut = nullptr);

    static bool reconstructLegacyAssets(const AssetIndexData& index,
                                        const QString& sharedObjectsDir,
                                        const QString& targetRootDir,
                                        QString* errorOut = nullptr);
};

} // namespace hiko
