#include "ForgeInstallerProcessor.h"
#include "DownloadManager.h"
#include "ProcessSignalGuard.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace hiko {

ForgeInstallerProcessor::ForgeInstallerProcessor(QObject* parent) : QObject(parent) {}

ForgeInstallerProcessor::~ForgeInstallerProcessor() {
    m_cancelled = true;
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->kill();
        m_proc->waitForFinished(1000);
    }
}

QString ForgeInstallerProcessor::unquoteLiteral(const QString& s) {
    if (s.size() >= 2 && s.startsWith('\'') && s.endsWith('\'')) {
        return s.mid(1, s.size() - 2);
    }
    return s;
}

QMap<QString, QString> ForgeInstallerProcessor::buildBuiltins(const QString& installerJarPath,
                                                              const QString& minecraftJarPath,
                                                              const QString& sharedDir) {
    QMap<QString, QString> b;
    b.insert("SIDE", "client");
    b.insert("MINECRAFT_JAR", QDir::cleanPath(minecraftJarPath));
    b.insert("INSTALLER", QDir::cleanPath(installerJarPath));
    b.insert("ROOT", QDir::cleanPath(sharedDir));
    return b;
}

bool ForgeInstallerProcessor::parseInstallProfileJson(const QByteArray& rawJson,
                                                      ForgeInstallProfile* out,
                                                      QString* errorOut) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawJson, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = "Invalid install_profile.json: " + pe.errorString();
        return false;
    }

    const QJsonObject root = doc.object();
    const int spec = root.value("spec").toInt(-1);
    if (spec < 1) {
        if (errorOut) {
            *errorOut = "Unsupported historical Forge installer format (pre-spec 1 / legacy 1.12.2 or older). "
                        "Milestone 2.3 supports modern spec >= 1 Forge and NeoForge installers (Minecraft 1.13–1.21.x, including 1.20.1 and 1.21.1).";
        }
        return false;
    }

    ForgeInstallProfile prof;
    prof.spec = spec;
    prof.profile = root.value("profile").toString().trimmed();
    prof.version = root.value("version").toString().trimmed();
    prof.minecraft = root.value("minecraft").toString().trimmed();

    if (prof.minecraft.isEmpty() || !DataPaths::isValidVersionId(prof.minecraft)) {
        if (errorOut) *errorOut = "install_profile.json has missing or unsafe 'minecraft' version.";
        return false;
    }
    if (prof.version.isEmpty() || !DataPaths::isValidVersionId(prof.version)) {
        if (errorOut) *errorOut = "install_profile.json has missing or unsafe 'version'.";
        return false;
    }

    // Parse data map (client values)
    const QJsonObject dataObj = root.value("data").toObject();
    for (auto it = dataObj.constBegin(); it != dataObj.constEnd(); ++it) {
        if (!it.value().isObject()) continue;
        const QString val = it.value().toObject().value("client").toString().trimmed();
        if (!val.isEmpty()) {
            prof.clientData.insert(it.key(), val);
        }
    }

    // Parse installer libraries
    const QJsonArray libsArr = root.value("libraries").toArray();
    for (const auto& lv : libsArr) {
        if (!lv.isObject()) continue;
        const QJsonObject lObj = lv.toObject();
        LibrarySpec lib;
        lib.name = lObj.value("name").toString().trimmed();
        if (lib.name.isEmpty()) continue;

        const QJsonObject artObj = lObj.value("downloads").toObject().value("artifact").toObject();
        if (!artObj.isEmpty()) {
            const QString relPath = artObj.value("path").toString().trimmed();
            const QString url = artObj.value("url").toString().trimmed();
            if (!DataPaths::isSafeRelativePath(relPath)) {
                if (errorOut) *errorOut = "Blocked unsafe installer library path: " + relPath;
                return false;
            }
            lib.artifact.path = relPath;
            lib.artifact.sha1 = artObj.value("sha1").toString().trimmed().toLower();
            lib.artifact.size = static_cast<qint64>(artObj.value("size").toDouble(0));
            if (url.isEmpty()) {
                lib.artifact.isLocalGenerated = true;
            } else if (url.startsWith("https://")) {
                lib.artifact.url = url;
            } else {
                if (errorOut) *errorOut = "Blocked non-HTTPS installer library URL: " + url;
                return false;
            }
        } else {
            const QString relPath = MinecraftMetadata::mavenNameToRelativePath(lib.name);
            if (relPath.isEmpty()) continue;
            lib.artifact.path = relPath;
            const QString repo = lObj.value("url").toString().trimmed();
            if (repo.startsWith("https://")) {
                lib.artifact.url = repo.endsWith('/') ? (repo + relPath) : (repo + "/" + relPath);
            } else {
                lib.artifact.isLocalGenerated = true;
            }
        }
        prof.libraries.push_back(lib);
    }

    // Parse processors (filter to client-applicable steps in exact declared order)
    const QJsonArray procsArr = root.value("processors").toArray();
    for (const auto& pv : procsArr) {
        if (!pv.isObject()) continue;
        const QJsonObject pObj = pv.toObject();
        InstallerProcessorStep step;

        bool appliesToClient = true;
        if (pObj.contains("sides") && pObj.value("sides").isArray()) {
            appliesToClient = false;
            for (const auto& sv : pObj.value("sides").toArray()) {
                const QString s = sv.toString().trimmed();
                if (!s.isEmpty()) step.sides.push_back(s);
                if (s == "client") appliesToClient = true;
            }
        }
        if (!appliesToClient) continue;

        step.jarMaven = pObj.value("jar").toString().trimmed();
        if (step.jarMaven.isEmpty()) {
            if (errorOut) *errorOut = "Processor entry is missing required 'jar' Maven coordinate.";
            return false;
        }
        for (const auto& cv : pObj.value("classpath").toArray()) {
            const QString c = cv.toString().trimmed();
            if (!c.isEmpty()) step.classpathMavens.push_back(c);
        }
        for (const auto& av : pObj.value("args").toArray()) {
            step.args.push_back(av.toString());
        }
        const QJsonObject outsObj = pObj.value("outputs").toObject();
        for (auto it = outsObj.constBegin(); it != outsObj.constEnd(); ++it) {
            step.expectedOutputs.insert(it.key(), it.value().toString());
        }
        prof.clientProcessors.push_back(step);
    }

    if (out) *out = prof;
    return true;
}

