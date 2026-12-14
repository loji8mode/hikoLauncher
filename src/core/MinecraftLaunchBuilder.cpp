#include "MinecraftLaunchBuilder.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>

namespace hiko {

QString MinecraftLaunchBuilder::offlineUuidForUsername(const QString& username) {
    // Reimplements Java UUID.nameUUIDFromBytes("OfflinePlayer:" + username) (RFC 4122 UUIDv3 MD5)
    // Referenced from Prism Launcher MinecraftAccount::uuidFromUsername (rev 5c7ad67d, GPL-3.0-only).
    const QByteArray input = QString("OfflinePlayer:%1").arg(username).toUtf8();
    QByteArray digest = QCryptographicHash::hash(input, QCryptographicHash::Md5);
    digest[6] = static_cast<char>((static_cast<unsigned char>(digest[6]) & 0x0f) | 0x30); // version 3
    digest[8] = static_cast<char>((static_cast<unsigned char>(digest[8]) & 0x3f) | 0x80); // IETF variant
    return QUuid::fromRfc4122(digest).toString(QUuid::Id128).toLower();
}

static QString substitutePlaceholders(const QString& input,
                                      const QMap<QString, QString>& vars,
                                      QStringList* unresolvedOut) {
    static const QRegularExpression rx(QStringLiteral("\\$\\{([^}]+)\\}"));
    QString out;
    int lastPos = 0;
    auto it = rx.globalMatch(input);
    while (it.hasNext()) {
        const auto m = it.next();
        out.append(input.mid(lastPos, m.capturedStart() - lastPos));
        const QString key = m.captured(1);
        if (vars.contains(key)) {
            out.append(vars.value(key));
        } else {
            out.append(m.captured(0));
            if (unresolvedOut && !unresolvedOut->contains(m.captured(0))) {
                unresolvedOut->push_back(m.captured(0));
            }
        }
        lastPos = m.capturedEnd();
    }
    out.append(input.mid(lastPos));
    return out;
}

QString MinecraftLaunchBuilder::redactSensitiveArguments(const QStringList& args) {
    QStringList safe;
    safe.reserve(args.size());
    bool maskNext = false;
    for (const QString& a : args) {
        if (maskNext) {
            safe.push_back("[REDACTED]");
            maskNext = false;
            continue;
        }
        if (a == "--accessToken" || a == "--xuid" || a == "--clientId" || a == "--session") {
            safe.push_back(a);
            maskNext = true;
            continue;
        }
        if (a.startsWith("-Dhiko.cosmetic.bridgeToken=")) {
            safe.push_back(QStringLiteral("-Dhiko.cosmetic.bridgeToken=[REDACTED]"));
            continue;
        }
        safe.push_back(a);
    }
    return safe.join(' ');
}

BuiltLaunchCommand MinecraftLaunchBuilder::buildCommand(const LaunchBuildInput& input) {
    BuiltLaunchCommand res;
    res.workingDirectory = input.gameDirectory;
    res.nativesDirectory = input.nativesDirectory;

    const auto& cfg = input.effectiveConfig;
    const auto& meta = input.versionMeta;

    // 1. Strictly enforce official Microsoft account + verified Minecraft: Java Edition entitlement (§5).
    // No settings flag, environment variable, CLI argument, or legacy/imported local DB record may bypass this!
    if (!cfg.hasAccount || cfg.accountUsername.trimmed().isEmpty()) {
        res.errorMessage = "No Microsoft account selected. Sign in with an official Microsoft account owning Minecraft: Java Edition in Settings → Accounts before launching.";
        return res;
    }
    if (cfg.accountType != AccountType::Microsoft) {
        res.errorMessage = "Local offline accounts cannot launch Minecraft in hikoLauncher. "
                           "Your existing instances, worlds, and backups are preserved — sign in with an official "
                           "Microsoft account owning Minecraft: Java Edition in Settings → Accounts to launch.";
        return res;
    }
    if (!input.microsoftOwnsJava) {
        res.errorMessage = "This Microsoft account does not have a verified Minecraft: Java Edition entitlement. "
                           "hikoLauncher does not bypass official entitlement checks.";
        return res;
    }
    const QString cleanUuid = input.microsoftUuid.trimmed().toLower().remove('-');
    static const QRegularExpression uuidRx(QStringLiteral("^[0-9a-f]{32}$"));
    if (!uuidRx.match(cleanUuid).hasMatch()) {
        res.errorMessage = "Microsoft account is missing a valid official Minecraft UUID. Please reauthenticate in Settings → Accounts.";
        return res;
    }
    const QString tokStr = QString::fromUtf8(input.microsoftAccessToken).trimmed();
    QString effectiveAccessToken;
    if (!tokStr.isEmpty() && tokStr != QStringLiteral("0")) {
        effectiveAccessToken = tokStr;
    } else if (input.allowVerifiedOfflinePlay && !input.microsoftLastVerifiedAt.trimmed().isEmpty()) {
        // Explicit offline singleplayer continuity strictly for a previously genuinely authenticated & entitled MSA.
        // Never allows arbitrary usernames, unentitled accounts, or local offline profiles.
        effectiveAccessToken = QStringLiteral("0");
    } else {
        res.errorMessage = "Microsoft session token is missing or expired. Please refresh or reauthenticate in Settings → Accounts.";
        return res;
    }
    const QString effectiveUuid = cleanUuid;
    const QString effectiveUserType = QStringLiteral("msa");
    const QString effectiveXuid = input.microsoftXuid.trimmed();
    const QString effectiveClientId = input.microsoftClientId.trimmed();

    // 2. Validate Java & memory
    if (!cfg.javaSelection.found || cfg.javaSelection.executablePath.isEmpty()) {
        res.errorMessage = cfg.javaSelection.statusMessage.isEmpty()
                               ? "No compatible Java runtime available."
                               : cfg.javaSelection.statusMessage;
        return res;
    }
    if (!cfg.javaSelection.compatible) {
        res.errorMessage = cfg.javaSelection.statusMessage;
        return res;
    }
    if (!cfg.memoryValidation.valid) {
        res.errorMessage = cfg.memoryValidation.message;
        return res;
    }
    if (meta.mainClass.isEmpty()) {
        res.errorMessage = "Version metadata is missing mainClass.";
        return res;
    }

    // 3. Build classpath cleanly (all platform-selected library artifacts + client JAR)
    PlatformRuleContext ctx = input.platform;
    ctx.features.insert("is_demo_user", false);
    ctx.features.insert("has_custom_resolution", !cfg.fullscreen && !cfg.startMaximized && cfg.windowWidth > 0 && cfg.windowHeight > 0);
    ctx.features.insert("has_quick_plays_support", false);
    ctx.features.insert("is_quick_play_singleplayer", false);
    ctx.features.insert("is_quick_play_multiplayer", false);
    ctx.features.insert("is_quick_play_realms", false);

    const auto selectedLibs = MinecraftMetadata::selectLibrariesForPlatform(meta, ctx);
    QStringList cpEntries;
    QSet<QString> seenCp;
    for (const auto& lib : selectedLibs) {
        if (lib.artifact.isValid()) {
            const QString jarPath = QDir::cleanPath(input.librariesDirectory + "/" + lib.artifact.path);
            if (!seenCp.contains(jarPath)) {
                seenCp.insert(jarPath);
                cpEntries.push_back(jarPath);
            }
        }
    }
    const QString cleanClientJar = QDir::cleanPath(input.clientJarPath);
    QString addedExtraJarFileName;
    if (!meta.skipVanillaClientJarOnClasspath && !cleanClientJar.isEmpty() && !seenCp.contains(cleanClientJar)) {
        cpEntries.push_back(cleanClientJar);
    } else if (meta.skipVanillaClientJarOnClasspath && meta.usesModernArguments && !input.librariesDirectory.isEmpty()) {
        // Forge / NeoForge BootstrapLauncher omits the obfuscated vanilla client JAR from -cp to avoid
        // JPMS split-package errors, but standard mods (including CustomSkinLoader's MixinConfigPlugin
        // and VersionMetadataReader) read Minecraft's "version.json" via SystemClassLoader.getResource().
        // Expose Forge/NeoForge's own resource-only client-<mc>-<form>-extra.jar (zero .class files) on
        // -cp AND append its filename to -DignoreList so BootstrapLauncher keeps the module layer clean.
        QString fmlMcVer;
        QString fmlFormVer;
        QString prevGameArg;
        for (const auto& ca : meta.gameArguments) {
            if (!MinecraftMetadata::evaluateRules(ca.rules, ctx)) continue;
            for (const QString& rawVal : ca.values) {
                if (prevGameArg == "--fml.mcVersion") fmlMcVer = rawVal.trimmed();
                else if (prevGameArg == "--fml.neoFormVersion" || prevGameArg == "--fml.mcpVersion") fmlFormVer = rawVal.trimmed();
                prevGameArg = rawVal.trimmed();
            }
        }
        if (!fmlMcVer.isEmpty() && !fmlFormVer.isEmpty()) {
            const QString coord = fmlMcVer + "-" + fmlFormVer;
            const QString extraJar = QDir::cleanPath(
                input.librariesDirectory + "/net/minecraft/client/" + coord + "/client-" + coord + "-extra.jar");
            if (QFileInfo::exists(extraJar) && !seenCp.contains(extraJar)) {
                seenCp.insert(extraJar);
                cpEntries.push_back(extraJar);
                addedExtraJarFileName = QFileInfo(extraJar).fileName();
            }
        }
    }

    const QString classpathStr = cpEntries.join(':');
    res.offlinePlayerUuid = effectiveUuid;

    // 4. Populate official Mojang placeholder mapping (never exposes real credentials in logs)
    QMap<QString, QString> vars;
    vars.insert("natives_directory", input.nativesDirectory);
    vars.insert("launcher_name", "hikoLauncher");
    vars.insert("launcher_version", "0.7.0");
    vars.insert("classpath", classpathStr);
    vars.insert("classpath_separator", ":");
    vars.insert("library_directory", input.librariesDirectory);
    vars.insert("auth_player_name", cfg.accountUsername);
    vars.insert("version_name", meta.id);
    vars.insert("game_directory", input.gameDirectory);
    vars.insert("assets_root", input.assetsRootDirectory);
    vars.insert("game_assets", input.gameAssetsDirectory.isEmpty() ? input.assetsRootDirectory : input.gameAssetsDirectory);
    vars.insert("assets_index_name", meta.assetsId.isEmpty() ? meta.assetIndex.id : meta.assetsId);
    vars.insert("auth_uuid", effectiveUuid);
    // Official Microsoft accounts receive genuine in-memory Minecraft Services token; local accounts receive sentinel "0".
    vars.insert("auth_access_token", effectiveAccessToken);
    vars.insert("auth_session", effectiveAccessToken);
    vars.insert("user_type", effectiveUserType);
    vars.insert("version_type", meta.type.isEmpty() ? "release" : meta.type);
    vars.insert("user_properties", "{}");
    vars.insert("resolution_width", QString::number(cfg.windowWidth));
    vars.insert("resolution_height", QString::number(cfg.windowHeight));
    vars.insert("clientid", effectiveClientId);
    vars.insert("auth_xuid", effectiveXuid);

    // 5. Build structured JVM arguments (unconditionally strip ALL -Dminecraft.api.* authlib overrides!)
    QStringList javaArgs;
    for (const QString& a : cfg.jvmArguments) {
        if (a.isEmpty()) continue;
        if (a.startsWith("-Dminecraft.api.", Qt::CaseInsensitive)) {
            continue;
        }
        javaArgs.push_back(a);
    }
    for (const QString& a : input.extraJvmArguments) {
        if (a.isEmpty()) continue;
        if (a.startsWith("-Dminecraft.api.", Qt::CaseInsensitive)) {
            continue;
        }
        javaArgs.push_back(a);
    }

    // Logging client XML argument if present and downloaded
    if (meta.logging.present && !meta.logging.argument.isEmpty() && !input.logConfigFilePath.isEmpty() &&
        QFileInfo::exists(input.logConfigFilePath)) {
        QString logArg = meta.logging.argument;
        logArg.replace("${path}", input.logConfigFilePath);
        javaArgs.push_back(logArg);
    }

    bool hasCpFlag = false;
    bool hasNativesProp = false;
    if (meta.usesModernArguments && !meta.jvmArguments.isEmpty()) {
        for (const auto& ca : meta.jvmArguments) {
            if (!MinecraftMetadata::evaluateRules(ca.rules, ctx)) continue;
            for (const QString& rawVal : ca.values) {
                QString resolved = substitutePlaceholders(rawVal, vars, &res.unresolvedPlaceholders);
                if (resolved == "-cp" || resolved == "-classpath") hasCpFlag = true;
                if (resolved.startsWith("-Djava.library.path=")) hasNativesProp = true;
                if (!addedExtraJarFileName.isEmpty() && resolved.startsWith("-DignoreList=")) {
                    const QString existingList = resolved.mid(QString("-DignoreList=").size());
                    const QStringList items = existingList.split(',', Qt::SkipEmptyParts);
                    if (!items.contains(addedExtraJarFileName)) {
                        resolved += (existingList.isEmpty() ? "" : ",") + addedExtraJarFileName;
                    }
                }
                javaArgs.push_back(resolved);
            }
        }
    }

    if (!hasNativesProp) {
        javaArgs.push_back("-Djava.library.path=" + input.nativesDirectory);
    }
    if (!hasCpFlag) {
        javaArgs.push_back("-cp");
        javaArgs.push_back(classpathStr);
    }

    // 6. Main class
    javaArgs.push_back(meta.mainClass);

    // 7. Build structured Game arguments (modern array OR legacy minecraftArguments)
    bool hasWidthArg = false;
    bool hasFullscreenArg = false;
    if (meta.usesModernArguments) {
        for (const auto& ca : meta.gameArguments) {
            if (!MinecraftMetadata::evaluateRules(ca.rules, ctx)) continue;
            for (const QString& rawVal : ca.values) {
                const QString resolved = substitutePlaceholders(rawVal, vars, &res.unresolvedPlaceholders);
                if (resolved == "--width") hasWidthArg = true;
                if (resolved == "--fullscreen") hasFullscreenArg = true;
                javaArgs.push_back(resolved);
            }
        }
    } else {
        const QStringList legacyTokens = meta.legacyMinecraftArguments.split(' ', Qt::SkipEmptyParts);
        for (const QString& rawVal : legacyTokens) {
            const QString resolved = substitutePlaceholders(rawVal, vars, &res.unresolvedPlaceholders);
            if (resolved == "--width") hasWidthArg = true;
            if (resolved == "--fullscreen") hasFullscreenArg = true;
            javaArgs.push_back(resolved);
        }
    }

    // Apply window preferences cleanly
    if (cfg.fullscreen && !hasFullscreenArg) {
        javaArgs.push_back("--fullscreen");
    } else if (!cfg.fullscreen && !cfg.startMaximized && !hasWidthArg && cfg.windowWidth > 0 && cfg.windowHeight > 0) {
        javaArgs.push_back("--width");
        javaArgs.push_back(QString::number(cfg.windowWidth));
        javaArgs.push_back("--height");
        javaArgs.push_back(QString::number(cfg.windowHeight));
    }

    if (!input.quickPlayMultiplayer.trimmed().isEmpty()) {
        javaArgs.push_back("--quickPlayMultiplayer");
        javaArgs.push_back(input.quickPlayMultiplayer.trimmed());
    }
    if (!input.quickPlaySingleplayer.trimmed().isEmpty()) {
        javaArgs.push_back("--quickPlaySingleplayer");
        javaArgs.push_back(input.quickPlaySingleplayer.trimmed());
    }

    // Reject any unresolved ${...} placeholders
    if (!res.unresolvedPlaceholders.isEmpty()) {
        res.errorMessage = QString("Unresolved launch argument placeholders detected: %1")
                               .arg(res.unresolvedPlaceholders.join(", "));
        return res;
    }

    // 8. Wrap cleanly with Linux performance wrappers (structured program + QStringList, ZERO shell!)
    QString finalProgram = cfg.javaSelection.executablePath;
    QStringList finalArgs = javaArgs;

    if (cfg.useMangoHud && cfg.mangoHudAvailable) {
        const QString mh = QStandardPaths::findExecutable("mangohud");
        if (!mh.isEmpty()) {
            finalArgs.prepend(finalProgram);
            finalProgram = mh;
        }
    }
    if (cfg.useGameMode && cfg.gameModeAvailable) {
        const QString gm = QStandardPaths::findExecutable("gamemoderun");
        if (!gm.isEmpty()) {
            finalArgs.prepend(finalProgram);
            finalProgram = gm;
        }
    }

    res.program = finalProgram;
    res.arguments = finalArgs;
    res.redactedDisplaySummary = finalProgram + " " + redactSensitiveArguments(finalArgs);
    res.ok = true;
    return res;
}

} // namespace hiko
