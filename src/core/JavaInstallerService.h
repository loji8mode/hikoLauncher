#pragma once

#include "DataPaths.h"
#include "JavaRuntimeService.h"
#include "Models.h"
#include "NetworkRetryPolicy.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QObject>
#include <QPointer>

namespace hiko {

struct JavaInstallOffer {
    bool valid = false;
    int majorVersion = 0;
    QString semver;
    QString releaseName;
    QString vendor = "Eclipse Adoptium (Temurin)";
    QString architecture;
    QString archiveName;
    QString downloadUrl;
    QString sha256;
    qint64 sizeBytes = 0;
};

// Safe launcher-managed Java runtime installer using verified Eclipse Adoptium Temurin API v3.
// Installs strictly inside DataPaths::sharedJavaDir() with SHA-256 verification and
// path-traversal / unsafe-symlink archive extraction protection (Milestone 2.1, §10).
class JavaInstallerService : public QObject {
    Q_OBJECT
public:
    explicit JavaInstallerService(const DataPaths* paths,
                                  JavaRuntimeService* runtimeService,
                                  QObject* parent = nullptr);
    ~JavaInstallerService() override;

    static QString detectAdoptiumArch();
    static bool parseAdoptiumOffer(const QByteArray& rawJson,
                                   int requestedMajor,
                                   JavaInstallOffer* out,
                                   QString* errorOut = nullptr);
    static QString computeFileSha256(const QString& filePath, QString* errorOut = nullptr);
    static bool validateTarListingEntry(const QString& listingLine, QString* reasonOut = nullptr);
    static bool extractTarGzSafely(const QString& archivePath,
                                   const QString& targetStagingDir,
                                   QString* errorOut = nullptr);

    void queryAvailableRuntime(int majorVersion, bool offlineMode = false);
    void startInstall(const JavaInstallOffer& offer);
    void cancel();
    bool isBusy() const { return m_busy; }

signals:
    void offerReady(const JavaInstallOffer& offer);
    void offerFailed(const QString& errorMessage);
    void stageChanged(const QString& stageText);
    void downloadProgress(qint64 bytesReceived, qint64 bytesTotal);
    void installSucceeded(const QString& installedJavaPath, const QString& versionLabel);
    void installFailed(const QString& errorMessage);
    void installCancelled();
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    void cleanupTempFiles();

    const DataPaths* m_paths = nullptr;
    JavaRuntimeService* m_runtimeService = nullptr;
    QNetworkAccessManager m_nam;
    QPointer<QNetworkReply> m_activeReply;
    QPointer<RetryingHttpGet> m_metaGet;

    bool m_busy = false;
    bool m_cancelled = false;
    QString m_tempArchivePath;
    QString m_tempStagingDir;
};

} // namespace hiko
