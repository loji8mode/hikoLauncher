#pragma once

#include "Models.h"
#include <QVector>

namespace hiko {

class MockData {
public:
    static SystemProbeInfo probeSystemReadOnly();
    static QVector<JavaRuntime> detectJavaRuntimesReadOnly();

    static QVector<Account> createAccounts();
    static QVector<LaunchTarget> createLaunchTargets();
    static QVector<ContentProject> createContentProjects();
    static QVector<ProviderConfig> createProviders();
    static QVector<TemplateItem> createTemplates();
    static QVector<LocalServer> createLocalServers();
    static QVector<ServerModAnalysisItem> createSampleModAnalysis(const QString& instanceName);
    static QVector<TaskItem> createTasks();
    static QVector<BackupItem> createBackups();
    static QVector<LogEntry> createInitialLogs();
};

} // namespace hiko
