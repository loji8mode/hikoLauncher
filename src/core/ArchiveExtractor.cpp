#include "ArchiveExtractor.h"
#include "DataPaths.h"
#include "ProcessSignalGuard.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace hiko {

bool ArchiveExtractor::validateZipEntry(const QString& zipInfoLine,
                                        QString* entryPathOut,
                                        QString* reasonOut) {
    // `unzip -Z` (zipinfo short format) line format:
    // -rw-r--r--  2.0 unx     1234 b- defN 24-Jan-01 00:00 path/to/file.so
    // lrwxrwxrwx  3.0 unx       12 t- stor 24-Jan-01 00:00 bad/symlink
    const QString line = zipInfoLine.trimmed();
    if (line.isEmpty()) return true;
    if (line.startsWith("Archive:") || line.startsWith("Zip file size:") ||
        line.endsWith("bytes uncompressed)")) {
        return true;
    }

    const QChar modeChar = line[0];
    if (modeChar == 'l') {
        if (reasonOut) *reasonOut = "Blocked symlink inside native JAR archive: " + line;
        return false;
    }

    // Extract entry path after 8 whitespace-separated zipinfo columns
    static const QRegularExpression rx(
        QStringLiteral("^\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+\\S+\\s+(.+)$"));
    const QRegularExpressionMatch m = rx.match(line);
    if (!m.hasMatch()) return true;

    const QString entryPath = m.captured(1).trimmed();
    if (entryPath.isEmpty()) return true;

    if (entryPath.startsWith('/') || entryPath.startsWith('\\') || entryPath.contains('\\')) {
        if (reasonOut) *reasonOut = "Blocked absolute or backslash path in archive: " + entryPath;
        return false;
    }
    const QStringList parts = entryPath.split('/', Qt::SkipEmptyParts);
    for (const QString& p : parts) {
        if (p == "..") {
            if (reasonOut) *reasonOut = "Blocked path traversal in archive: " + entryPath;
            return false;
        }
    }

    if (entryPathOut) *entryPathOut = entryPath;
    return true;
}

static bool isExcludedEntry(const QString& entryPath, const QStringList& excludePrefixes) {
    for (const QString& pref : excludePrefixes) {
        if (pref.isEmpty()) continue;
        if (entryPath == pref || entryPath.startsWith(pref)) return true;
        if (pref.endsWith('/') && entryPath == pref.chopped(1)) return true;
    }
    return false;
}