QString ForgeInstallerProcessor::extractMainClassFromManifest(const QByteArray& manifestBytes) {
    // Handle RFC/JAR manifest 72-byte line continuations ("\r\n " or "\n ")
    QString text = QString::fromUtf8(manifestBytes);
    text.replace("\r\n ", "");
    text.replace("\n ", "");
    text.replace("\r\n", "\n");

    for (const QString& line : text.split('\n')) {
        if (line.startsWith("Main-Class:", Qt::CaseInsensitive)) {
            return line.mid(11).trimmed();
        }
    }
    return {};
}

bool ForgeInstallerProcessor::resolveToken(const QString& rawToken,
                                           const QMap<QString, QString>& clientData,
                                           const QMap<QString, QString>& builtins,
                                           const QString& librariesDir,
                                           const QString& extractedDataDir,
                                           QString* outValue,
                                           QString* errorOut) {
    QString val = rawToken;

    // 1. Expand {KEY} placeholders (either built-ins or install_profile.data[KEY].client)
    if (val.size() >= 3 && val.startsWith('{') && val.endsWith('}')) {
        const QString key = val.mid(1, val.size() - 2);
        if (builtins.contains(key)) {
            if (outValue) *outValue = builtins.value(key);
            return true;
        }
        if (!clientData.contains(key)) {
            if (errorOut) *errorOut = "Unresolved installer processor variable: " + rawToken;
            return false;
        }
        val = clientData.value(key);
    } else if (val.contains('{') && val.contains('}')) {
        // Inline substitution (e.g. "{ROOT}/libraries/...")
        for (auto it = builtins.constBegin(); it != builtins.constEnd(); ++it) {
            val.replace("{" + it.key() + "}", it.value());
        }
        for (auto it = clientData.constBegin(); it != clientData.constEnd(); ++it) {
            const QString placeholder = "{" + it.key() + "}";
            if (val.contains(placeholder)) {
                QString sub;
                if (!resolveToken(placeholder, clientData, builtins, librariesDir, extractedDataDir, &sub, errorOut)) {
                    return false;
                }
                val.replace(placeholder, sub);
            }
        }
        if (val.contains('{') && val.contains('}')) {
            if (errorOut) *errorOut = "Unresolved inline installer variable in token: " + rawToken;
            return false;
        }
        if (outValue) *outValue = val;
        return true;
    }

    // 2. Quoted literal: '20230612.114412' or 'de86b035...'
    if (val.size() >= 2 && val.startsWith('\'') && val.endsWith('\'')) {
        if (outValue) *outValue = unquoteLiteral(val);
        return true;
    }

    // 3. Maven coordinate reference: [group:artifact:version[:classifier][@ext]]
    if (val.size() >= 5 && val.startsWith('[') && val.endsWith(']')) {
        const QString coord = val.mid(1, val.size() - 2);
        const QString relPath = MinecraftMetadata::mavenNameToRelativePath(coord);
        if (relPath.isEmpty()) {
            if (errorOut) *errorOut = "Invalid Maven coordinate in processor token: " + val;
            return false;
        }
        const QString absPath = QDir::cleanPath(librariesDir + "/" + relPath);
        if (!DataPaths::isPathStrictlyInside(librariesDir, absPath)) {
            if (errorOut) *errorOut = "Blocked path traversal in processor Maven coordinate: " + val;
            return false;
        }
        if (outValue) *outValue = absPath;
        return true;
    }

    // 4. Archive-extracted resource path: /data/client.lzma
    if (val.startsWith('/')) {
        const QString rel = val.mid(1);
        if (!DataPaths::isSafeRelativePath(rel)) {
            if (errorOut) *errorOut = "Blocked unsafe installer archive data path: " + val;
            return false;
        }
        const QString absPath = QDir::cleanPath(extractedDataDir + "/" + rel);
        if (!DataPaths::isPathStrictlyInside(extractedDataDir, absPath)) {
            if (errorOut) *errorOut = "Blocked path escape in extracted installer resource: " + val;
            return false;
        }
        if (outValue) *outValue = absPath;
        return true;
    }

    if (outValue) *outValue = val;
    return true;
}

