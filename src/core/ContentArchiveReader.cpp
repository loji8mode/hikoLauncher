#include "ContentArchiveReader.h"
#include "DataPaths.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QtEndian>

#include <minizip/unzip.h>
#include <minizip/zip.h>
#include <zlib.h>

#include <cstring>

namespace hiko {

namespace {

constexpr quint32 kUnixFileTypeMask = 0170000u;
constexpr quint32 kUnixSymlinkMode = 0120000u;
constexpr quint32 kUnixFifoMode = 0010000u;
constexpr quint32 kUnixCharDevMode = 0020000u;
constexpr quint32 kUnixBlockDevMode = 0060000u;
constexpr quint32 kUnixSocketMode = 0140000u;

bool isZipEntrySymlinkOrSpecial(const unz_file_info64& info) {
    // Check POSIX mode bits in upper 16 bits of external_fa for symlinks, FIFOs, devices, sockets
    const quint32 unixMode = (static_cast<quint32>(info.external_fa) >> 16u) & kUnixFileTypeMask;
    return unixMode == kUnixSymlinkMode || unixMode == kUnixFifoMode || unixMode == kUnixCharDevMode
           || unixMode == kUnixBlockDevMode || unixMode == kUnixSocketMode;
}

bool isZipEntrySymlink(const unz_file_info64& info) {
    return isZipEntrySymlinkOrSpecial(info);
}

QString normalizeLookupPath(QString p) {
    p.replace('\\', '/');
    while (p.startsWith('/')) p.remove(0, 1);
    while (p.startsWith("./")) p.remove(0, 2);
    return p;
}

bool readCurrentUnzFileBounded(unzFile uf, qint64 maxBytes, QByteArray& out, QString* errorOut) {
    out.clear();
    if (unzOpenCurrentFile(uf) != UNZ_OK) {
        if (errorOut) *errorOut = "Unable to open ZIP entry stream.";
        return false;
    }

    char buf[16384];
    qint64 total = 0;
    int readBytes = 0;
    bool ok = true;
    while ((readBytes = unzReadCurrentFile(uf, buf, sizeof(buf))) > 0) {
        total += readBytes;
        if (total > maxBytes) {
            if (errorOut) {
                *errorOut = QString("Archive entry exceeds safety size limit (%1 bytes).").arg(maxBytes);
            }
            ok = false;
            break;
        }
        out.append(buf, readBytes);
    }
    if (readBytes < 0) {
        if (errorOut) *errorOut = "Corrupt or truncated ZIP entry data.";
        ok = false;
    }
    unzCloseCurrentFile(uf);
    return ok;
}

bool addDirectoryToZipRecursive(zipFile zf,
                                const QString& baseDir,
                                const QString& currentDir,
                                const QString& zipPrefix,
                                QString* errorOut) {
    QDir dir(currentDir);
    const auto entries = dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name);
    for (const auto& fi : entries) {
        if (fi.isSymLink()) continue; // Never follow symlinks when exporting
        const QString relFromBase = QDir(baseDir).relativeFilePath(fi.absoluteFilePath());
        if (!DataPaths::isSafeRelativePath(relFromBase)) continue;
        const QString entryName = zipPrefix.isEmpty() ? relFromBase : (zipPrefix + "/" + relFromBase);

        if (fi.isDir()) {
            const QString dirEntry = entryName.endsWith('/') ? entryName : (entryName + "/");
            zip_fileinfo zi{};
            const QDateTime dt = fi.lastModified();
            zi.tmz_date.tm_sec = dt.time().second();
            zi.tmz_date.tm_min = dt.time().minute();
            zi.tmz_date.tm_hour = dt.time().hour();
            zi.tmz_date.tm_mday = dt.date().day();
            zi.tmz_date.tm_mon = dt.date().month() - 1;
            zi.tmz_date.tm_year = dt.date().year();
            const QByteArray dirUtf8 = dirEntry.toUtf8();
            if (zipOpenNewFileInZip64(zf, dirUtf8.constData(), &zi, nullptr, 0, nullptr, 0, nullptr,
                                      Z_DEFLATED, Z_DEFAULT_COMPRESSION, 0) != ZIP_OK) {
                if (errorOut) *errorOut = "Failed to add directory entry to ZIP: " + dirEntry;
                return false;
            }
            zipCloseFileInZip(zf);
            if (!addDirectoryToZipRecursive(zf, baseDir, fi.absoluteFilePath(), zipPrefix, errorOut)) {
                return false;
            }
        } else if (fi.isFile()) {
            QFile in(fi.absoluteFilePath());
            if (!in.open(QIODevice::ReadOnly)) {
                if (errorOut) *errorOut = "Failed to read file for ZIP export: " + fi.fileName();
                return false;
            }
            zip_fileinfo zi{};
            const QDateTime dt = fi.lastModified();
            zi.tmz_date.tm_sec = dt.time().second();
            zi.tmz_date.tm_min = dt.time().minute();
            zi.tmz_date.tm_hour = dt.time().hour();
            zi.tmz_date.tm_mday = dt.date().day();
            zi.tmz_date.tm_mon = dt.date().month() - 1;
            zi.tmz_date.tm_year = dt.date().year();
            const QByteArray nameUtf8 = entryName.toUtf8();
            const int useZip64 = (fi.size() >= (1LL << 31)) ? 1 : 0;
            if (zipOpenNewFileInZip64(zf, nameUtf8.constData(), &zi, nullptr, 0, nullptr, 0, nullptr,
                                      Z_DEFLATED, Z_DEFAULT_COMPRESSION, useZip64) != ZIP_OK) {
                if (errorOut) *errorOut = "Failed to open ZIP entry for writing: " + entryName;
                return false;
            }
            char buf[32768];
            while (!in.atEnd()) {
                const qint64 n = in.read(buf, sizeof(buf));
                if (n < 0) {
                    zipCloseFileInZip(zf);
                    if (errorOut) *errorOut = "Failed reading file during ZIP export: " + fi.fileName();
                    return false;
                }
                if (n > 0 && zipWriteInFileInZip(zf, buf, static_cast<unsigned int>(n)) != ZIP_OK) {
                    zipCloseFileInZip(zf);
                    if (errorOut) *errorOut = "Failed writing ZIP entry: " + entryName;
                    return false;
                }
            }
            zipCloseFileInZip(zf);
        }
    }
    return true;
}

// ================= Bounded Big-Endian Minecraft NBT Reader =================

class NbtCursor {
public:
    explicit NbtCursor(const QByteArray& data) : m_data(data) {}

