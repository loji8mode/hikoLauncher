#include "ArchiveExtractor.h"
#include "ContentArchiveReader.h"
#include "DataPaths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <minizip/unzip.h>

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

    // Native minizip extraction (eliminates external `unzip` CLI option/glob injection & PATH dependency)
    QVector<ZipEntryInfo> entries;
    QString inspectErr;
    constexpr int kMaxNativeEntries = 4096;
    constexpr qint64 kMaxNativeTotalBytes = 256LL * 1024 * 1024;
    if (!ContentArchiveReader::inspectZipEntries(jarPath, &entries, kMaxNativeEntries, kMaxNativeTotalBytes, &inspectErr)) {
        if (errorOut) *errorOut = "Failed to inspect native JAR '" + jarPath + "': " + inspectErr;
        return false;
    }

    for (const auto& e : entries) {
        if (e.isSymlink) {
            if (errorOut) *errorOut = "Blocked symlink or special file inside native JAR archive: " + e.rawPath;
            return false;
        }
        if (!e.isSafePath) {
            if (errorOut) *errorOut = "Blocked unsafe path in native JAR archive: " + e.rawPath;
            return false;
        }
    }

    if (!QDir().mkpath(targetNativesDir)) {
        if (errorOut) *errorOut = "Unable to create natives directory: " + targetNativesDir;
        return false;
    }

    const QByteArray jarUtf8 = QFile::encodeName(jarPath);
    unzFile uf = unzOpen64(jarUtf8.constData());
    if (!uf) {
        if (errorOut) *errorOut = "Unable to open native JAR archive: " + jarPath;
        return false;
    }

    qint64 totalExtracted = 0;
    int err = unzGoToFirstFile(uf);
    while (err == UNZ_OK) {
        unz_file_info64 info{};
        char nameBuf[2048];
        if (unzGetCurrentFileInfo64(uf, &info, nameBuf, sizeof(nameBuf) - 1, nullptr, 0, nullptr, 0) != UNZ_OK) {
            unzClose(uf);
            if (errorOut) *errorOut = "Failed reading native JAR entry header.";
            return false;
        }
        nameBuf[sizeof(nameBuf) - 1] = '\0';
        QString norm;
        if (!ContentArchiveReader::isSafeZipEntryPath(QString::fromUtf8(nameBuf), &norm)) {
            unzClose(uf);
            if (errorOut) *errorOut = "Blocked unsafe entry path during native JAR extraction.";
            return false;
        }
        if (norm.endsWith('/') || isExcludedEntry(norm, excludePrefixes)) {
            err = unzGoToNextFile(uf);
            continue;
        }
        const QString targetPath = QDir::cleanPath(targetNativesDir + "/" + norm);
        if (!DataPaths::isPathStrictlyInside(targetNativesDir, targetPath)) {
            unzClose(uf);
            if (errorOut) *errorOut = "Native JAR entry escaped target directory: " + norm;
            return false;
        }
        if (!QDir().mkpath(QFileInfo(targetPath).absolutePath())) {
            unzClose(uf);
            if (errorOut) *errorOut = "Unable to create directory for native library: " + norm;
            return false;
        }
        if (unzOpenCurrentFile(uf) != UNZ_OK) {
            unzClose(uf);
            if (errorOut) *errorOut = "Failed opening native JAR entry stream: " + norm;
            return false;
        }
        QFile outFile(targetPath);
        if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            unzCloseCurrentFile(uf);
            unzClose(uf);
            if (errorOut) *errorOut = "Failed writing native library: " + norm;
            return false;
        }
        char buf[32768];
        int n = 0;
        bool writeOk = true;
        while ((n = unzReadCurrentFile(uf, buf, sizeof(buf))) > 0) {
            totalExtracted += n;
            if (totalExtracted > kMaxNativeTotalBytes) {
                if (errorOut) *errorOut = "Native JAR extraction aborted: exceeded uncompressed size cap.";
                writeOk = false;
                break;
            }
            if (outFile.write(buf, n) != n) {
                if (errorOut) *errorOut = "Disk write failed extracting native library: " + norm;
                writeOk = false;
                break;
            }
        }
        outFile.close();
        unzCloseCurrentFile(uf);
        if (!writeOk || n < 0) {
            QFile::remove(targetPath);
            if (n < 0 && errorOut && errorOut->isEmpty()) {
                *errorOut = "Corrupt native JAR stream: " + norm;
            }
            unzClose(uf);
            return false;
        }
        err = unzGoToNextFile(uf);
    }

    unzClose(uf);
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
