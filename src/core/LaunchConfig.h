#pragma once

#include "Models.h"

#include <QStringList>

namespace hiko {

// Real memory recommendation, heap validation, structured JVM argument tokenization,
// and effective launch configuration resolution (Milestone 2.1, §12, §13).
// Never constructs shell command strings from user input.
class LaunchConfig {
public:
    static MemoryRecommendation computeRecommendedMemory(int totalRamMb, int availableRamMb);
    static MemoryValidationResult validateMemoryAllocation(int minRamMb,
                                                           int maxRamMb,
                                                           int totalRamMb,
                                                           int availableRamMb);
    static QStringList tokenizeJvmArgs(const QString& rawArgs);

    static EffectiveLaunchConfig resolveEffectiveConfig(const GameProfile& profile,
                                                        const GlobalSettings& settings,
                                                        const SystemProbeInfo& sysInfo,
                                                        const QVector<Account>& accounts,
                                                        const Account* globalActiveAccount,
                                                        const QVector<JavaRuntime>& runtimes,
                                                        const MinecraftJavaRequirement& javaReq);
};

} // namespace hiko