    bool canRead(int n) const {
        return n >= 0 && m_pos <= m_data.size() && n <= (m_data.size() - m_pos);
    }

    bool readByte(qint8& out) {
        if (!canRead(1)) return false;
        out = static_cast<qint8>(m_data.at(m_pos));
        m_pos += 1;
        return true;
    }

    bool readUByte(quint8& out) {
        if (!canRead(1)) return false;
        out = static_cast<quint8>(m_data.at(m_pos));
        m_pos += 1;
        return true;
    }

    bool readShort(qint16& out) {
        if (!canRead(2)) return false;
        out = qFromBigEndian<qint16>(reinterpret_cast<const uchar*>(m_data.constData() + m_pos));
        m_pos += 2;
        return true;
    }

    bool readUShort(quint16& out) {
        if (!canRead(2)) return false;
        out = qFromBigEndian<quint16>(reinterpret_cast<const uchar*>(m_data.constData() + m_pos));
        m_pos += 2;
        return true;
    }

    bool readInt(qint32& out) {
        if (!canRead(4)) return false;
        out = qFromBigEndian<qint32>(reinterpret_cast<const uchar*>(m_data.constData() + m_pos));
        m_pos += 4;
        return true;
    }

    bool readLong(qint64& out) {
        if (!canRead(8)) return false;
        out = qFromBigEndian<qint64>(reinterpret_cast<const uchar*>(m_data.constData() + m_pos));
        m_pos += 8;
        return true;
    }

    bool readString(QString& out) {
        quint16 len = 0;
        if (!readUShort(len)) return false;
        if (!canRead(len)) return false;
        out = QString::fromUtf8(m_data.constData() + m_pos, len);
        m_pos += len;
        return true;
    }

    bool skip(int n) {
        if (!canRead(n)) return false;
        m_pos += n;
        return true;
    }

    bool skipPayload(quint8 tagType, int depth) {
        if (depth > 32) return false;
        switch (tagType) {
            case 0: return true; // TAG_End
            case 1: return skip(1); // TAG_Byte
            case 2: return skip(2); // TAG_Short
            case 3: return skip(4); // TAG_Int
            case 4: return skip(8); // TAG_Long
            case 5: return skip(4); // TAG_Float
            case 6: return skip(8); // TAG_Double
            case 7: { // TAG_Byte_Array
                qint32 len = 0;
                if (!readInt(len) || len < 0) return false;
                return skip(len);
            }
            case 8: { // TAG_String
                quint16 len = 0;
                if (!readUShort(len)) return false;
                return skip(len);
            }
            case 9: { // TAG_List
                quint8 elemType = 0;
                qint32 count = 0;
                if (!readUByte(elemType) || !readInt(count) || count < 0 || count > 1000000) return false;
                for (qint32 i = 0; i < count; ++i) {
                    if (!skipPayload(elemType, depth + 1)) return false;
                }
                return true;
            }
            case 10: { // TAG_Compound
                while (true) {
                    quint8 childType = 0;
                    if (!readUByte(childType)) return false;
                    if (childType == 0) return true;
                    QString childName;
                    if (!readString(childName)) return false;
                    if (!skipPayload(childType, depth + 1)) return false;
                }
            }
            case 11: { // TAG_Int_Array
                qint32 len = 0;
                if (!readInt(len) || len < 0 || len > 4000000) return false;
                return skip(len * 4);
            }
            case 12: { // TAG_Long_Array
                qint32 len = 0;
                if (!readInt(len) || len < 0 || len > 2000000) return false;
                return skip(len * 8);
            }
            default:
                return false;
        }
    }

private:
    const QByteArray& m_data;
    int m_pos = 0;
};

bool readStringListTag(NbtCursor& cur, QStringList& outList) {
    quint8 elemType = 0;
    qint32 count = 0;
    if (!cur.readUByte(elemType) || !cur.readInt(count) || count < 0 || count > 10000) return false;
    if (count == 0) return true;
    if (elemType != 8) {
        // Non-string list: skip elements safely
        for (qint32 i = 0; i < count; ++i) {
            if (!cur.skipPayload(elemType, 4)) return false;
        }
        return true;
    }
    for (qint32 i = 0; i < count; ++i) {
        QString s;
        if (!cur.readString(s)) return false;
        outList.push_back(s);
    }
    return true;
}

bool parseDataPacksCompound(NbtCursor& cur, WorldLevelDatInfo& info) {
    while (true) {
        quint8 tagType = 0;
        if (!cur.readUByte(tagType)) return false;
        if (tagType == 0) return true;
        QString name;
        if (!cur.readString(name)) return false;
        if (tagType == 9 && name == "Enabled") {
            if (!readStringListTag(cur, info.enabledDataPacks)) return false;
        } else if (tagType == 9 && name == "Disabled") {
            if (!readStringListTag(cur, info.disabledDataPacks)) return false;
        } else {
            if (!cur.skipPayload(tagType, 3)) return false;
        }
    }
}

bool parseVersionCompound(NbtCursor& cur, WorldLevelDatInfo& info) {
    while (true) {
        quint8 tagType = 0;
        if (!cur.readUByte(tagType)) return false;
        if (tagType == 0) return true;
        QString name;
        if (!cur.readString(name)) return false;
        if (tagType == 8 && name == "Name") {
            if (!cur.readString(info.versionName)) return false;
        } else if (tagType == 3 && name == "Id") {
            qint32 vid = 0;
            if (!cur.readInt(vid)) return false;
            info.versionId = vid;
        } else {
            if (!cur.skipPayload(tagType, 3)) return false;
        }
    }
}

bool parseWorldGenSettingsCompound(NbtCursor& cur, WorldLevelDatInfo& info) {
    while (true) {
        quint8 tagType = 0;
        if (!cur.readUByte(tagType)) return false;
        if (tagType == 0) return true;
        QString name;
        if (!cur.readString(name)) return false;
        if (tagType == 4 && name == "seed") {
            qint64 s = 0;
            if (!cur.readLong(s)) return false;
            info.hasSeed = true;
            info.seed = s;
        } else {
            if (!cur.skipPayload(tagType, 3)) return false;
        }
    }
}

bool parseDataCompound(NbtCursor& cur, WorldLevelDatInfo& info) {
    while (true) {
        quint8 tagType = 0;
        if (!cur.readUByte(tagType)) return false;
        if (tagType == 0) return true;
        QString name;
        if (!cur.readString(name)) return false;

        if (tagType == 8 && name == "LevelName") {
            if (!cur.readString(info.levelName)) return false;
        } else if (tagType == 4 && name == "LastPlayed") {
            if (!cur.readLong(info.lastPlayedMs)) return false;
        } else if (tagType == 3 && name == "GameType") {
            qint32 gt = -1;
            if (!cur.readInt(gt)) return false;
            info.gameType = gt;
        } else if (tagType == 1 && name == "hardcore") {
            qint8 hc = 0;
            if (!cur.readByte(hc)) return false;
            info.hardcore = (hc != 0);
        } else if (tagType == 3 && name == "DataVersion") {
            qint32 dv = 0;
            if (!cur.readInt(dv)) return false;
            info.dataVersion = dv;
        } else if (tagType == 4 && name == "RandomSeed") {
            qint64 s = 0;
            if (!cur.readLong(s)) return false;
            if (!info.hasSeed) {
                info.hasSeed = true;
                info.seed = s;
            }
        } else if (tagType == 10 && name == "Version") {
            if (!parseVersionCompound(cur, info)) return false;
        } else if (tagType == 10 && name == "WorldGenSettings") {
            if (!parseWorldGenSettingsCompound(cur, info)) return false;
        } else if (tagType == 10 && name == "DataPacks") {
            if (!parseDataPacksCompound(cur, info)) return false;
        } else {
            if (!cur.skipPayload(tagType, 2)) return false;
        }
    }
}

} // namespace

