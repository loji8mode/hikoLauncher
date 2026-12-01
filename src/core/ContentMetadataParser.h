#pragma once

#include "Models.h"

#include <QJsonValue>
#include <QString>
#include <QVector>

namespace hiko {

// Bounded, in-process local metadata parser and conservative compatibility analyzer
// for Minecraft mods, resource packs, shader packs, data packs, and legacy texture packs.
// Never executes mod code or loads Java classes.
class ContentMetadataParser {
public:
    // Human-readable helpers
    static QString formatByteSize(qint64 bytes);
    static QString stripMinecraftFormattingCodes(const QString& text);
    static QString extractPlainTextFromJsonComponent(const QJsonValue& val);
    static QString deterministicAccentColor(const QString& seed);
    static QString cleanStemFromFileName(const QString& fileName);

    // Parse a single mod JAR (.jar or .jar.disabled) without executing any code.
    static InstalledContentItem parseModFile(const QString& profileId,
                                             const QString& gameDir,
                                             const QString& absolutePath,
                                             const QString& iconCacheDir = QString());

    // Parse a Resource Pack, Data Pack, or Legacy Texture Pack (ZIP or directory).
    static InstalledContentItem parsePackItem(const QString& profileId,
                                              const QString& gameDir,
                                              LocalContentType type,
                                              const QString& absolutePath,
                                              const QString& worldFolder = QString(),
                                              const QString& iconCacheDir = QString());

    // Parse a Shader Pack (ZIP or directory).
    static InstalledContentItem parseShaderPackItem(const QString& profileId,
                                                    const QString& gameDir,
                                                    const QString& absolutePath);

    // Version comparison & range evaluators (public for direct unit testing)
    static int compareVersions(const QString& a, const QString& b);
    static bool matchesFabricVersionRange(const QString& actualVersion, const QString& rangeExpr);
    static bool matchesMavenVersionRange(const QString& actualVersion, const QString& rangeExpr);

    // Conservative local compatibility analysis across a profile's mod list.
    // Strictly distinguishes Forge vs NeoForge, never treats missing metadata as incompatibility.
    static void analyzeModsCompatibility(const GameProfile& profile,
                                         QVector<InstalledContentItem>& mods);

    // Pack format range helper (returns human-readable MC version hint, e.g. "1.21.4" or "Format 34").
    static QString packFormatDescription(LocalContentType type, int packFormat, int minFmt, int maxFmt);
    static void analyzePackCompatibility(const GameProfile& profile,
                                         InstalledContentItem& pack);
};

} // namespace hiko
