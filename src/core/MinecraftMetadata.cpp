#include "MinecraftMetadata.h"
#include "DataPaths.h"
#include "MinecraftVersionService.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSysInfo>

namespace hiko {

PlatformRuleContext PlatformRuleContext::currentLinux() {
    PlatformRuleContext ctx;
    ctx.osName = "linux";
    const QString cpu = QSysInfo::currentCpuArchitecture().toLower();
    if (cpu == "x86_64" || cpu == "amd64") ctx.osArch = "x86_64";
    else if (cpu == "i386" || cpu == "i686") ctx.osArch = "x86";
    else if (cpu == "arm64" || cpu == "aarch64") ctx.osArch = "aarch64";
    else ctx.osArch = cpu;
    ctx.osVersion = QSysInfo::kernelVersion();
    return ctx;
}

bool LibrarySpec::isModernLinuxNativeJar() const {
    return name.contains(":natives-linux", Qt::CaseInsensitive) ||
           artifact.path.contains("-natives-linux", Qt::CaseInsensitive);
}

bool MinecraftMetadata::isValidSha1Hex(const QString& sha1) {
    if (sha1.size() != 40) return false;
    static const QRegularExpression rx("^[0-9a-fA-F]{40}$");
    return rx.match(sha1).hasMatch();
}

static bool archMatches(const QString& ruleArch, const QString& hostArch) {
    const QString r = ruleArch.trimmed().toLower();
    const QString h = hostArch.trimmed().toLower();
    if (r.isEmpty()) return true;
    if (r == h) return true;
    if ((r == "x86_64" || r == "amd64" || r == "x64") && (h == "x86_64" || h == "amd64" || h == "x64")) return true;
    if ((r == "x86" || r == "i386" || r == "i686") && (h == "x86" || h == "i386" || h == "i686")) return true;
    if ((r == "arm64" || r == "aarch64") && (h == "arm64" || h == "aarch64")) return true;
    return false;
}

static bool singleRuleMatches(const MetadataRule& rule, const PlatformRuleContext& ctx) {
    if (rule.hasOs) {
        if (!rule.osName.isEmpty() && rule.osName.compare(ctx.osName, Qt::CaseInsensitive) != 0) {
            return false;
        }
        if (!rule.osArch.isEmpty() && !archMatches(rule.osArch, ctx.osArch)) {
            return false;
        }
        if (!rule.osVersionRegex.isEmpty()) {
            const QRegularExpression verRx(rule.osVersionRegex);
            if (verRx.isValid() && !verRx.match(ctx.osVersion).hasMatch()) {
                return false;
            }
        }
    }
    for (auto it = rule.features.constBegin(); it != rule.features.constEnd(); ++it) {
        const bool hostVal = ctx.features.value(it.key(), false);
        if (hostVal != it.value()) return false;
    }
    return true;
}

bool MinecraftMetadata::evaluateRules(const QVector<MetadataRule>& rules, const PlatformRuleContext& ctx) {
    // Per Mojang/Prism spec: empty rules => allowed; otherwise start disallowed and apply matching rules in order.
    if (rules.isEmpty()) return true;
    bool allowed = false;
    for (const auto& rule : rules) {
        if (singleRuleMatches(rule, ctx)) {
            allowed = rule.allow;
        }
    }
    return allowed;
}

QString MinecraftMetadata::mavenNameToRelativePath(const QString& mavenName) {
    // group:artifact:version[:classifier][@ext]
    QString spec = mavenName.trimmed();
    QString ext = "jar";
    const int atIdx = spec.indexOf('@');
    if (atIdx > 0) {
        ext = spec.mid(atIdx + 1).trimmed();
        spec = spec.left(atIdx);
    }
    const QStringList parts = spec.split(':');
    if (parts.size() < 3) return {};

    QString groupPath = parts[0];
    groupPath.replace('.', '/');
    const QString& artifact = parts[1];
    const QString& version = parts[2];
    const QString classifier = (parts.size() >= 4 && !parts[3].isEmpty()) ? ("-" + parts[3]) : QString();

    const QString rel = QString("%1/%2/%3/%2-%3%4.%5").arg(groupPath, artifact, version, classifier, ext);
    return DataPaths::isSafeRelativePath(rel) ? rel : QString();
}

static QVector<MetadataRule> parseRulesArray(const QJsonArray& arr) {
    QVector<MetadataRule> out;
    out.reserve(arr.size());
    for (const auto& v : arr) {
        if (!v.isObject()) continue;
        const QJsonObject obj = v.toObject();
        MetadataRule r;
        const QString action = obj.value("action").toString();
        if (action == "allow") r.allow = true;
        else if (action == "disallow") r.allow = false;
        else continue;

        if (obj.contains("os") && obj.value("os").isObject()) {
            r.hasOs = true;
            const QJsonObject osObj = obj.value("os").toObject();
            r.osName = osObj.value("name").toString().trimmed();
            r.osArch = osObj.value("arch").toString().trimmed();
            r.osVersionRegex = osObj.value("version").toString().trimmed();
        }
        if (obj.contains("features") && obj.value("features").isObject()) {
            const QJsonObject featObj = obj.value("features").toObject();
            for (auto it = featObj.constBegin(); it != featObj.constEnd(); ++it) {
                r.features.insert(it.key(), it.value().toBool(false));
            }
        }
        out.push_back(r);
    }
    return out;
}

static QVector<ConditionalArgument> parseArgumentsArray(const QJsonArray& arr) {
    QVector<ConditionalArgument> out;
    for (const auto& item : arr) {
        if (item.isString()) {
            ConditionalArgument ca;
            ca.values.push_back(item.toString());
            out.push_back(ca);
        } else if (item.isObject()) {
            const QJsonObject obj = item.toObject();
            ConditionalArgument ca;
            if (obj.contains("rules") && obj.value("rules").isArray()) {
                ca.rules = parseRulesArray(obj.value("rules").toArray());
            }
            const QJsonValue val = obj.value("value");
            if (val.isString()) {
                ca.values.push_back(val.toString());
            } else if (val.isArray()) {
                for (const auto& sv : val.toArray()) {
                    if (sv.isString()) ca.values.push_back(sv.toString());
                }
            }
            if (!ca.values.isEmpty()) out.push_back(ca);
        }
    }
    return out;
}

static QString resolveNativeClassifierTemplate(const QString& rawClassifier, const PlatformRuleContext& ctx) {
    QString res = rawClassifier;
    const QString archBits = (ctx.osArch == "x86") ? "32" : "64";
    res.replace("${arch}", archBits);
    return res;
}

bool MinecraftMetadata::parseVersionPackageJson(const QByteArray& rawJson,
                                                VersionPackageMetadata* out,
                                                QString* errorOut,
                                                const PlatformRuleContext& ctx) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = "Invalid Minecraft version metadata JSON: " + pe.errorString();
        return false;
    }

    const QJsonObject root = doc.object();
    VersionPackageMetadata meta;
    meta.id = root.value("id").toString().trimmed();
    meta.type = root.value("type").toString("release").trimmed();
    meta.mainClass = root.value("mainClass").toString().trimmed();
    meta.assetsId = root.value("assets").toString().trimmed();
    meta.releaseTime = root.value("releaseTime").toString().trimmed();
    meta.complianceLevel = root.value("complianceLevel").toInt(0);

    if (meta.id.isEmpty() || !DataPaths::isValidVersionId(meta.id)) {
        if (errorOut) *errorOut = "Version metadata contains missing or unsafe 'id'.";
        return false;
    }
    if (meta.mainClass.isEmpty()) {
        if (errorOut) *errorOut = "Version metadata is missing required 'mainClass'.";
        return false;
    }

    // Client JAR download
    const QJsonObject downloads = root.value("downloads").toObject();
    const QJsonObject clientObj = downloads.value("client").toObject();
    meta.clientJar.url = clientObj.value("url").toString().trimmed();
    meta.clientJar.sha1 = clientObj.value("sha1").toString().trimmed().toLower();
    meta.clientJar.size = static_cast<qint64>(clientObj.value("size").toDouble(0));
    meta.clientJar.path = meta.id + "/" + meta.id + ".jar";
    if (meta.clientJar.url.isEmpty() || !meta.clientJar.url.startsWith("https://")) {
        if (errorOut) *errorOut = "Version metadata is missing a valid HTTPS downloads.client.url.";
        return false;
    }

    // Asset Index
    const QJsonObject aiObj = root.value("assetIndex").toObject();
    meta.assetIndex.id = aiObj.value("id").toString().trimmed();
    meta.assetIndex.url = aiObj.value("url").toString().trimmed();
    meta.assetIndex.sha1 = aiObj.value("sha1").toString().trimmed().toLower();
    meta.assetIndex.size = static_cast<qint64>(aiObj.value("size").toDouble(0));
    meta.assetIndex.totalSize = static_cast<qint64>(aiObj.value("totalSize").toDouble(0));
    if (meta.assetsId.isEmpty()) meta.assetsId = meta.assetIndex.id;
    if (!meta.assetIndex.isValid() || !DataPaths::isValidVersionId(meta.assetIndex.id)) {
        if (errorOut) *errorOut = "Version metadata has missing or invalid assetIndex.";
        return false;
    }

    // Optional Logging client config
    const QJsonObject logClient = root.value("logging").toObject().value("client").toObject();
    if (!logClient.isEmpty()) {
        const QJsonObject fileObj = logClient.value("file").toObject();
        const QString fid = fileObj.value("id").toString().trimmed();
        const QString furl = fileObj.value("url").toString().trimmed();
        if (!fid.isEmpty() && DataPaths::isSafeRelativePath(fid) && furl.startsWith("https://")) {
            meta.logging.present = true;
            meta.logging.argument = logClient.value("argument").toString().trimmed();
            meta.logging.type = logClient.value("type").toString().trimmed();
            meta.logging.fileId = fid;
            meta.logging.url = furl;
            meta.logging.sha1 = fileObj.value("sha1").toString().trimmed().toLower();
            meta.logging.size = static_cast<qint64>(fileObj.value("size").toDouble(0));
        }
    }

    // Java runtime requirement (prefer authoritative package javaVersion, fallback to documented rule)
    MinecraftJavaRequirement explicitReq;
    if (MinecraftVersionService::parseVersionPackageJavaRequirement(rawJson, meta.id, &explicitReq)) {
        meta.javaRequirement = explicitReq;
        meta.hasExplicitJavaVersion = true;
    } else {
        meta.javaRequirement = MinecraftVersionService::fallbackJavaRequirement(meta.id, LoaderType::Vanilla);
        meta.hasExplicitJavaVersion = false;
    }

    // Libraries
    const QJsonArray libsArr = root.value("libraries").toArray();
    meta.libraries.reserve(libsArr.size());
    for (const auto& lv : libsArr) {
        if (!lv.isObject()) continue;
        const QJsonObject lObj = lv.toObject();
        LibrarySpec lib;
        lib.name = lObj.value("name").toString().trimmed();
        if (lib.name.isEmpty()) continue;

        if (lObj.contains("rules") && lObj.value("rules").isArray()) {
            lib.rules = parseRulesArray(lObj.value("rules").toArray());
        }

        const QJsonObject lDl = lObj.value("downloads").toObject();
        if (lDl.contains("artifact") && lDl.value("artifact").isObject()) {
            const QJsonObject aObj = lDl.value("artifact").toObject();
            const QString relPath = aObj.value("path").toString().trimmed();
            const QString url = aObj.value("url").toString().trimmed();
            if (DataPaths::isSafeRelativePath(relPath) && url.startsWith("https://")) {
                lib.artifact.path = relPath;
                lib.artifact.url = url;
                lib.artifact.sha1 = aObj.value("sha1").toString().trimmed().toLower();
                lib.artifact.size = static_cast<qint64>(aObj.value("size").toDouble(0));
            }
        } else if (!lDl.contains("classifiers")) {
            // Legacy Maven library without downloads block (e.g. older versions using default Mojang libraries URL)
            const QString relPath = mavenNameToRelativePath(lib.name);
            const QString baseUrl = lObj.value("url").toString("https://libraries.minecraft.net/").trimmed();
            if (!relPath.isEmpty() && baseUrl.startsWith("https://")) {
                lib.artifact.path = relPath;
                lib.artifact.url = baseUrl.endsWith('/') ? (baseUrl + relPath) : (baseUrl + "/" + relPath);
            }
        }

        // Legacy native classifier block: "natives": { "linux": "natives-linux" }
        const QJsonObject nativesMap = lObj.value("natives").toObject();
        if (nativesMap.contains(ctx.osName)) {
            const QString rawClassKey = nativesMap.value(ctx.osName).toString().trimmed();
            const QString classKey = resolveNativeClassifierTemplate(rawClassKey, ctx);
            const QJsonObject classifiers = lDl.value("classifiers").toObject();
            if (!classKey.isEmpty() && classifiers.contains(classKey) && classifiers.value(classKey).isObject()) {
                const QJsonObject nObj = classifiers.value(classKey).toObject();
                const QString nPath = nObj.value("path").toString().trimmed();
                const QString nUrl = nObj.value("url").toString().trimmed();
                if (DataPaths::isSafeRelativePath(nPath) && nUrl.startsWith("https://")) {
                    lib.hasNativeClassifier = true;
                    lib.nativeClassifierKey = classKey;
                    lib.nativeArtifact.path = nPath;
                    lib.nativeArtifact.url = nUrl;
                    lib.nativeArtifact.sha1 = nObj.value("sha1").toString().trimmed().toLower();
                    lib.nativeArtifact.size = static_cast<qint64>(nObj.value("size").toDouble(0));
                }
            }
        }

        // Extract exclusion rules (e.g. "extract": { "exclude": ["META-INF/"] })
        const QJsonArray exclArr = lObj.value("extract").toObject().value("exclude").toArray();
        for (const auto& ev : exclArr) {
            if (ev.isString() && !ev.toString().isEmpty()) {
                lib.extractExcludes.push_back(ev.toString());
            }
        }

        meta.libraries.push_back(lib);
    }

    // Modern structured arguments vs Legacy minecraftArguments
    if (root.contains("arguments") && root.value("arguments").isObject()) {
        meta.usesModernArguments = true;
        const QJsonObject argsObj = root.value("arguments").toObject();
        meta.jvmArguments = parseArgumentsArray(argsObj.value("jvm").toArray());
        meta.gameArguments = parseArgumentsArray(argsObj.value("game").toArray());
    } else if (root.contains("minecraftArguments") && root.value("minecraftArguments").isString()) {
        meta.usesModernArguments = false;
        meta.legacyMinecraftArguments = root.value("minecraftArguments").toString().trimmed();
    } else {
        if (errorOut) *errorOut = "Version metadata contains neither 'arguments' nor 'minecraftArguments'.";
        return false;
    }

    if (out) *out = meta;
    return true;
}