bool ArchiveExtractor::extractNativeJarSafely(const QString& jarPath,
                                              const QString& targetNativesDir,
                                              const QStringList& excludePrefixes,
                                              QString* errorOut) {
    if (!QFileInfo::exists(jarPath)) {
        if (errorOut) *errorOut = "Native JAR does not exist: " + jarPath;
        return false;
    }

    const QString unzipExe = QStandardPaths::findExecutable("unzip");
    if (unzipExe.isEmpty()) {
        if (errorOut) *errorOut = "Required 'unzip' utility was not found on PATH.";
        return false;
    }

    // 1. Pre-validate every entry using `unzip -Z` before writing anything to disk
    QStringList safeEntriesToExtract;
    {
        QProcess listProc;
        listProc.setProgram(unzipExe);
        listProc.setArguments({"-Z", jarPath});
        listProc.start();
        if (!listProc.waitForStarted(3000)) {
            if (errorOut) *errorOut = "Failed to inspect native JAR '" + jarPath + "': " +
                                      ProcessSignalGuard::describeProcessFailure("unzip (-Z)", listProc, false, false, 3000);
            return false;
        }
        const bool listFin = listProc.waitForFinished(15000);
        if (!listFin) {
            listProc.kill();
            listProc.waitForFinished(1000);
            if (errorOut) *errorOut = "Failed to inspect native JAR '" + jarPath + "': " +
                                      ProcessSignalGuard::describeProcessFailure("unzip (-Z)", listProc, true, false, 15000);
            return false;
        }
        if (listProc.exitStatus() != QProcess::NormalExit || listProc.exitCode() != 0) {
            if (errorOut) *errorOut = "Failed to inspect native JAR '" + jarPath + "': " +
                                      ProcessSignalGuard::describeProcessFailure("unzip (-Z)", listProc, true, true, 15000,
                                                                                 QString::fromUtf8(listProc.readAllStandardError()));
            return false;
        }
        const QString listing = QString::fromUtf8(listProc.readAllStandardOutput());
        const QStringList lines = listing.split('\n', Qt::SkipEmptyParts);
        for (const QString& line : lines) {
            QString entryPath;
            QString reason;
            if (!validateZipEntry(line, &entryPath, &reason)) {
                if (errorOut) *errorOut = reason;
                return false;
            }
            if (entryPath.isEmpty() || entryPath.endsWith('/')) continue;
            if (isExcludedEntry(entryPath, excludePrefixes)) continue;
            // Only extract actual native shared libraries or non-excluded runtime files
            safeEntriesToExtract.push_back(entryPath);
        }
    }

    if (safeEntriesToExtract.isEmpty()) {
        return true;
    }

    if (!QDir().mkpath(targetNativesDir)) {
        if (errorOut) *errorOut = "Unable to create natives directory: " + targetNativesDir;
        return false;
    }

    // 2. Extract only pre-validated entries using structured QProcess arguments
    QStringList args;
    args << "-o" << "-qq" << jarPath;
    for (const QString& e : safeEntriesToExtract) args << e;
    args << "-d" << targetNativesDir;

    QProcess extProc;
    extProc.setProgram(unzipExe);
    extProc.setArguments(args);
    extProc.start();
    if (!extProc.waitForStarted(3000)) {
        if (errorOut) *errorOut = "Failed extracting native JAR '" + jarPath + "': " +
                                  ProcessSignalGuard::describeProcessFailure("unzip", extProc, false, false, 3000);
        return false;
    }
    const bool extFin = extProc.waitForFinished(30000);
    if (!extFin) {
        extProc.kill();
        extProc.waitForFinished(1000);
        if (errorOut) *errorOut = "Failed extracting native JAR '" + jarPath + "': " +
                                  ProcessSignalGuard::describeProcessFailure("unzip", extProc, true, false, 30000);
        return false;
    }
    if (extProc.exitStatus() != QProcess::NormalExit || extProc.exitCode() != 0) {
        if (errorOut) *errorOut = "Failed extracting native JAR '" + jarPath + "': " +
                                  ProcessSignalGuard::describeProcessFailure("unzip", extProc, true, true, 30000,
                                                                             QString::fromUtf8(extProc.readAllStandardError()));
        return false;
    }
    return true;
}

bool ArchiveExtractor::reconstructLegacyAssets(const AssetIndexData& index,
                                               const QString& sharedObjectsDir,
                                               const QString& targetRootDir,
                                               QString* errorOut) {
    if (!QDir().mkpath(targetRootDir)) {
        if (errorOut) *errorOut = "Unable to create legacy assets target directory: " + targetRootDir;
        return false;
    }
    const QString rootCanon = QFileInfo(targetRootDir).canonicalFilePath();
    if (rootCanon.isEmpty()) {
        if (errorOut) *errorOut = "Unable to canonicalize legacy assets directory: " + targetRootDir;
        return false;
    }

    for (const auto& obj : index.objects) {
        if (!DataPaths::isSafeRelativePath(obj.logicalPath)) {
            if (errorOut) *errorOut = "Unsafe legacy asset path: " + obj.logicalPath;
            return false;
        }
        const QString src = sharedObjectsDir + "/" + obj.relativeObjectPath();
        const QString dst = rootCanon + "/" + obj.logicalPath;
        if (!DataPaths::isPathStrictlyInside(rootCanon, dst)) {
            if (errorOut) *errorOut = "Legacy asset destination escaped target directory: " + dst;
            return false;
        }
        if (QFileInfo::exists(dst) && QFileInfo(dst).size() == obj.size) {
            continue;
        }
        if (!QFileInfo::exists(src)) {
            if (errorOut) *errorOut = "Missing verified asset object: " + src;
            return false;
        }
        QDir().mkpath(QFileInfo(dst).absolutePath());
        QFile::remove(dst);
        if (!QFile::copy(src, dst)) {
            if (errorOut) *errorOut = "Failed copying legacy asset object to: " + dst;
            return false;
        }
    }
    return true;
}

} // namespace hiko