bool ForgeInstallerProcessor::areClientOutputsValid(const ForgeInstallProfile& profile,
                                                    const QString& installerJarPath,
                                                    const QString& minecraftJarPath,
                                                    const QString& sharedDir,
                                                    const QString& librariesDir,
                                                    const QString& extractedDataDir,
                                                    QStringList* missingOutputsOut) {
    const auto builtins = buildBuiltins(installerJarPath, minecraftJarPath, sharedDir);
    bool allOk = true;
    int checkedCount = 0;

    auto checkOutputKey = [&](const QString& pathToken, const QString& shaToken) {
        QString absPath;
        if (!resolveToken(pathToken, profile.clientData, builtins, librariesDir, extractedDataDir, &absPath)) {
            allOk = false;
            if (missingOutputsOut) missingOutputsOut->push_back(pathToken);
            return;
        }
        QString expectedSha;
        if (!shaToken.isEmpty()) {
            resolveToken(shaToken, profile.clientData, builtins, librariesDir, extractedDataDir, &expectedSha);
            expectedSha = unquoteLiteral(expectedSha).trimmed().toLower();
            if (!MinecraftMetadata::isValidSha1Hex(expectedSha)) expectedSha.clear();
        }
        ++checkedCount;
        if (!DownloadManager::isFileValidOnDisk(absPath, expectedSha, -1)) {
            allOk = false;
            if (missingOutputsOut) missingOutputsOut->push_back(absPath);
        }
    };

    // 1. Validate explicit processor outputs blocks
    for (const auto& step : profile.clientProcessors) {
        for (auto it = step.expectedOutputs.constBegin(); it != step.expectedOutputs.constEnd(); ++it) {
            checkOutputKey(it.key(), it.value());
        }
    }

    // 2. Validate canonical final Forge / NeoForge client artifacts declared in clientData
    static const QList<QPair<QString, QString>> canonicalKeys = {
        {"PATCHED", "PATCHED_SHA"},
        {"MC_EXTRA", "MC_EXTRA_SHA"},
        {"MC_SRG", ""},
        {"MC_SLIM", "MC_SLIM_SHA"}
    };
    for (const auto& pair : canonicalKeys) {
        if (profile.clientData.contains(pair.first)) {
            const QString shaExpr = (!pair.second.isEmpty() && profile.clientData.contains(pair.second))
                                        ? ("{" + pair.second + "}")
                                        : QString();
            checkOutputKey("{" + pair.first + "}", shaExpr);
        }
    }

    return allOk && (checkedCount > 0 || profile.clientProcessors.isEmpty());
}

