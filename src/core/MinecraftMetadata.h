#pragma once

#include "Models.h"

#include <QHash>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

// Platform context for evaluating official Mojang metadata rules (informed by Prism Launcher rev 5c7ad67d).
struct PlatformRuleContext {
    QString osName = "linux";       // "linux", "windows", "osx"
    QString osArch = "x86_64";      // "x86_64", "x86", "arm64", "aarch64"
    QString osVersion;              // Kernel/OS version string (e.g. QSysInfo::kernelVersion())
    QHash<QString, bool> features;  // e.g. "is_demo_user", "has_custom_resolution", "has_quick_plays_support"

    static PlatformRuleContext currentLinux();
};

struct MetadataRule {
    bool allow = true;              // true = "allow", false = "disallow"
    bool hasOs = false;
    QString osName;
    QString osArch;
    QString osVersionRegex;
    QHash<QString, bool> features;
};

struct ArtifactDownload {
    QString path;                   // Relative Maven path (e.g. "org/lwjgl/lwjgl/3.3.3/lwjgl-3.3.3.jar")
    QString url;
    QString sha1;
    qint64 size = 0;
    bool isLocalGenerated = false;  // True for Forge/NeoForge processor-generated artifacts with empty remote URL

    bool isValid() const { return !path.isEmpty() && (!url.isEmpty() || isLocalGenerated); }
    bool hasRemoteDownload() const { return !path.isEmpty() && !url.isEmpty(); }
};

struct LibrarySpec {
    QString name;                   // Maven coordinate: group:artifact:version[:classifier]
    ArtifactDownload artifact;      // Regular JAR artifact (or modern natives-linux JAR artifact)
    bool hasNativeClassifier = false;
    QString nativeClassifierKey;    // e.g. "natives-linux"
    ArtifactDownload nativeArtifact;
    QStringList extractExcludes;    // e.g. "META-INF/"
    QVector<MetadataRule> rules;

    // Modern LWJGL 3 lists Linux natives as standard artifacts whose coordinate ends with :natives-linux
    bool isModernLinuxNativeJar() const;
};

struct ConditionalArgument {
    QVector<MetadataRule> rules;
    QStringList values;
};

struct AssetIndexMeta {
    QString id;
    QString url;
    QString sha1;
    qint64 size = 0;
    qint64 totalSize = 0;

    bool isValid() const { return !id.isEmpty() && !url.isEmpty(); }
};

struct LoggingClientMeta {
    bool present = false;
    QString argument;               // e.g. "-Dlog4j.configurationFile=${path}"
    QString fileId;                 // e.g. "client-1.21.2.xml"
    QString url;
    QString sha1;
    qint64 size = 0;
    QString type;                   // e.g. "log4j2-xml"
};

struct VersionPackageMetadata {
    QString id;                     // Launch version ID (e.g. "1.21.4" or "fabric-loader-0.20.1-1.21.1")
    QString baseVersionId;          // Underlying Vanilla MC version ID (equals id for Vanilla)
    QString type;                   // "release", "snapshot", "old_beta", "old_alpha"
    QString mainClass;
    QString assetsId;
    QString releaseTime;
    int complianceLevel = 0;

    ArtifactDownload clientJar;
    ArtifactDownload serverJar;     // Official Mojang dedicated server JAR (downloads.server)
    AssetIndexMeta assetIndex;
    LoggingClientMeta logging;
    MinecraftJavaRequirement javaRequirement;
    bool hasExplicitJavaVersion = false;

    QVector<LibrarySpec> libraries;

    bool usesModernArguments = false;
    QVector<ConditionalArgument> jvmArguments;
    QVector<ConditionalArgument> gameArguments;
    QString legacyMinecraftArguments;
    bool skipVanillaClientJarOnClasspath = false;
    LoaderType mergedLoader = LoaderType::Vanilla;
    QString mergedLoaderVersion;
};

// Loader-specific overlay parsed from Fabric profile JSON or Forge/NeoForge version.json
struct LoaderOverlayMetadata {
    LoaderType loader = LoaderType::Vanilla;
    QString id;
    QString inheritsFrom;
    QString loaderVersion;
    QString mainClass;
    QVector<LibrarySpec> libraries;
    bool usesModernArguments = true;
    QVector<ConditionalArgument> jvmArguments;
    QVector<ConditionalArgument> gameArguments;
    QString legacyMinecraftArguments;
    int minJavaMajor = 0;
    bool skipVanillaClientJarOnClasspath = false;
};

struct AssetObjectSpec {
    QString logicalPath;            // e.g. "minecraft/sounds/ambient/cave/cave1.ogg"
    QString hash;                   // 40-char lowercase SHA-1
    qint64 size = 0;

    QString relativeObjectPath() const {
        return hash.size() >= 2 ? (hash.left(2) + "/" + hash) : QString();
    }
    QString downloadUrl() const {
        return hash.size() >= 2
                   ? ("https://resources.download.minecraft.net/" + hash.left(2) + "/" + hash)
                   : QString();
    }
};

struct AssetIndexData {
    QString id;
    bool isVirtual = false;
    bool mapToResources = false;
    QVector<AssetObjectSpec> objects;
};

class MinecraftMetadata {
public:
    static bool evaluateRules(const QVector<MetadataRule>& rules, const PlatformRuleContext& ctx);
    static QString mavenNameToRelativePath(const QString& mavenName);
    // Normalized group:artifact[:classifier] key for deduplication & replacement (ignoring version)
    static QString mavenCoordinateKey(const QString& mavenName);
    static bool isValidSha1Hex(const QString& sha1);

    static bool parseVersionPackageJson(const QByteArray& rawJson,
                                        VersionPackageMetadata* out,
                                        QString* errorOut = nullptr,
                                        const PlatformRuleContext& ctx = PlatformRuleContext::currentLinux());

    static bool parseLoaderOverlayJson(const QByteArray& rawJson,
                                       LoaderType loader,
                                       LoaderOverlayMetadata* out,
                                       QString* errorOut = nullptr,
                                       const PlatformRuleContext& ctx = PlatformRuleContext::currentLinux());

    // Upstream-compatible component merging (Prism LaunchProfile-informed):
    // replaces conflicting libraries by group:artifact[:classifier], overrides mainClass,
    // appends loader JVM & game arguments, and preserves Vanilla base artifacts.
    static bool mergeLoaderOverlay(const VersionPackageMetadata& baseMc,
                                   const LoaderOverlayMetadata& overlay,
                                   VersionPackageMetadata* mergedOut,
                                   QString* errorOut = nullptr);

    static bool parseAssetIndexJson(const QByteArray& rawJson,
                                    const QString& assetIndexId,
                                    AssetIndexData* out,
                                    QString* errorOut = nullptr);

    // Filter libraries matching platform rules
    static QVector<LibrarySpec> selectLibrariesForPlatform(const VersionPackageMetadata& meta,
                                                           const PlatformRuleContext& ctx);
};

} // namespace hiko