bool ContentArchiveReader::isSafeZipEntryPath(const QString& entryPath, QString* normalizedOut) {
    if (entryPath.isEmpty()) return false;
    if (entryPath.contains('\0')) return false;
    if (entryPath.startsWith('/') || entryPath.startsWith('\\')) return false;
    if (entryPath.size() >= 2 && entryPath[1] == ':') return false; // Drive letter
    if (entryPath.contains('\\')) return false;

    const bool isDir = entryPath.endsWith('/');
    const QStringList parts = entryPath.split('/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;

    QStringList cleanParts;
    for (const QString& part : parts) {
        if (part == "." || part == "..") return false;
        for (const QChar& c : part) {
            if (c.unicode() < 32) return false;
        }
        cleanParts.push_back(part);
    }

    if (normalizedOut) {
        *normalizedOut = cleanParts.join('/') + (isDir ? "/" : "");
    }
    return true;
}

bool ContentArchiveReader::isValidZipFile(const QString& zipPath, QString* errorOut) {
    const QFileInfo fi(zipPath);
    if (!fi.exists() || !fi.isFile()) {
        if (errorOut) *errorOut = "Archive file does not exist.";
        return false;
    }
    const QByteArray pathUtf8 = QFile::encodeName(zipPath);
    unzFile uf = unzOpen64(pathUtf8.constData());
    if (!uf) {
        if (errorOut) *errorOut = "File is not a valid ZIP archive.";
        return false;
    }
    unz_global_info64 gi{};
    const bool ok = (unzGetGlobalInfo64(uf, &gi) == UNZ_OK);
    unzClose(uf);
    if (!ok && errorOut) *errorOut = "Unable to read ZIP central directory.";
    return ok;
}

QStringList ContentArchiveReader::listZipEntries(const QString& zipPath, int maxEntries, QString* errorOut) {
    QStringList result;
    const QByteArray pathUtf8 = QFile::encodeName(zipPath);
    unzFile uf = unzOpen64(pathUtf8.constData());
    if (!uf) {
        if (errorOut) *errorOut = "Failed to open ZIP archive.";
        return result;
    }

    int err = unzGoToFirstFile(uf);
    while (err == UNZ_OK) {
        if (result.size() >= maxEntries) break;
        unz_file_info64 info{};
        char nameBuf[1024];
        if (unzGetCurrentFileInfo64(uf, &info, nameBuf, sizeof(nameBuf) - 1, nullptr, 0, nullptr, 0) == UNZ_OK) {
            nameBuf[sizeof(nameBuf) - 1] = '\0';
            result.push_back(QString::fromUtf8(nameBuf));
        }
        err = unzGoToNextFile(uf);
    }
    unzClose(uf);
    return result;
}

ZipReadResult ContentArchiveReader::readZipEntry(const QString& zipPath,
                                                 const QString& entryPath,
                                                 qint64 maxBytes) {
    ZipReadResult res;
    const QString target = normalizeLookupPath(entryPath);
    if (target.isEmpty()) {
        res.error = "Empty archive entry path.";
        return res;
    }

    const QByteArray pathUtf8 = QFile::encodeName(zipPath);
    unzFile uf = unzOpen64(pathUtf8.constData());
    if (!uf) {
        res.error = "Failed to open ZIP archive.";
        return res;
    }

    const QByteArray entryUtf8 = target.toUtf8();
    int loc = unzLocateFile(uf, entryUtf8.constData(), 1);
    if (loc != UNZ_OK) {
        // Fallback: try case-insensitive match if exact locate fails
        loc = unzLocateFile(uf, entryUtf8.constData(), 2);
    }
    if (loc != UNZ_OK) {
        unzClose(uf);
        res.error = "Entry not found in archive: " + target;
        return res;
    }

    unz_file_info64 info{};
    if (unzGetCurrentFileInfo64(uf, &info, nullptr, 0, nullptr, 0, nullptr, 0) == UNZ_OK) {
        if (maxBytes < 0 || static_cast<quint64>(info.uncompressed_size) > static_cast<quint64>(maxBytes)) {
            unzClose(uf);
            res.error = QString("Archive entry '%1' exceeds size limit.").arg(target);
            return res;
        }
    }

    res.ok = readCurrentUnzFileBounded(uf, maxBytes, res.data, &res.error);
    unzClose(uf);
    return res;
}

QHash<QString, QByteArray> ContentArchiveReader::readZipEntriesBatch(const QString& zipPath,
                                                                     const QStringList& wantedPaths,
                                                                     qint64 maxBytesPerEntry,
                                                                     QStringList* allEntriesOut,
                                                                     QString* errorOut) {
    QHash<QString, QByteArray> out;
    const QByteArray pathUtf8 = QFile::encodeName(zipPath);
    unzFile uf = unzOpen64(pathUtf8.constData());
    if (!uf) {
        if (errorOut) *errorOut = "Failed to open ZIP archive.";
        return out;
    }

    QSet<QString> wanted;
    for (const QString& w : wantedPaths) {
        const QString n = normalizeLookupPath(w);
        if (!n.isEmpty()) wanted.insert(n);
    }

    int err = unzGoToFirstFile(uf);
    int scanned = 0;
    while (err == UNZ_OK && scanned < 16384) {
        ++scanned;
        unz_file_info64 info{};
        char nameBuf[1024];
        if (unzGetCurrentFileInfo64(uf, &info, nameBuf, sizeof(nameBuf) - 1, nullptr, 0, nullptr, 0) == UNZ_OK) {
            nameBuf[sizeof(nameBuf) - 1] = '\0';
            const QString rawName = QString::fromUtf8(nameBuf);
            const QString normName = normalizeLookupPath(rawName);
            if (allEntriesOut) {
                allEntriesOut->push_back(normName);
            }
            if (wanted.contains(normName) && !out.contains(normName)) {
                if (maxBytesPerEntry >= 0 && static_cast<quint64>(info.uncompressed_size) <= static_cast<quint64>(maxBytesPerEntry)) {
                    QByteArray buf;
                    if (readCurrentUnzFileBounded(uf, maxBytesPerEntry, buf, nullptr)) {
                        out.insert(normName, buf);
                    }
                }
                if (!allEntriesOut && out.size() == wanted.size()) {
                    break;
                }
            }
        }
        err = unzGoToNextFile(uf);
    }

    unzClose(uf);
    return out;
}

namespace {

struct MemZipStream {
    const QByteArray* data = nullptr;
    ZPOS64_T pos = 0;
};

voidpf ZCALLBACK memOpen64(voidpf opaque, const void*, int) {
    auto* st = static_cast<MemZipStream*>(opaque);
    if (st) st->pos = 0;
    return st;
}

uLong ZCALLBACK memRead(voidpf, voidpf stream, void* buf, uLong size) {
    auto* st = static_cast<MemZipStream*>(stream);
    if (!st || !st->data) return 0;
    const ZPOS64_T len = static_cast<ZPOS64_T>(st->data->size());
    if (st->pos >= len) return 0;
    const ZPOS64_T avail = len - st->pos;
    const uLong toRead = static_cast<uLong>(qMin<ZPOS64_T>(avail, size));
    std::memcpy(buf, st->data->constData() + st->pos, toRead);
    st->pos += toRead;
    return toRead;
}

uLong ZCALLBACK memWrite(voidpf, voidpf, const void*, uLong) { return 0; }

ZPOS64_T ZCALLBACK memTell64(voidpf, voidpf stream) {
    auto* st = static_cast<MemZipStream*>(stream);
    return st ? st->pos : 0;
}

long ZCALLBACK memSeek64(voidpf, voidpf stream, ZPOS64_T offset, int origin) {
    auto* st = static_cast<MemZipStream*>(stream);
    if (!st || !st->data) return -1;
    const qint64 len = st->data->size();
    qint64 next = static_cast<qint64>(st->pos);
    if (origin == ZLIB_FILEFUNC_SEEK_CUR) next += static_cast<qint64>(offset);
    else if (origin == ZLIB_FILEFUNC_SEEK_END) next = len + static_cast<qint64>(offset);
    else if (origin == ZLIB_FILEFUNC_SEEK_SET) next = static_cast<qint64>(offset);
    else return -1;
    if (next < 0 || next > len) return -1;
    st->pos = static_cast<ZPOS64_T>(next);
    return 0;
}

int ZCALLBACK memClose(voidpf, voidpf) { return 0; }
int ZCALLBACK memError(voidpf, voidpf) { return 0; }

} // namespace

QHash<QString, QByteArray> ContentArchiveReader::readZipEntriesFromMemory(const QByteArray& zipBytes,
                                                                          const QStringList& wantedPaths,
                                                                          qint64 maxBytesPerEntry,
                                                                          QString* errorOut) {
    QHash<QString, QByteArray> found;
    if (zipBytes.size() < 22 || wantedPaths.isEmpty()) return found;

    QHash<QString, QString> normToOriginal;
    for (const QString& w : wantedPaths) {
        normToOriginal.insert(normalizeLookupPath(w), w);
    }

    MemZipStream mem{&zipBytes, 0};
    zlib_filefunc64_def ff{};
    ff.zopen64_file = memOpen64;
    ff.zread_file = memRead;
    ff.zwrite_file = memWrite;
    ff.ztell64_file = memTell64;
    ff.zseek64_file = memSeek64;
    ff.zclose_file = memClose;
    ff.zerror_file = memError;
    ff.opaque = &mem;

    unzFile uf = unzOpen2_64("memory.jar", &ff);
    if (!uf) {
        if (errorOut) *errorOut = "Unable to open in-memory nested ZIP archive.";
        return found;
    }

    int err = unzGoToFirstFile(uf);
    int visited = 0;
    while (err == UNZ_OK && visited < 4096) {
        ++visited;
        unz_file_info64 info{};
        char nameBuf[1024];
        if (unzGetCurrentFileInfo64(uf, &info, nameBuf, sizeof(nameBuf) - 1, nullptr, 0, nullptr, 0) == UNZ_OK) {
            nameBuf[sizeof(nameBuf) - 1] = '\0';
            const QString norm = normalizeLookupPath(QString::fromUtf8(nameBuf));
            auto it = normToOriginal.constFind(norm);
            if (it != normToOriginal.constEnd() && !isZipEntrySymlink(info)) {
                if (maxBytesPerEntry >= 0 && static_cast<quint64>(info.uncompressed_size) <= static_cast<quint64>(maxBytesPerEntry)) {
                    QByteArray data;
                    if (readCurrentUnzFileBounded(uf, maxBytesPerEntry, data, nullptr)) {
                        found.insert(it.value(), std::move(data));
                    }
                }
                if (found.size() == normToOriginal.size()) break;
            }
        }
        err = unzGoToNextFile(uf);
    }

    unzClose(uf);
    return found;
}

bool ContentArchiveReader::extractZipSafely(const QString& zipPath,
                                            const QString& destDir,
                                            const QString& stripPrefix,
                                            int maxFiles,
                                            qint64 maxTotalBytes,
                                            QString* errorOut) {
    const QByteArray pathUtf8 = QFile::encodeName(zipPath);
    unzFile uf = unzOpen64(pathUtf8.constData());
    if (!uf) {
        if (errorOut) *errorOut = "Unable to open ZIP archive: " + zipPath;
        return false;
    }

    QString normPrefix = stripPrefix;
    while (normPrefix.startsWith('/')) normPrefix.remove(0, 1);
    if (!normPrefix.isEmpty() && !normPrefix.endsWith('/')) normPrefix += '/';

    // Pre-validation pass: check all entries for path traversal, symlinks, file count, and declared size (unsigned overflow-safe)
    int fileCount = 0;
    quint64 declaredTotalBytes = 0;
    const quint64 maxTotalUnsigned = (maxTotalBytes > 0) ? static_cast<quint64>(maxTotalBytes) : 0ULL;
    int err = unzGoToFirstFile(uf);
    while (err == UNZ_OK) {
        unz_file_info64 info{};
        char nameBuf[2048];
        if (unzGetCurrentFileInfo64(uf, &info, nameBuf, sizeof(nameBuf) - 1, nullptr, 0, nullptr, 0) != UNZ_OK) {
            unzClose(uf);
            if (errorOut) *errorOut = "Failed reading ZIP entry header.";
            return false;
        }
        nameBuf[sizeof(nameBuf) - 1] = '\0';
        const QString rawName = QString::fromUtf8(nameBuf);

        if (isZipEntrySymlink(info)) {
            unzClose(uf);
            if (errorOut) *errorOut = "Refused archive containing symbolic link or special file entry: " + rawName;
            return false;
        }

        QString norm;
        if (!isSafeZipEntryPath(rawName, &norm)) {
            unzClose(uf);
            if (errorOut) *errorOut = "Refused archive with unsafe path entry: " + rawName;
            return false;
        }

        if (normPrefix.isEmpty() || norm.startsWith(normPrefix)) {
            ++fileCount;
            if (fileCount > maxFiles) {
                unzClose(uf);
                if (errorOut) *errorOut = QString("Refused archive exceeding maximum file count (%1).").arg(maxFiles);
                return false;
            }
            const quint64 entrySize = static_cast<quint64>(info.uncompressed_size);
            if (entrySize > maxTotalUnsigned || declaredTotalBytes > (maxTotalUnsigned - entrySize)) {
                unzClose(uf);
                if (errorOut) *errorOut = QString("Refused archive exceeding maximum uncompressed size (%1 MB).").arg(maxTotalBytes / (1024 * 1024));
                return false;
            }
            declaredTotalBytes += entrySize;
        }
        err = unzGoToNextFile(uf);
    }

    if (!QDir().mkpath(destDir)) {
        unzClose(uf);
        if (errorOut) *errorOut = "Failed to create destination directory: " + destDir;
        return false;
    }

    // Extraction pass with live uncompressed byte tracking (defends against forged ZIP headers!)
    qint64 extractedBytes = 0;
    err = unzGoToFirstFile(uf);
    while (err == UNZ_OK) {
        unz_file_info64 info{};
        char nameBuf[2048];
        if (unzGetCurrentFileInfo64(uf, &info, nameBuf, sizeof(nameBuf) - 1, nullptr, 0, nullptr, 0) != UNZ_OK) {
            unzClose(uf);
            if (errorOut) *errorOut = "Failed reading ZIP entry during extraction.";
            return false;
        }
        nameBuf[sizeof(nameBuf) - 1] = '\0';
        QString norm;
        isSafeZipEntryPath(QString::fromUtf8(nameBuf), &norm);

        QString rel = norm;
        if (!normPrefix.isEmpty()) {
            if (!rel.startsWith(normPrefix)) {
                err = unzGoToNextFile(uf);
                continue;
            }
            rel = rel.mid(normPrefix.size());
        }
        if (rel.isEmpty() || rel == "/") {
            err = unzGoToNextFile(uf);
            continue;
        }

        const bool isDirEntry = rel.endsWith('/');
        const QString cleanRel = isDirEntry ? rel.chopped(1) : rel;
        if (cleanRel.isEmpty() || !DataPaths::isSafeRelativePath(cleanRel)) {
            unzClose(uf);
            if (errorOut) *errorOut = "Unsafe relative path during extraction: " + rel;
            return false;
        }

        const QString targetPath = QDir::cleanPath(destDir + "/" + cleanRel);
        if (!DataPaths::isPathStrictlyInside(destDir, targetPath)) {
            unzClose(uf);
            if (errorOut) *errorOut = "Refused extraction outside destination directory: " + rel;
            return false;
        }

        if (isDirEntry) {
            if (!QDir().mkpath(targetPath)) {
                unzClose(uf);
                if (errorOut) *errorOut = "Failed to create directory: " + targetPath;
                return false;
            }
        } else {
            if (!QDir().mkpath(QFileInfo(targetPath).absolutePath())) {
                unzClose(uf);
                if (errorOut) *errorOut = "Failed to create parent directory for: " + cleanRel;
                return false;
            }
            if (unzOpenCurrentFile(uf) != UNZ_OK) {
                unzClose(uf);
                if (errorOut) *errorOut = "Failed to decompress ZIP entry: " + cleanRel;
                return false;
            }
            QFile outFile(targetPath);
            if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                unzCloseCurrentFile(uf);
                unzClose(uf);
                if (errorOut) *errorOut = "Failed to write extracted file: " + cleanRel;
                return false;
            }
            char buf[32768];
            int n = 0;
            bool writeOk = true;
            while ((n = unzReadCurrentFile(uf, buf, sizeof(buf))) > 0) {
                extractedBytes += n;
                if (extractedBytes > maxTotalBytes) {
                    if (errorOut) *errorOut = "Aborted extraction: decompressed payload exceeded safety size cap.";
                    writeOk = false;
                    break;
                }
                if (outFile.write(buf, n) != n) {
                    if (errorOut) *errorOut = "Disk write failed for: " + cleanRel;
                    writeOk = false;
                    break;
                }
            }
            outFile.close();
            unzCloseCurrentFile(uf);
            if (!writeOk || n < 0) {
                if (n < 0 && errorOut && errorOut->isEmpty()) {
                    *errorOut = "Corrupt ZIP stream while extracting: " + cleanRel;
                }
                unzClose(uf);
                return false;
            }
        }
        err = unzGoToNextFile(uf);
    }

    unzClose(uf);
    return true;
}

