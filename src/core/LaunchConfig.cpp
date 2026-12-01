#include "LaunchConfig.h"
#include "JavaRuntimeService.h"

#include <algorithm>

namespace hiko {

static int roundDownTo256(int mb) {
    return (mb / 256) * 256;
}

MemoryRecommendation LaunchConfig::computeRecommendedMemory(int totalRamMb, int availableRamMb) {
    MemoryRecommendation rec;
    const int total = std::max(totalRamMb, 2048);

    // Reserve healthy headroom for Linux kernel, desktop environment, and JVM non-heap/metaspace overhead
    if (total <= 4096) {
        rec.reservedOsMb = 1536;
        rec.recommendedMinMb = 512;
        rec.recommendedMaxMb = 1536;
        rec.safeCeilingMb = 2048;
    } else if (total <= 8192) {
        rec.reservedOsMb = 2560;
        rec.recommendedMinMb = 1024;
        rec.recommendedMaxMb = 3072;
        rec.safeCeilingMb = 4096;
    } else if (total <= 16384) {
        rec.reservedOsMb = 4096;
        rec.recommendedMinMb = 1024;
        rec.recommendedMaxMb = 4096;
        rec.safeCeilingMb = 8192;
    } else {
        rec.reservedOsMb = 6144;
        rec.recommendedMinMb = 1024;
        rec.recommendedMaxMb = 6144;
        rec.safeCeilingMb = std::min(12288, roundDownTo256(total - rec.reservedOsMb));
    }

    // Never recommend more than available RAM minus a safety buffer if available RAM is currently low
    if (availableRamMb > 1536) {
        const int availSafe = std::max(1024, roundDownTo256(availableRamMb - 1024));
        if (rec.recommendedMaxMb > availSafe) {
            rec.recommendedMaxMb = std::max(1024, availSafe);
        }
    }
    if (rec.recommendedMinMb > rec.recommendedMaxMb) {
        rec.recommendedMinMb = std::max(512, rec.recommendedMaxMb / 2);
    }
    return rec;
}

MemoryValidationResult LaunchConfig::validateMemoryAllocation(int minRamMb,
                                                              int maxRamMb,
                                                              int totalRamMb,
                                                              int availableRamMb) {
    MemoryValidationResult res;

    if (minRamMb < 256) {
        res.valid = false;
        res.message = "Minimum heap size (-Xms) must be at least 256 MB.";
        return res;
    }
    if (maxRamMb < 512) {
        res.valid = false;
        res.message = "Maximum heap size (-Xmx) must be at least 512 MB.";
        return res;
    }
    if (minRamMb > maxRamMb) {
        res.valid = false;
        res.message = QString("Minimum heap size (%1 MB) cannot exceed maximum heap size (%2 MB).")
                          .arg(minRamMb).arg(maxRamMb);
        return res;
    }
    if (totalRamMb > 0 && maxRamMb >= totalRamMb) {
        res.valid = false;
        res.message = QString("Maximum heap (%1 MB) equals or exceeds total system RAM (%2 MB).")
                          .arg(maxRamMb).arg(totalRamMb);
        return res;
    }

    const int remainingForOs = totalRamMb - maxRamMb;
    if (totalRamMb > 0 && remainingForOs < 2048) {
        res.valid = true;
        res.hasWarning = true;
        res.message = QString("Warning: Leaving only %1 MB for the operating system and JVM overhead may cause freezing or OOM kills. "
                              "Note: JVM -Xmx limits Java heap only, not total process memory.")
                          .arg(remainingForOs);
        return res;
    }
    if (totalRamMb > 0 && maxRamMb > static_cast<int>(totalRamMb * 0.70)) {
        res.valid = true;
        res.hasWarning = true;
        res.message = QString("Warning: Maximum heap (%1 MB) exceeds 70%% of system RAM (%2 MB). "
                              "Excessive heap can worsen GC pauses and OS swapping (total process memory will exceed -Xmx).")
                          .arg(maxRamMb).arg(totalRamMb);
        return res;
    }
    if (availableRamMb > 0 && maxRamMb > availableRamMb) {
        res.valid = true;
        res.hasWarning = true;
        res.message = QString("Notice: Maximum heap (%1 MB) exceeds currently available RAM (%2 MB). "
                              "Close background applications or lower -Xmx if memory pressure occurs.")
                          .arg(maxRamMb).arg(availableRamMb);
        return res;
    }

    res.valid = true;
    res.hasWarning = false;
    res.message = QString("Valid heap configuration (%1–%2 MB). Note: -Xmx configures Java heap only; actual OS memory usage includes JVM metaspace and native buffers.")
                      .arg(minRamMb).arg(maxRamMb);
    return res;
}

QStringList LaunchConfig::tokenizeJvmArgs(const QString& rawArgs) {
    QStringList args;
    QString cur;
    bool inDouble = false;
    bool inSingle = false;
    bool escaped = false;

    for (int i = 0; i < rawArgs.size(); ++i) {
        const QChar c = rawArgs[i];
        if (escaped) {
            cur.append(c);
            escaped = false;
            continue;
        }
        if (c == '\\' && !inSingle) {
            escaped = true;
            continue;
        }
        if (c == '"' && !inSingle) {
            inDouble = !inDouble;
            continue;
        }
        if (c == '\'' && !inDouble) {
            inSingle = !inSingle;
            continue;
        }
        if (c.isSpace() && !inDouble && !inSingle) {
            if (!cur.isEmpty()) {
                args.push_back(cur);
                cur.clear();
            }
            continue;
        }
        cur.append(c);
    }
    if (!cur.isEmpty()) args.push_back(cur);
    return args;
}

EffectiveLaunchConfig LaunchConfig::resolveEffectiveConfig(const GameProfile& profile,
                                                           const GlobalSettings& settings,
                                                           const SystemProbeInfo& sysInfo,
                                                           const QVector<Account>& accounts,
                                                           const Account* globalActiveAccount,
                                                           const QVector<JavaRuntime>& runtimes,
                                                           const MinecraftJavaRequirement& javaReq) {
    EffectiveLaunchConfig cfg;
    cfg.profileId = profile.id;
    cfg.profileName = profile.name;
    cfg.mcVersion = profile.mcVersion;
    cfg.loader = profile.loader;

    // 1. Account resolution (profile override vs global active)
    const Account* effectiveAcc = nullptr;
    if (!profile.accountOverrideId.isEmpty()) {
        for (const auto& a : accounts) {
            if (a.id == profile.accountOverrideId) {
                effectiveAcc = &a;
                cfg.accountIsOverride = true;
                break;
            }
        }
    }
    if (!effectiveAcc) {
        effectiveAcc = globalActiveAccount;
        cfg.accountIsOverride = false;
    }

    if (effectiveAcc) {
        cfg.hasAccount = true;
        cfg.accountId = effectiveAcc->id;
        cfg.accountUsername = effectiveAcc->username;
        cfg.accountType = effectiveAcc->type;
        cfg.accountSummary = QString("%1 (%2%3)")
                                 .arg(effectiveAcc->username,
                                      accountTypeName(effectiveAcc->type),
                                      cfg.accountIsOverride ? ", Profile Override" : ", Global Active");
    } else {
        cfg.hasAccount = false;
        cfg.accountSummary = "No account configured (create a local account in Settings → Accounts)";
    }

    // 2. Java selection
    cfg.javaSelection = JavaRuntimeService::selectJavaForProfile(profile, settings, runtimes, javaReq);

    // 3. Memory resolution
    const auto rec = computeRecommendedMemory(sysInfo.totalRamMb, sysInfo.availableRamMb);
    if (profile.useGlobalMemory) {
        cfg.memoryIsOverride = false;
        cfg.memoryIsAuto = settings.autoRamAllocation;
        cfg.minRamMb = settings.autoRamAllocation ? rec.recommendedMinMb : settings.globalMinRamMb;
        cfg.maxRamMb = settings.autoRamAllocation ? rec.recommendedMaxMb : settings.globalMaxRamMb;
    } else {
        cfg.memoryIsOverride = true;
        cfg.memoryIsAuto = false;
        cfg.minRamMb = profile.minRamMb;
        cfg.maxRamMb = profile.maxRamMb;
    }
    cfg.memoryValidation = validateMemoryAllocation(cfg.minRamMb, cfg.maxRamMb, sysInfo.totalRamMb, sysInfo.availableRamMb);

    // 4. Structured JVM argument list (no shell string concatenation!)
    cfg.jvmArgsAreOverride = !profile.useGlobalJvmArgs;
    cfg.rawExtraJvmArgs = profile.useGlobalJvmArgs ? settings.globalJvmArgs : profile.customJvmArgs;
    cfg.jvmArguments.push_back(QString("-Xms%1M").arg(cfg.minRamMb));
    cfg.jvmArguments.push_back(QString("-Xmx%1M").arg(cfg.maxRamMb));
    const QStringList extraTokens = tokenizeJvmArgs(cfg.rawExtraJvmArgs);
    for (const QString& tok : extraTokens) {
        // Avoid duplicating explicit -Xms / -Xmx if already handled above
        if (tok.startsWith("-Xms") || tok.startsWith("-Xmx")) continue;
        cfg.jvmArguments.push_back(tok);
    }

    // 5. Window configuration
    cfg.windowIsOverride = !profile.useGlobalWindow;
    const QString wStr = profile.useGlobalWindow ? settings.defaultGameWidth : profile.windowWidth;
    const QString hStr = profile.useGlobalWindow ? settings.defaultGameHeight : profile.windowHeight;
    bool wOk = false, hOk = false;
    const int parsedW = wStr.toInt(&wOk);
    const int parsedH = hStr.toInt(&hOk);
    cfg.windowWidth = (wOk && parsedW >= 320 && parsedW <= 7680) ? parsedW : 1280;
    cfg.windowHeight = (hOk && parsedH >= 240 && parsedH <= 4320) ? parsedH : 720;
    cfg.startMaximized = profile.useGlobalWindow ? settings.defaultMaximized : profile.startMaximized;
    cfg.fullscreen = profile.useGlobalWindow ? settings.defaultFullscreen : profile.fullscreen;

    // 6. Linux wrapper integrations
    cfg.perfIsOverride = !profile.useGlobalPerf;
    cfg.gameModeAvailable = sysInfo.hasGameMode;
    cfg.mangoHudAvailable = sysInfo.hasMangoHud;
    cfg.useGameMode = (profile.useGlobalPerf ? settings.useGameMode : profile.enableGameMode) && sysInfo.hasGameMode;
    cfg.useMangoHud = (profile.useGlobalPerf ? settings.useMangoHud : profile.enableMangoHud) && sysInfo.hasMangoHud;

    return cfg;
}

} // namespace hiko