bool MinecraftMetadata::parseAssetIndexJson(const QByteArray& rawJson,
                                            const QString& assetIndexId,
                                            AssetIndexData* out,
                                            QString* errorOut) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = "Invalid asset index JSON: " + pe.errorString();
        return false;
    }

    const QJsonObject root = doc.object();
    const QJsonObject objects = root.value("objects").toObject();
    if (objects.isEmpty()) {
        if (errorOut) *errorOut = "Asset index JSON contains no objects.";
        return false;
    }

    AssetIndexData data;
    data.id = assetIndexId;
    data.isVirtual = root.value("virtual").toBool(false);
    data.mapToResources = root.value("map_to_resources").toBool(false);
    data.objects.reserve(objects.size());

    for (auto it = objects.constBegin(); it != objects.constEnd(); ++it) {
        if (!it.value().isObject()) continue;
        const QString logicalPath = it.key();
        if (!DataPaths::isSafeRelativePath(logicalPath)) {
            if (errorOut) *errorOut = "Blocked unsafe asset path in asset index: " + logicalPath;
            return false;
        }
        const QJsonObject o = it.value().toObject();
        const QString hash = o.value("hash").toString().trimmed().toLower();
        const qint64 size = static_cast<qint64>(o.value("size").toDouble(0));
        if (!isValidSha1Hex(hash) || size < 0) {
            if (errorOut) *errorOut = "Invalid asset object hash or size for: " + logicalPath;
            return false;
        }
        data.objects.push_back({logicalPath, hash, size});
    }

    if (out) *out = data;
    return true;
}