bool ContentArchiveReader::createZipFromDirectory(const QString& sourceDir,
                                                  const QString& destZipPath,
                                                  const QString& rootFolderNameInZip,
                                                  QString* errorOut) {
    const QFileInfo srcInfo(sourceDir);
    if (!srcInfo.exists() || !srcInfo.isDir() || srcInfo.isSymLink()) {
        if (errorOut) *errorOut = "Source directory does not exist or is invalid.";
        return false;
    }

    const QFileInfo dstInfo(destZipPath);
    if (!QDir().mkpath(dstInfo.absolutePath())) {
        if (errorOut) *errorOut = "Cannot create destination directory for ZIP export.";
        return false;
    }

    const QString tmpZip = destZipPath + ".hiko-tmp";
    if (QFile::exists(tmpZip)) QFile::remove(tmpZip);

    const QByteArray tmpUtf8 = QFile::encodeName(tmpZip);
    zipFile zf = zipOpen64(tmpUtf8.constData(), APPEND_STATUS_CREATE);
    if (!zf) {
        if (errorOut) *errorOut = "Failed to create temporary ZIP file: " + tmpZip;
        return false;
    }

    QString safePrefix = rootFolderNameInZip.trimmed();
    if (!safePrefix.isEmpty() && !DataPaths::isSafeSingleFileName(safePrefix)) {
        safePrefix = srcInfo.fileName();
    }

    const bool ok = addDirectoryToZipRecursive(zf, srcInfo.absoluteFilePath(), srcInfo.absoluteFilePath(), safePrefix, errorOut);
    if (zipClose(zf, nullptr) != ZIP_OK && ok) {
        QFile::remove(tmpZip);
        if (errorOut) *errorOut = "Failed to finalize ZIP archive.";
        return false;
    }

    if (!ok) {
        QFile::remove(tmpZip);
        return false;
    }

    if (QFile::exists(destZipPath) && !QFile::remove(destZipPath)) {
        QFile::remove(tmpZip);
        if (errorOut) *errorOut = "Failed to replace existing destination ZIP file.";
        return false;
    }
    if (!QFile::rename(tmpZip, destZipPath)) {
        QFile::remove(tmpZip);
        if (errorOut) *errorOut = "Failed to move completed ZIP archive into place.";
        return false;
    }
    return true;
}