bool ForgeInstallerProcessor::readZipEntryBytes(const QString& zipPath,
                                                const QString& entryPath,
                                                QByteArray* outBytes,
                                                QString* errorOut) {
    if (!DataPaths::isSafeRelativePath(entryPath)) {
        if (errorOut) *errorOut = "Blocked unsafe archive entry path: " + entryPath;
        return false;
    }
    const QString unzipExe = QStandardPaths::findExecutable("unzip");
    if (unzipExe.isEmpty()) {
        if (errorOut) *errorOut = "Required utility 'unzip' was not found in PATH.";
        return false;
    }
    QProcess p;
    p.start(unzipExe, {"-p", zipPath, entryPath});
    if (!p.waitForStarted(3000)) {
        if (errorOut) {
            *errorOut = QString("Failed to read '%1' from archive '%2': %3")
                            .arg(entryPath, QFileInfo(zipPath).fileName(),
                                 ProcessSignalGuard::describeProcessFailure("unzip (-p)", p, false, false, 3000));
        }
        return false;
    }
    const bool fin = p.waitForFinished(15000);
    if (!fin) {
        p.kill();
        p.waitForFinished(1000);
        if (errorOut) {
            *errorOut = QString("Failed to read '%1' from archive '%2': %3")
                            .arg(entryPath, QFileInfo(zipPath).fileName(),
                                 ProcessSignalGuard::describeProcessFailure("unzip (-p)", p, true, false, 15000));
        }
        return false;
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        if (errorOut) {
            *errorOut = QString("Failed to read '%1' from archive '%2': %3")
                            .arg(entryPath, QFileInfo(zipPath).fileName(),
                                 ProcessSignalGuard::describeProcessFailure("unzip (-p)", p, true, true, 15000,
                                                                            QString::fromUtf8(p.readAllStandardError())));
        }
        return false;
    }
    if (outBytes) *outBytes = p.readAllStandardOutput();
    return true;
}

bool ForgeInstallerProcessor::extractZipEntryToFile(const QString& zipPath,
                                                    const QString& entryPath,
                                                    const QString& destFilePath,
                                                    QString* errorOut) {
    QByteArray bytes;
    if (!readZipEntryBytes(zipPath, entryPath, &bytes, errorOut)) return false;
    QDir().mkpath(QFileInfo(destFilePath).absolutePath());
    QSaveFile sf(destFilePath);
    if (!sf.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = "Failed to open destination file for installer resource: " + destFilePath;
        return false;
    }
    sf.write(bytes);
    if (!sf.commit()) {
        if (errorOut) *errorOut = "Failed to commit extracted installer resource: " + destFilePath;
        return false;
    }
    return true;
}