QVector<LibrarySpec> MinecraftMetadata::selectLibrariesForPlatform(const VersionPackageMetadata& meta,
                                                                   const PlatformRuleContext& ctx) {
    QVector<LibrarySpec> selected;
    selected.reserve(meta.libraries.size());
    for (const auto& lib : meta.libraries) {
        if (!evaluateRules(lib.rules, ctx)) continue;
        // Skip modern native jars intended for other architectures on Linux (e.g. natives-linux-arm64 on x86_64)
        if (lib.name.contains(":natives-linux-", Qt::CaseInsensitive)) {
            const bool isArm64Lib = lib.name.contains("arm64", Qt::CaseInsensitive) || lib.name.contains("aarch64", Qt::CaseInsensitive);
            const bool isArm32Lib = lib.name.contains("arm32", Qt::CaseInsensitive) || lib.name.contains("armv7", Qt::CaseInsensitive);
            const bool isX86Lib = lib.name.contains("x86", Qt::CaseInsensitive) && !lib.name.contains("x86_64", Qt::CaseInsensitive);
            if (ctx.osArch == "x86_64" && (isArm64Lib || isArm32Lib || isX86Lib)) continue;
            if (ctx.osArch == "aarch64" && !isArm64Lib) continue;
        }
        if (lib.artifact.isValid() || lib.hasNativeClassifier) {
            selected.push_back(lib);
        }
    }
    return selected;
}

} // namespace hiko