bool ContentArchiveReader::inspectZipEntries(const QString& zipPath,
                                             QVector<ZipEntryInfo>* entriesOut,
                                             int maxEntries,
                                             qint64 maxTotalBytes,
                                             QString* errorOut) {
    if (entriesOut) entriesOut->clear();
    const QByteArray pathUtf8 = QFile::encodeName(zipPath);
    unzFile uf = unzOpen64(pathUtf8.constData());
    if (!uf) {
        if (errorOut) *errorOut = "Unable to open ZIP archive: " + zipPath;
        return false;
    }

    int count = 0;
    quint64 totalBytes = 0;
    const quint64 maxTotalUnsigned = (maxTotalBytes > 0) ? static_cast<quint64>(maxTotalBytes) : 0ULL;
    int err = unzGoToFirstFile(uf);
    while (err == UNZ_OK) {
        if (++count > maxEntries) {
            unzClose(uf);
            if (errorOut) *errorOut = QString("Archive exceeds maximum entry limit (%1).").arg(maxEntries);
            return false;
        }
        unz_file_info64 info{};
        char nameBuf[2048];
        if (unzGetCurrentFileInfo64(uf, &info, nameBuf, sizeof(nameBuf) - 1, nullptr, 0, nullptr, 0) != UNZ_OK) {
            unzClose(uf);
            if (errorOut) *errorOut = "Failed reading ZIP entry metadata.";
            return false;
        }
        nameBuf[sizeof(nameBuf) - 1] = '\0';
        const quint64 entrySize = static_cast<quint64>(info.uncompressed_size);
        if (entrySize > maxTotalUnsigned || totalBytes > (maxTotalUnsigned - entrySize)) {
            unzClose(uf);
            if (errorOut) *errorOut = QString("Archive uncompressed size exceeds safety cap (%1 MB).").arg(maxTotalBytes / (1024 * 1024));
            return false;
        }
        totalBytes += entrySize;

        ZipEntryInfo e;
        e.rawPath = QString::fromUtf8(nameBuf);
        e.uncompressedSize = static_cast<qint64>(entrySize);
        e.isDirectory = e.rawPath.endsWith('/');
        e.isSymlink = isZipEntrySymlink(info);
        e.isSafePath = isSafeZipEntryPath(e.rawPath, &e.normalizedPath);

        if (entriesOut) entriesOut->push_back(std::move(e));
        err = unzGoToNextFile(uf);
    }

    unzClose(uf);
    return true;
}