void ForgeInstallerProcessor::runClientProcessors(const ForgeInstallProfile& profile,
                                                  const QString& javaExecutable,
                                                  const QString& installerJarPath,
                                                  const QString& minecraftJarPath,
                                                  const QString& sharedDir,
                                                  const QString& librariesDir,
                                                  const QString& extractedDataDir) {
    if (m_running) {
        emit finished(false, "An installer processor pipeline is already running.");
        return;
    }

    m_profile = profile;
    m_javaExe = javaExecutable;
    m_installerJar = QDir::cleanPath(installerJarPath);
    m_mcJar = QDir::cleanPath(minecraftJarPath);
    m_sharedDir = QDir::cleanPath(sharedDir);
    m_librariesDir = QDir::cleanPath(librariesDir);
    m_extractedDataDir = QDir::cleanPath(extractedDataDir);
    m_builtins = buildBuiltins(m_installerJar, m_mcJar, m_sharedDir);
    m_currentStep = 0;
    m_cancelled = false;
    m_running = true;

    QDir().mkpath(m_extractedDataDir);

    // 1. Pre-extract any '/...' archive data entries declared in clientData (e.g. /data/client.lzma)
    for (auto it = m_profile.clientData.constBegin(); it != m_profile.clientData.constEnd(); ++it) {
        const QString val = it.value();
        if (val.startsWith('/')) {
            const QString rel = val.mid(1);
            QString destPath;
            QString err;
            if (!resolveToken(val, m_profile.clientData, m_builtins, m_librariesDir, m_extractedDataDir, &destPath, &err)) {
                finishRun(false, err);
                return;
            }
            if (!extractZipEntryToFile(m_installerJar, rel, destPath, &err)) {
                finishRun(false, err);
                return;
            }
            emit logMessage(LogSeverity::Info, "ModLoader",
                            QString("Extracted installer resource %1 -> %2").arg(rel, QFileInfo(destPath).fileName()));
        }
    }

    // 2. Extract any local embedded maven/<relPath> libraries from installer JAR if URL was empty
    for (const auto& lib : m_profile.libraries) {
        if (lib.artifact.isLocalGenerated && !lib.artifact.path.isEmpty()) {
            const QString dest = QDir::cleanPath(m_librariesDir + "/" + lib.artifact.path);
            if (!QFileInfo::exists(dest)) {
                QString extErr;
                extractZipEntryToFile(m_installerJar, "maven/" + lib.artifact.path, dest, &extErr);
            }
        }
    }

    if (m_profile.clientProcessors.isEmpty()) {
        finishRun(true, {});
        return;
    }

    runNextStep();
}

