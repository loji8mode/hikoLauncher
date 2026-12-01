#pragma once

#include "DataPaths.h"
#include "MinecraftMetadata.h"
#include "Models.h"

#include <QMap>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVector>

namespace hiko {

struct InstallerProcessorStep {
    QStringList sides;                      // Empty = all sides; else e.g. ["client"]
    QString jarMaven;                       // Processor main JAR Maven coordinate
    QStringList classpathMavens;            // Additional classpath JAR Maven coordinates
    QStringList args;                       // Raw argument templates ({KEY}, [maven], literals)
    QMap<QString, QString> expectedOutputs; // Raw output path expr -> expected SHA-1 expr
};

struct ForgeInstallProfile {
    int spec = 0;                           // Modern Forge/NeoForge spec >= 1
    QString profile;                        // "forge" or "NeoForge"
    QString version;                        // e.g. "1.20.1-forge-47.4.28" or "neoforge-21.1.268"
    QString minecraft;                      // Base MC version e.g. "1.20.1" or "1.21.1"
    QMap<QString, QString> clientData;      // data[key]["client"]
    QVector<LibrarySpec> libraries;         // Installer processor tool libraries
    QVector<InstallerProcessorStep> clientProcessors;
};

// Reusable modern Forge & NeoForge installer processor runner (spec >= 1, Milestone 2.3B & 2.3C).
// Runs client-side processors asynchronously via structured QProcess arguments (ZERO shell strings),
// validates generated outputs (SHA-1 / ZIP integrity), and skips redundant runs when valid outputs exist.
class ForgeInstallerProcessor : public QObject {
    Q_OBJECT
public:
    explicit ForgeInstallerProcessor(QObject* parent = nullptr);
    ~ForgeInstallerProcessor() override;

    // Pure deterministic parsing & validation helpers (unit-tested directly)
    static bool parseInstallProfileJson(const QByteArray& rawJson,
                                        ForgeInstallProfile* out,
                                        QString* errorOut = nullptr);

    static QString extractMainClassFromManifest(const QByteArray& manifestBytes);

    static bool resolveToken(const QString& rawToken,
                             const QMap<QString, QString>& clientData,
                             const QMap<QString, QString>& builtins,
                             const QString& librariesDir,
                             const QString& extractedDataDir,
                             QString* outValue,
                             QString* errorOut = nullptr);

    // Checks whether all required client processor outputs (PATCHED, MC_EXTRA, MC_SRG, MC_SLIM & declared outputs)
    // already exist on disk and pass SHA-1 / ZIP integrity checks.
    static bool areClientOutputsValid(const ForgeInstallProfile& profile,
                                      const QString& installerJarPath,
                                      const QString& minecraftJarPath,
                                      const QString& sharedDir,
                                      const QString& librariesDir,
                                      const QString& extractedDataDir,
                                      QStringList* missingOutputsOut = nullptr);

    // Extract a single archive entry safely (blocking traversal) into memory or disk
    static bool readZipEntryBytes(const QString& zipPath,
                                  const QString& entryPath,
                                  QByteArray* outBytes,
                                  QString* errorOut = nullptr);

    static bool extractZipEntryToFile(const QString& zipPath,
                                      const QString& entryPath,
                                      const QString& destFilePath,
                                      QString* errorOut = nullptr);

    bool isRunning() const { return m_running; }

    void runClientProcessors(const ForgeInstallProfile& profile,
                             const QString& javaExecutable,
                             const QString& installerJarPath,
                             const QString& minecraftJarPath,
                             const QString& sharedDir,
                             const QString& librariesDir,
                             const QString& extractedDataDir);

    void cancel();

signals:
    void stepProgress(int stepIndex, int totalSteps, const QString& label);
    void finished(bool ok, const QString& errorMessage);
    void logMessage(LogSeverity severity, const QString& source, const QString& message);

private:
    void runNextStep();
    void finishRun(bool ok, const QString& errorMessage);

    static QMap<QString, QString> buildBuiltins(const QString& installerJarPath,
                                                const QString& minecraftJarPath,
                                                const QString& sharedDir);
    static QString unquoteLiteral(const QString& s);

    bool m_running = false;
    bool m_cancelled = false;
    ForgeInstallProfile m_profile;
    QString m_javaExe;
    QString m_installerJar;
    QString m_mcJar;
    QString m_sharedDir;
    QString m_librariesDir;
    QString m_extractedDataDir;
    QMap<QString, QString> m_builtins;
    int m_currentStep = 0;
    QPointer<QProcess> m_proc;
    QStringList m_stepOutputTail;
};

} // namespace hiko