bool ContentArchiveReader::createZipFromEntries(const QString& destZipPath,
                                                const QVector<QPair<QString, QByteArray>>& memoryEntries,
                                                const QVector<QPair<QString, QString>>& diskFileEntries,
                                                QString* errorOut) {
    const QFileInfo dstInfo(destZipPath);
    if (!QDir().mkpath(dstInfo.absolutePath())) {
        if (errorOut) *errorOut = "Cannot create destination directory for ZIP archive.";
        return false;
    }

    const QString tmpZip = destZipPath + ".hiko-tmp";
    if (QFile::exists(tmpZip)) QFile::remove(tmpZip);

    const QByteArray tmpUtf8 = QFile::encodeName(tmpZip);
    zipFile zf = zipOpen64(tmpUtf8.constData(), APPEND_STATUS_CREATE);
    if (!zf) {
        if (errorOut) *errorOut = "Failed to create temporary ZIP archive: " + tmpZip;
        return false;
    }

    auto makeDate = [](const QDateTime& dt) {
        zip_fileinfo zi{};
        zi.tmz_date.tm_sec = dt.time().second();
        zi.tmz_date.tm_min = dt.time().minute();
        zi.tmz_date.tm_hour = dt.time().hour();
        zi.tmz_date.tm_mday = dt.date().day();
        zi.tmz_date.tm_mon = dt.date().month() - 1;
        zi.tmz_date.tm_year = dt.date().year();
        return zi;
    };

    QSet<QString> seen;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    bool ok = true;

    for (const auto& pair : memoryEntries) {
        QString norm;
        if (!isSafeZipEntryPath(pair.first, &norm) || norm.endsWith('/')) {
            if (errorOut) *errorOut = "Refused unsafe archive entry path: " + pair.first;
            ok = false;
            break;
        }
        if (seen.contains(norm)) continue;
        seen.insert(norm);

        zip_fileinfo zi = makeDate(now);
        const QByteArray nameUtf8 = norm.toUtf8();
        if (zipOpenNewFileInZip64(zf, nameUtf8.constData(), &zi, nullptr, 0, nullptr, 0, nullptr,
                                  Z_DEFLATED, Z_DEFAULT_COMPRESSION, 0) != ZIP_OK) {
            if (errorOut) *errorOut = "Failed to open ZIP entry for writing: " + norm;
            ok = false;
            break;
        }
        if (!pair.second.isEmpty()
            && zipWriteInFileInZip(zf, pair.second.constData(), static_cast<unsigned int>(pair.second.size())) != ZIP_OK) {
            zipCloseFileInZip(zf);
            if (errorOut) *errorOut = "Failed writing ZIP entry: " + norm;
            ok = false;
            break;
        }
        zipCloseFileInZip(zf);
    }

    if (ok) {
        for (const auto& pair : diskFileEntries) {
            QString norm;
            if (!isSafeZipEntryPath(pair.first, &norm) || norm.endsWith('/')) {
                if (errorOut) *errorOut = "Refused unsafe archive entry path: " + pair.first;
                ok = false;
                break;
            }
            if (seen.contains(norm)) continue;

            const QFileInfo fi(pair.second);
            if (!fi.exists() || !fi.isFile() || fi.isSymLink()) continue;
            seen.insert(norm);

            QFile in(fi.absoluteFilePath());
            if (!in.open(QIODevice::ReadOnly)) {
                if (errorOut) *errorOut = "Failed to read file for export: " + fi.fileName();
                ok = false;
                break;
            }
            zip_fileinfo zi = makeDate(fi.lastModified());
            const QByteArray nameUtf8 = norm.toUtf8();
            const int useZip64 = (fi.size() >= (1LL << 31)) ? 1 : 0;
            if (zipOpenNewFileInZip64(zf, nameUtf8.constData(), &zi, nullptr, 0, nullptr, 0, nullptr,
                                      Z_DEFLATED, Z_DEFAULT_COMPRESSION, useZip64) != ZIP_OK) {
                if (errorOut) *errorOut = "Failed to open ZIP entry for writing: " + norm;
                ok = false;
                break;
            }
            char buf[32768];
            while (!in.atEnd()) {
                const qint64 n = in.read(buf, sizeof(buf));
                if (n < 0) {
                    if (errorOut) *errorOut = "Failed reading file during export: " + fi.fileName();
                    ok = false;
                    break;
                }
                if (n > 0 && zipWriteInFileInZip(zf, buf, static_cast<unsigned int>(n)) != ZIP_OK) {
                    if (errorOut) *errorOut = "Failed writing ZIP entry: " + norm;
                    ok = false;
                    break;
                }
            }
            zipCloseFileInZip(zf);
            if (!ok) break;
        }
    }

    if (zipClose(zf, nullptr) != ZIP_OK && ok) {
        QFile::remove(tmpZip);
        if (errorOut) *errorOut = "Failed to finalize ZIP archive.";
        return false;
    }
    if (!ok) {
        QFile::remove(tmpZip);
        return false;
    }
    if (QFile::exists(destZipPath) && !QFile::remove(destZipPath)) {
        QFile::remove(tmpZip);
        if (errorOut) *errorOut = "Failed to replace destination ZIP archive.";
        return false;
    }
    if (!QFile::rename(tmpZip, destZipPath)) {
        QFile::remove(tmpZip);
        if (errorOut) *errorOut = "Failed to move completed ZIP archive into place.";
        return false;
    }
    return true;
}