void ForgeInstallerProcessor::runNextStep() {
    if (m_cancelled) {
        finishRun(false, "Installer processing cancelled.");
        return;
    }

    if (m_currentStep >= m_profile.clientProcessors.size()) {
        // Final verification of all expected generated client outputs
        QStringList missing;
        if (!areClientOutputsValid(m_profile, m_installerJar, m_mcJar, m_sharedDir, m_librariesDir, m_extractedDataDir, &missing)) {
            finishRun(false, QString("Installer processors completed, but required generated artifacts failed verification:\n%1")
                                 .arg(missing.join("\n")));
            return;
        }
        finishRun(true, {});
        return;
    }

    const auto& step = m_profile.clientProcessors[m_currentStep];
    const int stepNum = m_currentStep + 1;
    const int totalSteps = m_profile.clientProcessors.size();

    // Check if this step's explicit outputs are already valid on disk (skip redundant work!)
    if (!step.expectedOutputs.isEmpty()) {
        bool stepOutputsValid = true;
        for (auto it = step.expectedOutputs.constBegin(); it != step.expectedOutputs.constEnd(); ++it) {
            QString absOut, expSha;
            if (!resolveToken(it.key(), m_profile.clientData, m_builtins, m_librariesDir, m_extractedDataDir, &absOut)) {
                stepOutputsValid = false;
                break;
            }
            resolveToken(it.value(), m_profile.clientData, m_builtins, m_librariesDir, m_extractedDataDir, &expSha);
            expSha = unquoteLiteral(expSha).trimmed().toLower();
            if (!MinecraftMetadata::isValidSha1Hex(expSha)) expSha.clear();
            if (!DownloadManager::isFileValidOnDisk(absOut, expSha, -1)) {
                stepOutputsValid = false;
                break;
            }
        }
        if (stepOutputsValid) {
            emit logMessage(LogSeverity::Info, "ModLoader",
                            QString("Skipping processor %1/%2 (%3) — valid outputs already cached.")
                                .arg(stepNum).arg(totalSteps).arg(step.jarMaven));
            ++m_currentStep;
            runNextStep();
            return;
        }
    }

    // Resolve processor JAR + Main-Class + classpath
    const QString jarRel = MinecraftMetadata::mavenNameToRelativePath(step.jarMaven);
    if (jarRel.isEmpty()) {
        finishRun(false, "Invalid processor JAR Maven coordinate: " + step.jarMaven);
        return;
    }
    const QString jarAbs = QDir::cleanPath(m_librariesDir + "/" + jarRel);
    if (!QFileInfo::exists(jarAbs)) {
        finishRun(false, "Missing required installer processor JAR: " + jarAbs);
        return;
    }

    QByteArray manifestBytes;
    QString mfErr;
    if (!readZipEntryBytes(jarAbs, "META-INF/MANIFEST.MF", &manifestBytes, &mfErr)) {
        finishRun(false, mfErr);
        return;
    }
    const QString mainClass = extractMainClassFromManifest(manifestBytes);
    if (mainClass.isEmpty()) {
        finishRun(false, "Processor JAR has no Main-Class in META-INF/MANIFEST.MF: " + step.jarMaven);
        return;
    }

    QStringList cpJars;
    cpJars.push_back(jarAbs);
    for (const QString& cpCoord : step.classpathMavens) {
        const QString cpRel = MinecraftMetadata::mavenNameToRelativePath(cpCoord);
        if (cpRel.isEmpty()) {
            finishRun(false, "Invalid processor classpath Maven coordinate: " + cpCoord);
            return;
        }
        const QString cpAbs = QDir::cleanPath(m_librariesDir + "/" + cpRel);
        if (!QFileInfo::exists(cpAbs)) {
            finishRun(false, "Missing required processor dependency JAR: " + cpAbs);
            return;
        }
        if (!cpJars.contains(cpAbs)) cpJars.push_back(cpAbs);
    }

    // Resolve structured arguments & create output parent directories safely
    QStringList resolvedArgs;
    resolvedArgs.reserve(step.args.size());
    bool nextIsOutputPath = false;
    for (const QString& rawArg : step.args) {
        QString resolved;
        QString tokErr;
        if (!resolveToken(rawArg, m_profile.clientData, m_builtins, m_librariesDir, m_extractedDataDir, &resolved, &tokErr)) {
            finishRun(false, tokErr);
            return;
        }
        if (nextIsOutputPath && !resolved.isEmpty() && QDir::isAbsolutePath(resolved)) {
            QDir().mkpath(QFileInfo(resolved).absolutePath());
            nextIsOutputPath = false;
        }
        if (rawArg == "--output" || rawArg == "--slim" || rawArg == "--extra") {
            nextIsOutputPath = true;
        }
        resolvedArgs.push_back(resolved);
    }

    // Build friendly step label
    QString taskLabel = step.jarMaven.section(':', 1, 1);
    const int taskIdx = resolvedArgs.indexOf("--task");
    if (taskIdx >= 0 && taskIdx + 1 < resolvedArgs.size()) {
        taskLabel += " (" + resolvedArgs[taskIdx + 1] + ")";
    }

    emit stepProgress(stepNum, totalSteps,
                      QString("Processing loader (%1/%2): %3").arg(stepNum).arg(totalSteps).arg(taskLabel));
    emit logMessage(LogSeverity::Info, "ModLoader",
                    QString("Running processor %1/%2: %3 [%4]")
                        .arg(stepNum).arg(totalSteps).arg(taskLabel, mainClass));

    // Structured QProcess invocation — ZERO shell concatenation
    QStringList javaArgs;
    javaArgs << "-cp" << cpJars.join(':') << mainClass;
    javaArgs << resolvedArgs;

    m_stepOutputTail.clear();
    m_proc = new QProcess(this);
    m_proc->setProgram(m_javaExe);
    m_proc->setArguments(javaArgs);
    m_proc->setWorkingDirectory(m_extractedDataDir);
    m_proc->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this]() {
        if (!m_proc) return;
        const QString text = QString::fromUtf8(m_proc->readAllStandardOutput());
        for (const QString& l : text.split('\n', Qt::SkipEmptyParts)) {
            const QString trimmed = l.trimmed();
            if (trimmed.isEmpty()) continue;
            if (m_stepOutputTail.size() >= 30) m_stepOutputTail.removeFirst();
            m_stepOutputTail.push_back(trimmed);
        }
    });

    connect(m_proc, &QProcess::errorOccurred, this, [this, taskLabel](QProcess::ProcessError err) {
        if (err == QProcess::FailedToStart) {
            const QString msg = QString("Failed to start Java for installer processor '%1': %2")
                                    .arg(taskLabel, m_proc ? m_proc->errorString() : "unknown error");
            if (m_proc) { m_proc->deleteLater(); m_proc = nullptr; }
            finishRun(false, msg);
        }
    });

    connect(m_proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, stepNum, totalSteps, taskLabel](int exitCode, QProcess::ExitStatus status) {
        if (m_proc) {
            const QString rem = QString::fromUtf8(m_proc->readAllStandardOutput());
            for (const QString& l : rem.split('\n', Qt::SkipEmptyParts)) {
                const QString trimmed = l.trimmed();
                if (!trimmed.isEmpty()) {
                    if (m_stepOutputTail.size() >= 30) m_stepOutputTail.removeFirst();
                    m_stepOutputTail.push_back(trimmed);
                }
            }
            m_proc->deleteLater();
            m_proc = nullptr;
        }

        if (m_cancelled) {
            finishRun(false, "Installer processing cancelled.");
            return;
        }

        if (status != QProcess::NormalExit || exitCode != 0) {
            const QString detail = m_stepOutputTail.isEmpty()
                                       ? "(no processor output)"
                                       : m_stepOutputTail.mid(qMax(0, m_stepOutputTail.size() - 10)).join('\n');
            const QString reason = (status == QProcess::CrashExit)
                                       ? QString("terminated abnormally (CrashExit, code %1)").arg(exitCode)
                                       : QString("failed with exit code %1").arg(exitCode);
            finishRun(false, QString("Installer processor %1/%2 (%3) %4:\n%5")
                                 .arg(stepNum).arg(totalSteps).arg(taskLabel, reason, detail));
            return;
        }

        // Verify this step's declared expected outputs immediately
        const auto& step = m_profile.clientProcessors[m_currentStep];
        for (auto it = step.expectedOutputs.constBegin(); it != step.expectedOutputs.constEnd(); ++it) {
            QString absOut, expSha;
            resolveToken(it.key(), m_profile.clientData, m_builtins, m_librariesDir, m_extractedDataDir, &absOut);
            resolveToken(it.value(), m_profile.clientData, m_builtins, m_librariesDir, m_extractedDataDir, &expSha);
            expSha = unquoteLiteral(expSha).trimmed().toLower();
            if (!MinecraftMetadata::isValidSha1Hex(expSha)) expSha.clear();
            if (!DownloadManager::isFileValidOnDisk(absOut, expSha, -1)) {
                finishRun(false, QString("Processor %1/%2 (%3) output failed SHA-1 verification: %4")
                                     .arg(stepNum).arg(totalSteps).arg(taskLabel, absOut));
                return;
            }
        }

        emit logMessage(LogSeverity::Info, "ModLoader",
                        QString("Processor %1/%2 (%3) succeeded.").arg(stepNum).arg(totalSteps).arg(taskLabel));
        ++m_currentStep;
        runNextStep();
    });

    m_proc->start();
}

void ForgeInstallerProcessor::cancel() {
    if (!m_running) return;
    m_cancelled = true;
    if (m_proc && m_proc->state() != QProcess::NotRunning) {
        m_proc->terminate();
        if (!m_proc->waitForFinished(2000)) {
            m_proc->kill();
        }
    }
}

void ForgeInstallerProcessor::finishRun(bool ok, const QString& errorMessage) {
    m_running = false;
    emit finished(ok, errorMessage);
}

} // namespace hiko
