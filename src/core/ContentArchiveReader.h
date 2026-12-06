#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

namespace hiko {

struct ZipReadResult {
    bool ok = false;
    QByteArray data;
    QString error;
};

struct ZipEntryInfo {
    QString rawPath;
    QString normalizedPath;
    qint64 uncompressedSize = 0;
    bool isDirectory = false;
    bool isSymlink = false;
    bool isSafePath = false;
};

struct WorldLevelDatInfo {
    bool valid = false;
    QString levelName;
    qint64 lastPlayedMs = 0;
    int gameType = -1;            // 0=Survival, 1=Creative, 2=Adventure, 3=Spectator
    bool hardcore = false;
    int dataVersion = 0;
    QString versionName;
    int versionId = 0;
    bool hasSeed = false;
    qint64 seed = 0;
    QStringList enabledDataPacks;  // Read-only from Data.DataPacks.Enabled
    QStringList disabledDataPacks; // Read-only from Data.DataPacks.Disabled
    QString error;
};

// Bounded, in-process ZIP/JAR archive reader/writer and GZip + Big-Endian Minecraft NBT parser.
// Uses native zlib and minizip without spawning external processes or executing archive code.
class ContentArchiveReader {
public:
    static constexpr qint64 kDefaultMaxEntryBytes = 4LL * 1024 * 1024;          // 4 MiB per metadata/icon file
    static constexpr qint64 kDefaultMaxExtractBytes = 512LL * 1024 * 1024;      // 512 MiB world ZIP extract cap
    static constexpr int kDefaultMaxExtractFiles = 20000;
    static constexpr qint64 kDefaultMaxLevelDatBytes = 16LL * 1024 * 1024;      // 16 MiB decompressed level.dat cap

    // Validate entry path against absolute paths, traversal (..), backslashes, and control chars.
    static bool isSafeZipEntryPath(const QString& entryPath, QString* normalizedOut = nullptr);

    // Quick structural validation of a ZIP/JAR file.
    static bool isValidZipFile(const QString& zipPath, QString* errorOut = nullptr);

    // List normalized entry paths inside a ZIP archive (bounded by maxEntries).
    static QStringList listZipEntries(const QString& zipPath,
                                      int maxEntries = 8192,
                                      QString* errorOut = nullptr);

    // Inspect ZIP entries with size, symlink, and path-safety details in one bounded pass.
    static bool inspectZipEntries(const QString& zipPath,
                                  QVector<ZipEntryInfo>* entriesOut,
                                  int maxEntries = kDefaultMaxExtractFiles,
                                  qint64 maxTotalBytes = kDefaultMaxExtractBytes,
                                  QString* errorOut = nullptr);

    // Read a single entry from a ZIP/JAR with strict uncompressed byte limit.
    static ZipReadResult readZipEntry(const QString& zipPath,
                                      const QString& entryPath,
                                      qint64 maxBytes = kDefaultMaxEntryBytes);

    // Open a ZIP/JAR once and read all requested entry paths (case-exact, optional leading slash trimmed).
    // Optionally collects paths of nested jar entries or top-level entries.
    static QHash<QString, QByteArray> readZipEntriesBatch(const QString& zipPath,
                                                          const QStringList& wantedPaths,
                                                          qint64 maxBytesPerEntry = kDefaultMaxEntryBytes,
                                                          QStringList* allEntriesOut = nullptr,
                                                          QString* errorOut = nullptr);

    // Read selected entries from an in-memory ZIP/JAR buffer (used for bounded nested Jar-in-Jar inspection
    // without touching disk or executing archive code).
    static QHash<QString, QByteArray> readZipEntriesFromMemory(const QByteArray& zipBytes,
                                                               const QStringList& wantedPaths,
                                                               qint64 maxBytesPerEntry = kDefaultMaxEntryBytes,
                                                               QString* errorOut = nullptr);

    // Safe bounded ZIP extraction (rejects path traversal, absolute paths, symlinks, zip bombs).
    // If stripPrefix is non-empty (e.g., "MyWorld/"), entries outside that prefix are skipped
    // and the prefix is removed when writing into destDir.
    static bool extractZipSafely(const QString& zipPath,
                                 const QString& destDir,
                                 const QString& stripPrefix = QString(),
                                 int maxFiles = kDefaultMaxExtractFiles,
                                 qint64 maxTotalBytes = kDefaultMaxExtractBytes,
                                 QString* errorOut = nullptr);

    // Safely package a directory into a ZIP archive (skips symlinks, writes atomically via temp file).
    static bool createZipFromDirectory(const QString& sourceDir,
                                       const QString& destZipPath,
                                       const QString& rootFolderNameInZip,
                                       QString* errorOut = nullptr);

    // Safely package explicit in-memory entries (archivePath -> bytes) and disk files (archivePath -> absolutePath)
    // into an atomic ZIP archive (rejects symlinks & unsafe entry paths).
    static bool createZipFromEntries(const QString& destZipPath,
                                     const QVector<QPair<QString, QByteArray>>& memoryEntries,
                                     const QVector<QPair<QString, QString>>& diskFileEntries,
                                     QString* errorOut = nullptr);

    // Bounded GZip decompression & compression (zlib).
    static bool gunzipBounded(const QByteArray& compressed,
                              QByteArray& out,
                              qint64 maxOutputBytes = kDefaultMaxLevelDatBytes,
                              QString* errorOut = nullptr);

    static bool gzipCompress(const QByteArray& raw,
                             QByteArray& out,
                             QString* errorOut = nullptr);

    // Read-only bounded Minecraft level.dat (GZip + Big-Endian NBT) parser.
    static WorldLevelDatInfo parseLevelDatFile(const QString& levelDatPath);
    static WorldLevelDatInfo parseLevelDatBytes(const QByteArray& rawOrGzipBytes);
};

} // namespace hiko