bool ContentArchiveReader::gunzipBounded(const QByteArray& compressed,
                                         QByteArray& out,
                                         qint64 maxOutputBytes,
                                         QString* errorOut) {
    out.clear();
    if (compressed.isEmpty()) {
        if (errorOut) *errorOut = "Empty compressed input.";
        return false;
    }

    z_stream strm{};
    strm.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(compressed.constData()));
    strm.avail_in = static_cast<uInt>(compressed.size());

    if (inflateInit2(&strm, 16 + MAX_WBITS) != Z_OK) {
        if (errorOut) *errorOut = "Failed to initialize zlib GZip decoder.";
        return false;
    }

    char buf[16384];
    int ret = Z_OK;
    while (ret == Z_OK) {
        strm.next_out = reinterpret_cast<Bytef*>(buf);
        strm.avail_out = sizeof(buf);
        ret = inflate(&strm, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            inflateEnd(&strm);
            if (errorOut) *errorOut = "GZip decompression failed (corrupt or invalid stream).";
            return false;
        }
        const int produced = static_cast<int>(sizeof(buf) - strm.avail_out);
        if (produced > 0) {
            if (out.size() + produced > maxOutputBytes) {
                inflateEnd(&strm);
                if (errorOut) *errorOut = "GZip output exceeds safety limit.";
                return false;
            }
            out.append(buf, produced);
        }
    }

    inflateEnd(&strm);
    return (ret == Z_STREAM_END);
}

bool ContentArchiveReader::gzipCompress(const QByteArray& raw, QByteArray& out, QString* errorOut) {
    out.clear();
    z_stream strm{};
    if (deflateInit2(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        if (errorOut) *errorOut = "Failed to initialize zlib GZip encoder.";
        return false;
    }

    strm.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(raw.constData()));
    strm.avail_in = static_cast<uInt>(raw.size());

    char buf[16384];
    int ret = Z_OK;
    while (ret == Z_OK) {
        strm.next_out = reinterpret_cast<Bytef*>(buf);
        strm.avail_out = sizeof(buf);
        ret = deflate(&strm, Z_FINISH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            deflateEnd(&strm);
            if (errorOut) *errorOut = "GZip compression failed.";
            return false;
        }
        const int produced = static_cast<int>(sizeof(buf) - strm.avail_out);
        if (produced > 0) out.append(buf, produced);
    }

    deflateEnd(&strm);
    return (ret == Z_STREAM_END);
}

WorldLevelDatInfo ContentArchiveReader::parseLevelDatFile(const QString& levelDatPath) {
    WorldLevelDatInfo info;
    QFile f(levelDatPath);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
        info.error = "Unable to open level.dat.";
        return info;
    }
    if (f.size() > kDefaultMaxLevelDatBytes) {
        info.error = "level.dat exceeds safety size limit.";
        return info;
    }
    const QByteArray raw = f.readAll();
    f.close();
    return parseLevelDatBytes(raw);
}

WorldLevelDatInfo ContentArchiveReader::parseLevelDatBytes(const QByteArray& rawOrGzipBytes) {
    WorldLevelDatInfo info;
    if (rawOrGzipBytes.size() < 4) {
        info.error = "level.dat is too small or empty.";
        return info;
    }

    QByteArray nbt;
    const bool isGzip = (static_cast<uchar>(rawOrGzipBytes.at(0)) == 0x1F &&
                         static_cast<uchar>(rawOrGzipBytes.at(1)) == 0x8B);
    if (isGzip) {
        if (!gunzipBounded(rawOrGzipBytes, nbt, kDefaultMaxLevelDatBytes, &info.error)) {
            return info;
        }
    } else {
        nbt = rawOrGzipBytes;
    }

    NbtCursor cur(nbt);
    quint8 rootType = 0;
    if (!cur.readUByte(rootType) || rootType != 10) {
        info.error = "Invalid NBT root tag (expected TAG_Compound).";
        return info;
    }
    QString rootName;
    if (!cur.readString(rootName)) {
        info.error = "Truncated NBT root header.";
        return info;
    }

    bool foundData = false;
    while (true) {
        quint8 tagType = 0;
        if (!cur.readUByte(tagType)) {
            info.error = "Unexpected end of NBT root compound.";
            return info;
        }
        if (tagType == 0) break;
        QString name;
        if (!cur.readString(name)) {
            info.error = "Truncated NBT tag name.";
            return info;
        }
        if (tagType == 10 && name == "Data") {
            if (!parseDataCompound(cur, info)) {
                info.error = "Failed parsing Data compound in level.dat.";
                return info;
            }
            foundData = true;
            break; // All world metadata lives inside Data
        } else {
            if (!cur.skipPayload(tagType, 1)) {
                info.error = "Corrupt NBT tag payload in level.dat.";
                return info;
            }
        }
    }

    if (!foundData) {
        info.error = "Missing Data compound in level.dat.";
        return info;
    }

    info.valid = true;
    return info;
}

} // namespace hiko
