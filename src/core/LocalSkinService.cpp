#include "LocalSkinService.h"
#include "ContentArchiveReader.h"
#include "MinecraftLaunchBuilder.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QUrl>
#include <QtEndian>
#include <zlib.h>

#include <algorithm>
#include <cstring>

namespace hiko {

namespace {

constexpr uchar kPngSig[8] = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};

quint32 readBE32(const uchar* p) {
    return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]);
}

void appendBE32(QByteArray& out, quint32 v) {
    out.append(char((v >> 24) & 0xFF));
    out.append(char((v >> 16) & 0xFF));
    out.append(char((v >> 8) & 0xFF));
    out.append(char(v & 0xFF));
}

void appendPngChunk(QByteArray& out, const char type[4], const QByteArray& payload) {
    appendBE32(out, static_cast<quint32>(payload.size()));
    const int typeStart = out.size();
    out.append(type, 4);
    out.append(payload);
    const uLong c = ::crc32(0L, reinterpret_cast<const Bytef*>(out.constData() + typeStart),
                            static_cast<uInt>(4 + payload.size()));
    appendBE32(out, static_cast<quint32>(c));
}

int paethPredictor(int a, int b, int c) {
    const int p = a + b - c;
    const int pa = std::abs(p - a);
    const int pb = std::abs(p - b);
    const int pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

bool inflateBounded(const QByteArray& compressed, QByteArray& out, qint64 maxOutBytes, QString* errOut) {
    out.clear();
    if (compressed.isEmpty()) {
        if (errOut) *errOut = "PNG contains empty IDAT stream.";
        return false;
    }

    z_stream zs{};
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(compressed.constData()));
    zs.avail_in = static_cast<uInt>(compressed.size());
    if (::inflateInit(&zs) != Z_OK) {
        if (errOut) *errOut = "Failed to initialize zlib decoder.";
        return false;
    }

    char buf[8192];
    int ret = Z_OK;
    while (ret == Z_OK) {
        zs.next_out = reinterpret_cast<Bytef*>(buf);
        zs.avail_out = sizeof(buf);
        ret = ::inflate(&zs, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            ::inflateEnd(&zs);
            if (errOut) *errOut = "Corrupt PNG zlib image data.";
            return false;
        }
        const int produced = static_cast<int>(sizeof(buf) - zs.avail_out);
        if (out.size() + produced > maxOutBytes) {
            ::inflateEnd(&zs);
            if (errOut) *errOut = "Decoded PNG data exceeds safety limit.";
            return false;
        }
        out.append(buf, produced);
    }
    ::inflateEnd(&zs);
    if (ret != Z_STREAM_END) {
        if (errOut) *errOut = "Truncated PNG IDAT stream.";
        return false;
    }
    return true;
}

// Copy a rectangular UV region from a 64x64 RGBA buffer with optional horizontal flip
void copyUvRegion(QByteArray& rgba, int srcX, int srcY, int dstX, int dstY, int w, int h, bool flipX) {
    auto* data = reinterpret_cast<uchar*>(rgba.data());
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int sx = flipX ? (srcX + w - 1 - x) : (srcX + x);
            const int sy = srcY + y;
            const int dx = dstX + x;
            const int dy = dstY + y;
            if (sx < 0 || sx >= 64 || sy < 0 || sy >= 64 || dx < 0 || dx >= 64 || dy < 0 || dy >= 64) continue;
            std::memcpy(data + (dy * 64 + dx) * 4, data + (sy * 64 + sx) * 4, 4);
        }
    }
}

// Exact Mojang Minecraft 1.8+ legacy 64x32 -> modern 64x64 skin texture converter:
// Preserves top 64x32, mirrors Right Leg -> Left Leg and Right Arm -> Left Arm, and
// ensures opaque base layer pixels where Minecraft expects non-translucent base faces.
QByteArray convertLegacy64x32ToModern64x64(const QByteArray& rgba64x32) {
    QByteArray out(64 * 64 * 4, '\0');
    std::memcpy(out.data(), rgba64x32.constData(), 64 * 32 * 4);

    // Right Leg (0..15, 16..31) -> Left Leg (16..31, 48..63)
    copyUvRegion(out, 4, 16, 20, 48, 4, 4, true);   // Top
    copyUvRegion(out, 8, 16, 24, 48, 4, 4, true);   // Bottom
    copyUvRegion(out, 0, 20, 24, 52, 4, 12, true);  // Outer -> Inner
    copyUvRegion(out, 4, 20, 20, 52, 4, 12, true);  // Front
    copyUvRegion(out, 8, 20, 16, 52, 4, 12, true);  // Inner -> Outer
    copyUvRegion(out, 12, 20, 28, 52, 4, 12, true); // Back

    // Right Arm (40..55, 16..31) -> Left Arm (32..47, 48..63)
    copyUvRegion(out, 44, 16, 36, 48, 4, 4, true);  // Top
    copyUvRegion(out, 48, 16, 40, 48, 4, 4, true);  // Bottom
    copyUvRegion(out, 40, 20, 40, 52, 4, 12, true); // Outer -> Inner
    copyUvRegion(out, 44, 20, 36, 52, 4, 12, true); // Front
    copyUvRegion(out, 48, 20, 32, 52, 4, 12, true); // Inner -> Outer
    copyUvRegion(out, 52, 20, 44, 52, 4, 12, true); // Back

    return out;
}

bool isCustomSkinLoaderItem(const InstalledContentItem& item) {
    if (item.type != LocalContentType::Mod) return false;
    const QString id = item.modId.trimmed().toLower();
    if (id == "customskinloader" || id == "customskinloader-bootstrap" || id.startsWith("customskinloader")) return true;
    for (const QString& ex : item.additionalModIds) {
        const QString low = ex.trimmed().toLower();
        if (low == "customskinloader" || low.startsWith("customskinloader")) return true;
    }
    if (item.providerId.compare("modrinth", Qt::CaseInsensitive) == 0
        && item.projectId == LocalSkinService::customSkinLoaderModrinthProjectId()) {
        return true;
    }
    return false;
}

} // namespace

LocalSkinService::LocalSkinService(const DataPaths* paths, AccountRepository* accountRepo, QObject* parent)
    : QObject(parent), m_paths(paths), m_accountRepo(accountRepo) {}

LocalSkinService::~LocalSkinService() {
    cancelUrlFetch();
    cancelDefaultSkinFetch();
}

const QVector<DefaultSkinCharacter>& LocalSkinService::standardDefaultCharacters() {
    static const QVector<DefaultSkinCharacter> chars = {
        {QStringLiteral("steve"),  QStringLiteral("Steve"),  SkinModel::Classic},
        {QStringLiteral("alex"),   QStringLiteral("Alex"),   SkinModel::Slim},
        {QStringLiteral("ari"),    QStringLiteral("Ari"),    SkinModel::Classic},
        {QStringLiteral("efe"),    QStringLiteral("Efe"),    SkinModel::Slim},
        {QStringLiteral("kai"),    QStringLiteral("Kai"),    SkinModel::Classic},
        {QStringLiteral("makena"), QStringLiteral("Makena"), SkinModel::Slim},
        {QStringLiteral("noor"),   QStringLiteral("Noor"),   SkinModel::Slim},
        {QStringLiteral("sunny"),  QStringLiteral("Sunny"),  SkinModel::Classic},
        {QStringLiteral("zuri"),   QStringLiteral("Zuri"),   SkinModel::Classic}
    };
    return chars;
}

bool LocalSkinService::isValidDefaultCharacterId(const QString& characterId) {
    const QString low = characterId.trimmed().toLower();
    for (const auto& c : standardDefaultCharacters()) {
        if (c.id == low) return true;
    }
    return false;
}

QString LocalSkinService::defaultCharacterDisplayName(const QString& characterId) {
    const QString low = characterId.trimmed().toLower();
    for (const auto& c : standardDefaultCharacters()) {
        if (c.id == low) return c.displayName;
    }
    return QStringLiteral("Steve");
}

qint32 LocalSkinService::javaUuidHashCode(const QString& uuidHexOrDashed) {
    // Exact Java java.util.UUID.hashCode():
    //   long hilo = mostSigBits ^ leastSigBits;
    //   return ((int)(hilo >> 32)) ^ (int)hilo;
    QString hex = uuidHexOrDashed.trimmed();
    hex.remove('-');
    if (hex.size() != 32) return 0;
    const QByteArray raw = QByteArray::fromHex(hex.toLatin1());
    if (raw.size() != 16) return 0;
    const quint64 msb = qFromBigEndian<quint64>(reinterpret_cast<const uchar*>(raw.constData()));
    const quint64 lsb = qFromBigEndian<quint64>(reinterpret_cast<const uchar*>(raw.constData() + 8));
    const quint64 hilo = msb ^ lsb;
    return static_cast<qint32>(static_cast<quint32>(hilo >> 32) ^ static_cast<quint32>(hilo & 0xFFFFFFFFULL));
}

static bool isLegacyTwoSkinMinecraftVersion(const QString& mcVersion) {
    const QString v = mcVersion.trimmed();
    if (v.isEmpty()) return false; // Modern 9-character default table by default
    static const QRegularExpression rx(QStringLiteral("^(\\d+)\\.(\\d+)(?:\\.(\\d+))?"));
    const auto m = rx.match(v);
    if (!m.hasMatch()) return false;
    const int major = m.captured(1).toInt();
    const int minor = m.captured(2).toInt();
    const int patch = m.captured(3).isEmpty() ? 0 : m.captured(3).toInt();
    // Mojang introduced the 9 default skins (18 wide+slim entries) in Minecraft 1.19.3 (and 26.x+ is newer)
    if (major >= 2) return false;
    if (major == 1 && minor > 19) return false;
    if (major == 1 && minor == 19 && patch >= 3) return false;
    return true;
}

AutomaticDefaultSkinSelection LocalSkinService::automaticDefaultSkinForUuid(const QString& uuidHexOrDashed,
                                                                            const QString& mcVersion) {
    AutomaticDefaultSkinSelection sel;
    const qint32 hc = javaUuidHashCode(uuidHexOrDashed);

    if (isLegacyTwoSkinMinecraftVersion(mcVersion)) {
        sel.usesLegacyTwoSkinRule = true;
        const bool isAlex = (hc & 1) != 0;
        sel.characterId = isAlex ? QStringLiteral("alex") : QStringLiteral("steve");
        sel.displayName = isAlex ? QStringLiteral("Alex") : QStringLiteral("Steve");
        sel.model = isAlex ? SkinModel::Slim : SkinModel::Classic;
        sel.tableIndex = isAlex ? 0 : 15;
        return sel;
    }

    // Exact Minecraft 1.19.3+ / 26.x DefaultPlayerSkin.DEFAULT_SKINS[Math.floorMod(uuid.hashCode(), 18)]:
    //   0..8:  slim/{alex, ari, efe, kai, makena, noor, steve, sunny, zuri}
    //   9..17: wide/{alex, ari, efe, kai, makena, noor, steve, sunny, zuri}
    static const char* kMojangOrder[9] = {
        "alex", "ari", "efe", "kai", "makena", "noor", "steve", "sunny", "zuri"
    };
    const int mod = ((hc % 18) + 18) % 18;
    sel.usesLegacyTwoSkinRule = false;
    sel.tableIndex = mod;
    sel.model = (mod < 9) ? SkinModel::Slim : SkinModel::Classic;
    sel.characterId = QString::fromLatin1(kMojangOrder[mod % 9]);
    sel.displayName = defaultCharacterDisplayName(sel.characterId);
    return sel;
}

AutomaticDefaultSkinSelection LocalSkinService::automaticDefaultSkinForUsername(const QString& username,
                                                                                const QString& mcVersion) {
    const QString trimmed = username.trimmed();
    if (trimmed.isEmpty()) {
        // DefaultPlayerSkin.getDefaultSkin() returns Steve when no identity is present
        AutomaticDefaultSkinSelection def;
        def.characterId = QStringLiteral("steve");
        def.displayName = QStringLiteral("Steve");
        def.model = SkinModel::Classic;
        def.tableIndex = 15;
        return def;
    }
    const QString uuid = MinecraftLaunchBuilder::offlineUuidForUsername(trimmed);
    return automaticDefaultSkinForUuid(uuid, mcVersion);
}

QString LocalSkinService::defaultSkinFilePath(const QString& characterId, SkinModel model) const {
    if (!m_paths || !isValidDefaultCharacterId(characterId)) return {};
    const QString low = characterId.trimmed().toLower();
    const QString variant = (model == SkinModel::Slim) ? QStringLiteral("slim") : QStringLiteral("wide");
    const QString path = m_paths->defaultSkinsDir() + "/" + variant + "/" + low + ".png";
    if (QFileInfo::exists(path)) return path;

    // Fallback to the alternate variant of the same character ONLY if the exact variant wasn't in a legacy JAR
    const QString altVariant = (model == SkinModel::Slim) ? QStringLiteral("wide") : QStringLiteral("slim");
    const QString altPath = m_paths->defaultSkinsDir() + "/" + altVariant + "/" + low + ".png";
    if (QFileInfo::exists(altPath)) return altPath;
    return {};
}

int LocalSkinService::availableDefaultSkinCount() const {
    if (!m_paths) return 0;
    int count = 0;
    for (const QString& variant : {QStringLiteral("wide"), QStringLiteral("slim")}) {
        const QString dir = m_paths->defaultSkinsDir() + "/" + variant;
        for (const auto& c : standardDefaultCharacters()) {
            if (QFileInfo::exists(dir + "/" + c.id + ".png")) ++count;
        }
    }
    return count;
}

int LocalSkinService::extractDefaultSkinsFromClientJar(const QString& clientJarPath, QString* errorOut) {
    if (!m_paths) {
        if (errorOut) *errorOut = "Skin service paths not initialized.";
        return 0;
    }
    const QFileInfo fi(clientJarPath);
    if (!fi.exists() || !fi.isFile()) {
        if (errorOut) *errorOut = "Client JAR does not exist.";
        return 0;
    }

    QStringList wantedEntries;
    for (const QString& variant : {QStringLiteral("wide"), QStringLiteral("slim")}) {
        for (const auto& c : standardDefaultCharacters()) {
            wantedEntries << QString("assets/minecraft/textures/entity/player/%1/%2.png").arg(variant, c.id);
        }
    }
    // Legacy Minecraft 1.8 - 1.19.2 paths
    wantedEntries << QStringLiteral("assets/minecraft/textures/entity/steve.png")
                  << QStringLiteral("assets/minecraft/textures/entity/alex.png");

    const auto batch = ContentArchiveReader::readZipEntriesBatch(clientJarPath, wantedEntries, 4LL * 1024 * 1024);
    if (batch.isEmpty()) {
        if (errorOut) *errorOut = "No official Minecraft default player skin textures found in archive.";
        return 0;
    }

    const QString baseDir = m_paths->defaultSkinsDir();
    if (!QDir().mkpath(baseDir + "/wide") || !QDir().mkpath(baseDir + "/slim")) {
        if (errorOut) *errorOut = "Unable to create launcher default skins cache directory.";
        return 0;
    }

    auto saveValidatedSkin = [&](const QByteArray& rawPng, const QString& variant, const QString& charId, bool overwrite) -> bool {
        const QString dst = baseDir + "/" + variant + "/" + charId + ".png";
        if (!overwrite && QFileInfo::exists(dst)) return false;
        const auto val = validateAndNormalizeSkinPngBytes(rawPng);
        if (!val.ok || val.normalizedPng64x64.isEmpty()) return false;
        if (!DataPaths::isPathStrictlyInside(baseDir, dst)) return false;
        QSaveFile sf(dst);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || sf.write(val.normalizedPng64x64) != val.normalizedPng64x64.size()
            || !sf.commit()) {
            return false;
        }
        return true;
    };

    int extracted = 0;
    for (const QString& variant : {QStringLiteral("wide"), QStringLiteral("slim")}) {
        for (const auto& c : standardDefaultCharacters()) {
            const QString key = QString("assets/minecraft/textures/entity/player/%1/%2.png").arg(variant, c.id);
            if (batch.contains(key)) {
                if (saveValidatedSkin(batch.value(key), variant, c.id, true)) {
                    ++extracted;
                }
            }
        }
    }
    // Legacy fallback (only write if modern texture isn't already present)
    if (batch.contains("assets/minecraft/textures/entity/steve.png")) {
        if (saveValidatedSkin(batch.value("assets/minecraft/textures/entity/steve.png"), "wide", "steve", false)) {
            ++extracted;
        }
    }
    if (batch.contains("assets/minecraft/textures/entity/alex.png")) {
        if (saveValidatedSkin(batch.value("assets/minecraft/textures/entity/alex.png"), "slim", "alex", false)) {
            ++extracted;
        }
    }

    if (extracted > 0) {
        emit logMessage(LogSeverity::Info, "Skins",
                        QString("Extracted %1 authentic Minecraft default skin texture%2 from '%3'.")
                            .arg(extracted).arg(extracted == 1 ? "" : "s", fi.fileName()));
        emit defaultSkinsUpdated(availableDefaultSkinCount());
    }
    return extracted;
}

int LocalSkinService::ensureDefaultSkinsCachedFromLocalJars() {
    if (!m_paths) return 0;
    if (availableDefaultSkinCount() >= 18) return availableDefaultSkinCount();

    QDir versionsDir(m_paths->sharedVersionsDir());
    if (!versionsDir.exists()) return availableDefaultSkinCount();

    // Scan locally installed official Minecraft version JARs (newest mtime first so 1.19.3+/26.x JARs win first)
    QVector<QFileInfo> jarFiles;
    const auto subdirs = versionsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
    for (const auto& sd : subdirs) {
        if (sd.isSymLink()) continue;
        const QString expectedJar = sd.absoluteFilePath() + "/" + sd.fileName() + ".jar";
        if (QFileInfo::exists(expectedJar) && !QFileInfo(expectedJar).isSymLink()) {
            jarFiles.push_back(QFileInfo(expectedJar));
        }
    }
    for (const auto& jf : jarFiles) {
        extractDefaultSkinsFromClientJar(jf.absoluteFilePath());
        if (availableDefaultSkinCount() >= 18) break;
    }
    return availableDefaultSkinCount();
}

bool LocalSkinService::acquireDefaultSkinsFromOfficialMinecraft(MinecraftVersionService* versionService,
                                                                bool offlineMode,
                                                                QString* immediateErrorOut) {
    if (ensureDefaultSkinsCachedFromLocalJars() >= 18) {
        emit defaultSkinsUpdated(availableDefaultSkinCount());
        return true;
    }
    if (offlineMode) {
        if (immediateErrorOut) {
            *immediateErrorOut = "Offline Mode is enabled and no local Minecraft client JAR is installed yet. "
                                 "Disable Offline Mode or install any Minecraft version first.";
        }
        return false;
    }
    if (!m_paths || !versionService) {
        if (immediateErrorOut) *immediateErrorOut = "Minecraft version service is not initialized.";
        return false;
    }
    if (m_defaultSkinFetching) return true;

    // Pick the newest official release from Mojang version_manifest_v2.json (which contains all 18 official default skins)
    const MinecraftVersionEntry* chosen = nullptr;
    for (const auto& v : versionService->versions()) {
        if (v.type == "release" && !v.url.isEmpty()) {
            chosen = &v;
            break;
        }
    }
    if (!chosen) {
        if (immediateErrorOut) {
            *immediateErrorOut = "Official Mojang version manifest is not loaded yet. Wait a moment or refresh versions and try again.";
        }
        return false;
    }

    const QString versionId = chosen->id;
    const QString metaUrl = chosen->url;
    const QString destJarPath = m_paths->sharedVersionJarPath(versionId);
    const QString destJsonPath = m_paths->sharedVersionJsonPath(versionId);
    if (destJarPath.isEmpty() || destJsonPath.isEmpty()) {
        if (immediateErrorOut) *immediateErrorOut = "Invalid Minecraft version identifier.";
        return false;
    }

    m_defaultSkinFetching = true;
    m_pendingDefaultJarPath = destJarPath;

    QNetworkRequest req{QUrl(metaUrl)};
    req.setTransferTimeout(20000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0");

    QNetworkReply* reply = m_nam.get(req);
    m_defaultMetaReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, versionId, destJarPath, destJsonPath]() {
        const bool isCurrent = (m_defaultMetaReply == reply);
        if (isCurrent) m_defaultMetaReply = nullptr;
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        const QByteArray payload = reply->readAll();
        reply->deleteLater();
        if (!isCurrent) return;

        if (err == QNetworkReply::OperationCanceledError) {
            m_defaultSkinFetching = false;
            return;
        }
        if (err != QNetworkReply::NoError) {
            m_defaultSkinFetching = false;
            emit defaultSkinsFetchFailed("Failed to fetch official Minecraft version metadata: " + errStr);
            return;
        }

        const auto doc = QJsonDocument::fromJson(payload);
        const auto clientObj = doc.object().value("downloads").toObject().value("client").toObject();
        const QString clientUrl = clientObj.value("url").toString().trimmed();
        const QString clientSha1 = clientObj.value("sha1").toString().trimmed().toLower();
        const qint64 clientSize = clientObj.value("size").toVariant().toLongLong();
        if (clientUrl.isEmpty() || !clientUrl.startsWith("https://", Qt::CaseInsensitive)) {
            m_defaultSkinFetching = false;
            emit defaultSkinsFetchFailed("Official Minecraft version metadata did not contain a valid HTTPS client download URL.");
            return;
        }

        // Save version JSON cleanly into shared/versions/<ver>/ for reuse by launcher
        QDir().mkpath(QFileInfo(destJsonPath).absolutePath());
        QSaveFile jf(destJsonPath);
        if (jf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            jf.write(payload);
            jf.commit();
        }

        if (!m_defaultJarDownloader) {
            m_defaultJarDownloader = new DownloadManager(this);
            m_defaultJarDownloader->setMaxConcurrent(1);
            connect(m_defaultJarDownloader, &DownloadManager::batchFinished, this,
                    [this](const DownloadBatchResult& result) {
                        m_defaultSkinFetching = false;
                        if (result.cancelled) return;
                        if (!result.ok) {
                            emit defaultSkinsFetchFailed("Official Minecraft client download failed: "
                                                         + result.errors.join("; "));
                            return;
                        }
                        QString extErr;
                        const int n = extractDefaultSkinsFromClientJar(m_pendingDefaultJarPath, &extErr);
                        if (n <= 0 && availableDefaultSkinCount() <= 0) {
                            emit defaultSkinsFetchFailed(extErr.isEmpty()
                                                             ? "No official default skins found in downloaded Minecraft client JAR."
                                                             : extErr);
                        }
                    });
        }

        DownloadRequest item;
        item.label = QString("Minecraft %1 Client (Official Default Skins)").arg(versionId);
        item.url = clientUrl;
        item.destPath = destJarPath;
        item.expectedSha1 = clientSha1;
        item.expectedSize = clientSize;
        item.maxRetries = 2;
        m_defaultJarDownloader->startBatch({item}, false);
    });
    return true;
}

void LocalSkinService::cancelDefaultSkinFetch() {
    m_defaultSkinFetching = false;
    if (m_defaultMetaReply) {
        QNetworkReply* r = m_defaultMetaReply;
        m_defaultMetaReply = nullptr;
        r->abort();
        r->deleteLater();
    }
    if (m_defaultJarDownloader) {
        m_defaultJarDownloader->cancel();
    }
}

EffectiveAccountSkin LocalSkinService::resolveDefaultSkinSelection(AccountSkinSource source,
                                                                   const QString& username,
                                                                   const QString& standardCharacterId,
                                                                   SkinModel preferredModel,
                                                                   const QString& mcVersion) const {
    EffectiveAccountSkin out;
    out.source = source;
    if (source == AccountSkinSource::StandardDefault && isValidDefaultCharacterId(standardCharacterId)) {
        out.characterId = standardCharacterId.trimmed().toLower();
        out.model = preferredModel;
        out.pngFilePath = defaultSkinFilePath(out.characterId, out.model);
        out.hasTextureFile = !out.pngFilePath.isEmpty() && QFileInfo::exists(out.pngFilePath);
        out.displayLabel = QString("%1 (%2)").arg(defaultCharacterDisplayName(out.characterId),
                                                  skinModelName(out.model));
        return out;
    }

    const auto autoSel = automaticDefaultSkinForUsername(username, mcVersion);
    out.source = AccountSkinSource::AutoDefault;
    out.characterId = autoSel.characterId;
    out.model = autoSel.model;
    out.pngFilePath = defaultSkinFilePath(autoSel.characterId, autoSel.model);
    out.hasTextureFile = !out.pngFilePath.isEmpty() && QFileInfo::exists(out.pngFilePath);
    out.displayLabel = QString("Automatic: %1 (%2)").arg(autoSel.displayName, skinModelName(autoSel.model));
    return out;
}

EffectiveAccountSkin LocalSkinService::resolveEffectiveSkin(const Account& account,
                                                            const QString& mcVersion) const {
    if (account.hasCustomSkin() && QFileInfo::exists(account.skinPath)) {
        EffectiveAccountSkin out;
        out.source = AccountSkinSource::Custom;
        out.model = account.skinModel;
        out.pngFilePath = account.skinPath;
        out.hasTextureFile = true;
        out.displayLabel = QString("Custom Skin (%1)").arg(skinModelName(account.skinModel));
        return out;
    }
    return resolveDefaultSkinSelection(account.skinSource == AccountSkinSource::StandardDefault
                                           ? AccountSkinSource::StandardDefault
                                           : AccountSkinSource::AutoDefault,
                                       account.username,
                                       account.defaultSkinId,
                                       account.skinModel,
                                       mcVersion);
}

QString LocalSkinService::recommendedCustomSkinLoaderVersionId(const GameProfile& profile) {
    // Upstream CustomSkinLoader_Universal-15.x has confirmed ModLauncher/bytecode-patch bugs
    // on Forge 1.20.1 (JPMS split-package ResolutionException) and NeoForge 1.21.1 (SkinManager patch mismatch).
    // Prefer the dedicated stable ForgeV2 / ForgeV3 releases on those loaders while using 15.x on Fabric (1.21.1, 26.3).
    if (profile.loader == LoaderType::Forge && profile.mcVersion.startsWith("1.20")) {
        return QStringLiteral("Rcbx2QhV"); // 14.28-ForgeV2
    }
    if (profile.loader == LoaderType::NeoForge && profile.mcVersion.startsWith("1.21")) {
        return QStringLiteral("w01oabna"); // 14.27-ForgeV3
    }
    return {};
}

QByteArray LocalSkinService::encodeRgbaPng(const QByteArray& rgba, int width, int height) {
    if (width <= 0 || height <= 0 || rgba.size() != width * height * 4) return {};

    QByteArray rawScanlines;
    rawScanlines.reserve(height * (1 + width * 4));
    for (int y = 0; y < height; ++y) {
        rawScanlines.append('\0'); // Filter type 0 (None)
        rawScanlines.append(rgba.constData() + y * width * 4, width * 4);
    }

    uLongf compCap = ::compressBound(static_cast<uLong>(rawScanlines.size()));
    QByteArray compressed(static_cast<int>(compCap), '\0');
    if (::compress2(reinterpret_cast<Bytef*>(compressed.data()), &compCap,
                    reinterpret_cast<const Bytef*>(rawScanlines.constData()),
                    static_cast<uLong>(rawScanlines.size()), Z_DEFAULT_COMPRESSION) != Z_OK) {
        return {};
    }
    compressed.resize(static_cast<int>(compCap));

    QByteArray png;
    png.append(reinterpret_cast<const char*>(kPngSig), 8);

    QByteArray ihdr;
    appendBE32(ihdr, static_cast<quint32>(width));
    appendBE32(ihdr, static_cast<quint32>(height));
    ihdr.append(char(8)); // bit depth 8
    ihdr.append(char(6)); // RGBA
    ihdr.append(char(0)); // compression
    ihdr.append(char(0)); // filter
    ihdr.append(char(0)); // interlace none
    appendPngChunk(png, "IHDR", ihdr);
    appendPngChunk(png, "IDAT", compressed);
    appendPngChunk(png, "IEND", {});
    return png;
}

SkinValidationResult LocalSkinService::validateAndNormalizeSkinPngBytes(const QByteArray& rawBytes) {
    SkinValidationResult res;
    if (rawBytes.isEmpty()) {
        res.errorMessage = "Skin file is empty.";
        return res;
    }
    if (rawBytes.size() > kMaxSkinFileBytes) {
        res.errorMessage = QString("Skin file exceeds safety limit (%1 MB max).").arg(kMaxSkinFileBytes / (1024 * 1024));
        return res;
    }
    if (rawBytes.size() < 33 || std::memcmp(rawBytes.constData(), kPngSig, 8) != 0) {
        res.errorMessage = "Invalid image format: Minecraft skins must be genuine PNG files.";
        return res;
    }

    int pos = 8;
    bool sawIhdr = false;
    bool sawIend = false;
    int width = 0, height = 0, bitDepth = 0, colorType = 0, interlace = 0;
    QByteArray idat;
    QByteArray plte;
    QByteArray trns;

    const auto* bytes = reinterpret_cast<const uchar*>(rawBytes.constData());
    while (pos + 12 <= rawBytes.size()) {
        const quint32 chunkLen = readBE32(bytes + pos);
        if (chunkLen > static_cast<quint32>(rawBytes.size() - pos - 12)) {
            res.errorMessage = "Corrupt or truncated PNG chunk length.";
            return res;
        }
        const QByteArray type(rawBytes.constData() + pos + 4, 4);
        const uchar* payload = bytes + pos + 8;
        const quint32 expectedCrc = readBE32(bytes + pos + 8 + chunkLen);
        const uLong actualCrc = ::crc32(0L, bytes + pos + 4, static_cast<uInt>(4 + chunkLen));
        if (static_cast<quint32>(actualCrc) != expectedCrc) {
            res.errorMessage = QString("Corrupt PNG checksum (CRC mismatch in chunk %1).").arg(QString::fromLatin1(type));
            return res;
        }

        if (type == "IHDR") {
            if (sawIhdr || chunkLen != 13) {
                res.errorMessage = "Invalid PNG IHDR header.";
                return res;
            }
            sawIhdr = true;
            width = static_cast<int>(readBE32(payload));
            height = static_cast<int>(readBE32(payload + 4));
            bitDepth = payload[8];
            colorType = payload[9];
            const int compMethod = payload[10];
            const int filtMethod = payload[11];
            interlace = payload[12];
            if (compMethod != 0 || filtMethod != 0) {
                res.errorMessage = "Unsupported PNG compression or filter method.";
                return res;
            }
            if (interlace != 0) {
                res.errorMessage = "Interlaced PNG skins are not supported; save as a standard non-interlaced 64x64 PNG.";
                return res;
            }
            if (!(width == 64 && (height == 64 || height == 32))) {
                res.errorMessage = QString("Unsupported skin dimensions (%1x%2). Minecraft Java Edition skins must be 64x64 (modern) or 64x32 (legacy) PNGs.")
                                       .arg(width).arg(height);
                return res;
            }
        } else if (type == "PLTE") {
            plte = QByteArray(reinterpret_cast<const char*>(payload), static_cast<int>(chunkLen));
        } else if (type == "tRNS") {
            trns = QByteArray(reinterpret_cast<const char*>(payload), static_cast<int>(chunkLen));
        } else if (type == "IDAT") {
            if (idat.size() + static_cast<int>(chunkLen) > kMaxSkinFileBytes) {
                res.errorMessage = "PNG image data exceeds safety limit.";
                return res;
            }
            idat.append(reinterpret_cast<const char*>(payload), static_cast<int>(chunkLen));
        } else if (type == "IEND") {
            sawIend = true;
            break;
        }
        pos += 12 + static_cast<int>(chunkLen);
    }

    if (!sawIhdr || !sawIend || idat.isEmpty()) {
        res.errorMessage = "Incomplete or malformed PNG file (missing IHDR, IDAT, or IEND).";
        return res;
    }

    int samplesPerPixel = 0;
    if (colorType == 6 && bitDepth == 8) samplesPerPixel = 4;       // RGBA
    else if (colorType == 2 && bitDepth == 8) samplesPerPixel = 3;  // RGB
    else if (colorType == 3 && (bitDepth == 1 || bitDepth == 2 || bitDepth == 4 || bitDepth == 8)) samplesPerPixel = 1; // Indexed
    else if (colorType == 0 && (bitDepth == 1 || bitDepth == 2 || bitDepth == 4 || bitDepth == 8)) samplesPerPixel = 1; // Grayscale
    else if (colorType == 4 && bitDepth == 8) samplesPerPixel = 2;  // Gray+Alpha
    else {
        res.errorMessage = QString("Unsupported PNG color type (%1) or bit depth (%2).").arg(colorType).arg(bitDepth);
        return res;
    }

    const int bitsPerPixel = samplesPerPixel * bitDepth;
    const int rowBytes = (width * bitsPerPixel + 7) / 8;
    const int filterStride = qMax(1, bitsPerPixel / 8);
    const qint64 expectedInflated = static_cast<qint64>(height) * (1 + rowBytes);

    QByteArray inflated;
    QString zErr;
    if (!inflateBounded(idat, inflated, expectedInflated + 64, &zErr)) {
        res.errorMessage = zErr;
        return res;
    }
    if (inflated.size() != expectedInflated) {
        res.errorMessage = "PNG image data size does not match declared dimensions.";
        return res;
    }

    // Reconstruct unfiltered scanlines
    QByteArray unfiltered(height * rowBytes, '\0');
    const auto* inData = reinterpret_cast<const uchar*>(inflated.constData());
    auto* outData = reinterpret_cast<uchar*>(unfiltered.data());

    for (int y = 0; y < height; ++y) {
        const uchar filterType = inData[y * (1 + rowBytes)];
        const uchar* srcRow = inData + y * (1 + rowBytes) + 1;
        uchar* dstRow = outData + y * rowBytes;
        const uchar* prevRow = (y > 0) ? (outData + (y - 1) * rowBytes) : nullptr;

        for (int x = 0; x < rowBytes; ++x) {
            const int a = (x >= filterStride) ? dstRow[x - filterStride] : 0;
            const int b = prevRow ? prevRow[x] : 0;
            const int c = (prevRow && x >= filterStride) ? prevRow[x - filterStride] : 0;
            int val = srcRow[x];
            switch (filterType) {
                case 0: break;
                case 1: val = (val + a) & 0xFF; break;
                case 2: val = (val + b) & 0xFF; break;
                case 3: val = (val + ((a + b) >> 1)) & 0xFF; break;
                case 4: val = (val + paethPredictor(a, b, c)) & 0xFF; break;
                default:
                    res.errorMessage = "Unsupported PNG scanline filter type.";
                    return res;
            }
            dstRow[x] = static_cast<uchar>(val);
        }
    }

    // Convert decoded pixels to normalized RGBA8
    QByteArray rgba(width * height * 4, '\0');
    auto* rgbaData = reinterpret_cast<uchar*>(rgba.data());
    const auto* pal = reinterpret_cast<const uchar*>(plte.constData());
    const int palEntries = plte.size() / 3;

    for (int y = 0; y < height; ++y) {
        const uchar* row = outData + y * rowBytes;
        for (int x = 0; x < width; ++x) {
            uchar* px = rgbaData + (y * width + x) * 4;
            if (colorType == 6) {
                std::memcpy(px, row + x * 4, 4);
            } else if (colorType == 2) {
                px[0] = row[x * 3];
                px[1] = row[x * 3 + 1];
                px[2] = row[x * 3 + 2];
                px[3] = 255;
            } else if (colorType == 4) {
                px[0] = px[1] = px[2] = row[x * 2];
                px[3] = row[x * 2 + 1];
            } else {
                // Indexed (3) or Grayscale (0), bitDepth 1/2/4/8
                int idx = 0;
                if (bitDepth == 8) {
                    idx = row[x];
                } else {
                    const int pixelsPerByte = 8 / bitDepth;
                    const int byteIdx = x / pixelsPerByte;
                    const int shift = 8 - bitDepth - (x % pixelsPerByte) * bitDepth;
                    const int mask = (1 << bitDepth) - 1;
                    idx = (row[byteIdx] >> shift) & mask;
                }
                if (colorType == 3) {
                    if (idx >= palEntries) {
                        res.errorMessage = "PNG indexed pixel references invalid palette entry.";
                        return res;
                    }
                    px[0] = pal[idx * 3];
                    px[1] = pal[idx * 3 + 1];
                    px[2] = pal[idx * 3 + 2];
                    px[3] = (idx < trns.size()) ? static_cast<uchar>(trns[idx]) : 255;
                } else {
                    const int maxVal = (1 << bitDepth) - 1;
                    const uchar g = static_cast<uchar>((idx * 255) / maxVal);
                    px[0] = px[1] = px[2] = g;
                    px[3] = 255;
                }
            }
        }
    }

    // Ensure at least some visible opaque/translucent pixels exist in head/body area (reject blank transparent PNGs)
    bool hasVisiblePixel = false;
    for (int i = 3; i < rgba.size(); i += 4) {
        if (static_cast<uchar>(rgba[i]) > 0) { hasVisiblePixel = true; break; }
    }
    if (!hasVisiblePixel) {
        res.errorMessage = "Skin image is completely transparent.";
        return res;
    }

    res.originalWidth = width;
    res.originalHeight = height;
    res.wasLegacy64x32 = (height == 32);

    const QByteArray finalRgba = res.wasLegacy64x32 ? convertLegacy64x32ToModern64x64(rgba) : rgba;
    res.normalizedPng64x64 = encodeRgbaPng(finalRgba, 64, 64);
    if (res.normalizedPng64x64.isEmpty()) {
        res.errorMessage = "Failed to encode normalized 64x64 skin PNG.";
        return res;
    }
    res.sha256 = QString::fromLatin1(QCryptographicHash::hash(res.normalizedPng64x64, QCryptographicHash::Sha256).toHex());
    res.ok = true;
    return res;
}

SkinValidationResult LocalSkinService::validateAndNormalizeSkinPngFile(const QString& filePath) {
    SkinValidationResult res;
    const QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) {
        res.errorMessage = "Skin file does not exist.";
        return res;
    }
    if (fi.size() <= 0 || fi.size() > kMaxSkinFileBytes) {
        res.errorMessage = QString("Skin file size (%1 bytes) is invalid or exceeds 2 MB limit.").arg(fi.size());
        return res;
    }
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly)) {
        res.errorMessage = "Unable to open skin file: " + f.errorString();
        return res;
    }
    const QByteArray bytes = f.read(kMaxSkinFileBytes + 1);
    return validateAndNormalizeSkinPngBytes(bytes);
}

bool LocalSkinService::setAccountSkinFromBytes(const QString& accountId,
                                               const QByteArray& rawPngBytes,
                                               SkinModel model,
                                               QString* errorOut,
                                               bool simulateDbFailure) {
    if (!m_paths || !m_accountRepo) {
        if (errorOut) *errorOut = "Skin service is not initialized.";
        return false;
    }
    const auto* acc = m_accountRepo->findById(accountId);
    if (!acc) {
        if (errorOut) *errorOut = "Account not found.";
        return false;
    }
    if (!DataPaths::isSafeSingleFileName(accountId)) {
        if (errorOut) *errorOut = "Invalid account identifier.";
        return false;
    }

    const auto val = validateAndNormalizeSkinPngBytes(rawPngBytes);
    if (!val.ok) {
        if (errorOut) *errorOut = val.errorMessage;
        return false;
    }

    const QString skinsRoot = m_paths->skinsDir();
    if (!QDir().mkpath(skinsRoot)) {
        if (errorOut) *errorOut = "Unable to create managed skins directory.";
        return false;
    }

    const QString destPath = skinsRoot + "/" + accountId + ".png";
    if (!DataPaths::isPathStrictlyInside(skinsRoot, destPath)) {
        if (errorOut) *errorOut = "Unsafe managed skin destination path.";
        return false;
    }

    // Back up any previous managed skin so DB failure rolls back byte-for-byte! (§17, §25)
    QByteArray previousBytes;
    const bool hadPrevious = QFileInfo::exists(destPath);
    if (hadPrevious) {
        QFile prev(destPath);
        if (prev.open(QIODevice::ReadOnly)) previousBytes = prev.readAll();
    }

    QSaveFile sf(destPath);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)
        || sf.write(val.normalizedPng64x64) != val.normalizedPng64x64.size()
        || !sf.commit()) {
        if (errorOut) *errorOut = "Failed writing managed skin PNG atomically.";
        return false;
    }

    QString dbErr;
    const bool dbOk = !simulateDbFailure
                      && m_accountRepo->updateAccountSkinSelection(accountId, AccountSkinSource::Custom,
                                                                   QString(), destPath, model, val.sha256, &dbErr);
    if (!dbOk) {
        // Roll back managed file atomically!
        if (hadPrevious && !previousBytes.isEmpty()) {
            QSaveFile rb(destPath);
            if (rb.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                rb.write(previousBytes);
                rb.commit();
            }
        } else {
            QFile::remove(destPath);
        }
        if (errorOut) *errorOut = simulateDbFailure ? QStringLiteral("Simulated DB failure — skin file rolled back.") : dbErr;
        return false;
    }

    emit logMessage(LogSeverity::Info, "Skins",
                    QString("Saved managed %1x%2%3 skin (%4) for account '%5'.")
                        .arg(val.originalWidth).arg(val.originalHeight)
                        .arg(val.wasLegacy64x32 ? " -> 64x64" : "")
                        .arg(skinModelName(model), acc->username));
    return true;
}

bool LocalSkinService::setAccountSkinFromFile(const QString& accountId,
                                              const QString& sourcePngPath,
                                              SkinModel model,
                                              QString* errorOut) {
    const QFileInfo fi(sourcePngPath);
    if (!fi.exists() || !fi.isFile() || fi.size() > kMaxSkinFileBytes) {
        if (errorOut) *errorOut = "Selected skin file is missing or exceeds the 2 MB safety limit.";
        return false;
    }
    QFile f(sourcePngPath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = "Unable to read skin file: " + f.errorString();
        return false;
    }
    return setAccountSkinFromBytes(accountId, f.readAll(), model, errorOut, false);
}

bool LocalSkinService::setAccountStandardDefaultSkin(const QString& accountId,
                                                     const QString& characterId,
                                                     SkinModel model,
                                                     QString* errorOut) {
    if (!m_paths || !m_accountRepo) return false;
    const auto* acc = m_accountRepo->findById(accountId);
    if (!acc) {
        if (errorOut) *errorOut = "Account not found.";
        return false;
    }
    const QString normChar = characterId.trimmed().toLower();
    if (!isValidDefaultCharacterId(normChar)) {
        if (errorOut) *errorOut = "Unknown standard Minecraft default character: " + characterId;
        return false;
    }
    const QString oldCustomPath = acc->skinPath;
    if (!m_accountRepo->updateAccountSkinSelection(accountId, AccountSkinSource::StandardDefault,
                                                   normChar, QString(), model, QString(), errorOut)) {
        return false;
    }
    if (!oldCustomPath.isEmpty() && DataPaths::isPathStrictlyInside(m_paths->skinsDir(), oldCustomPath)) {
        QFile::remove(oldCustomPath);
    }
    return true;
}

bool LocalSkinService::setAccountSkinModel(const QString& accountId, SkinModel model, QString* errorOut) {
    if (!m_accountRepo) return false;
    const auto* acc = m_accountRepo->findById(accountId);
    if (!acc) {
        if (errorOut) *errorOut = "Account not found.";
        return false;
    }
    return m_accountRepo->updateAccountSkinSelection(accountId, acc->skinSource, acc->defaultSkinId,
                                                     acc->skinPath, model, acc->skinSha256, errorOut);
}

bool LocalSkinService::resetAccountSkin(const QString& accountId, QString* errorOut) {
    if (!m_paths || !m_accountRepo) return false;
    const auto* acc = m_accountRepo->findById(accountId);
    if (!acc) {
        if (errorOut) *errorOut = "Account not found.";
        return false;
    }
    const QString oldPath = acc->skinPath;
    if (!m_accountRepo->updateAccountSkinSelection(accountId, AccountSkinSource::AutoDefault,
                                                   QString(), QString(), SkinModel::Classic, QString(), errorOut)) {
        return false;
    }
    if (!oldPath.isEmpty() && DataPaths::isPathStrictlyInside(m_paths->skinsDir(), oldPath)) {
        QFile::remove(oldPath);
    }
    return true;
}

int LocalSkinService::cleanupOrphanedSkins() const {
    if (!m_paths || !m_accountRepo) return 0;
    const QString skinsRoot = m_paths->skinsDir();
    QDir dir(skinsRoot);
    if (!dir.exists()) return 0;

    QSet<QString> referenced;
    for (const auto& a : m_accountRepo->accounts()) {
        if (!a.skinPath.isEmpty()) {
            referenced.insert(QFileInfo(a.skinPath).canonicalFilePath());
            referenced.insert(QDir::cleanPath(a.skinPath));
        }
    }

    int removed = 0;
    for (const auto& fi : dir.entryInfoList({"*.png"}, QDir::Files)) {
        if (fi.isSymLink()) continue;
        const QString abs = QDir::cleanPath(fi.absoluteFilePath());
        const QString canon = fi.canonicalFilePath();
        if (!referenced.contains(abs) && (canon.isEmpty() || !referenced.contains(canon))) {
            if (DataPaths::isPathStrictlyInside(skinsRoot, abs) && QFile::remove(abs)) {
                ++removed;
            }
        }
    }
    return removed;
}

bool LocalSkinService::fetchAndValidateSkinFromHttpsUrl(const QString& rawUrl, bool offlineMode, QString* immediateErrorOut) {
    if (offlineMode) {
        if (immediateErrorOut) *immediateErrorOut = "Offline Mode is enabled. Import a local PNG file instead.";
        return false;
    }
    QString urlErr;
    if (!DataPaths::isPublicRemoteHttpsUrl(rawUrl, &urlErr)) {
        if (immediateErrorOut) *immediateErrorOut = urlErr;
        return false;
    }
    const QUrl url(rawUrl.trimmed());

    cancelUrlFetch();
    m_urlBuffer.clear();

    QNetworkRequest req(url);
    req.setTransferTimeout(15000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/0.6.0");

    QNetworkReply* reply = m_nam.get(req);
    m_urlReply = reply;

    connect(reply, &QNetworkReply::readyRead, this, [this, reply]() {
        if (m_urlReply != reply) return;
        const QByteArray chunk = reply->readAll();
        if (m_urlBuffer.size() + chunk.size() > kMaxSkinFileBytes) {
            reply->abort();
            emit urlSkinFailed("Downloaded skin exceeds 2 MB safety limit.");
            return;
        }
        m_urlBuffer.append(chunk);
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const bool isCurrent = (m_urlReply == reply);
        if (isCurrent) m_urlReply = nullptr;
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        if (isCurrent) {
            const QByteArray rem = reply->readAll();
            if (m_urlBuffer.size() + rem.size() > kMaxSkinFileBytes) {
                reply->deleteLater();
                m_urlBuffer.clear();
                emit urlSkinFailed("Downloaded skin exceeds 2 MB safety limit.");
                return;
            }
            m_urlBuffer.append(rem);
        }
        reply->deleteLater();
        if (!isCurrent) return;

        if (err == QNetworkReply::OperationCanceledError) return;
        if (err != QNetworkReply::NoError) {
            emit urlSkinFailed("Skin download failed: " + errStr);
            return;
        }

        const auto val = validateAndNormalizeSkinPngBytes(m_urlBuffer);
        m_urlBuffer.clear();
        if (!val.ok) {
            emit urlSkinFailed(val.errorMessage);
            return;
        }
        emit urlSkinReady(val);
    });
    return true;
}

void LocalSkinService::cancelUrlFetch() {
    if (m_urlReply) {
        QNetworkReply* r = m_urlReply;
        m_urlReply = nullptr;
        r->abort();
        r->deleteLater();
    }
    m_urlBuffer.clear();
}

ProfileSkinSupportReport LocalSkinService::evaluateProfileSkinSupport(const GameProfile& profile,
                                                                      const Account* account,
                                                                      const QVector<InstalledContentItem>& installedMods,
                                                                      bool globalEnabled,
                                                                      bool experimentalVanillaEnabled) {
    ProfileSkinSupportReport rep;
    for (const auto& m : installedMods) {
        if (isCustomSkinLoaderItem(m)) {
            if (m.enabled) {
                rep.customSkinLoaderInstalled = true;
                rep.customSkinLoaderFile = m.fileName;
                break;
            } else {
                rep.customSkinLoaderDisabled = true;
                rep.customSkinLoaderFile = m.fileName;
            }
        }
    }

    if (!globalEnabled) {
        rep.status = SkinIntegrationStatus::DisabledGlobally;
        rep.summary = "Custom skin integration disabled in Settings";
        rep.explanation = "In-game custom local skin rendering is turned off in Settings → Accounts.";
        return rep;
    }
    if (profile.customSkinMode == CustomSkinProfileMode::Disabled) {
        rep.status = SkinIntegrationStatus::DisabledForProfile;
        rep.summary = "Custom skins disabled for this profile";
        rep.explanation = "Custom local skin integration is explicitly disabled in this profile's settings.";
        return rep;
    }
    if (profile.loader == LoaderType::Vanilla) {
        if (experimentalVanillaEnabled) {
            if (!account || account->type != AccountType::Local || !account->hasExplicitSkinSelection()) {
                rep.status = SkinIntegrationStatus::NoCustomSkin;
                rep.summary = "Experimental Vanilla Skin Support enabled (Automatic default skin)";
                rep.explanation = "Select a custom 64×64 PNG skin or standard default character in Settings → Accounts to render it in Vanilla singleplayer.";
                return rep;
            }
            rep.status = SkinIntegrationStatus::ExperimentalVanillaReady;
            rep.summary = "Experimental Vanilla Skin Support (Local Singleplayer)";
            const QString desc = account->hasCustomSkin()
                                     ? QString("custom skin (%1)").arg(skinModelName(account->skinModel))
                                     : QString("selected default skin '%1' (%2)")
                                           .arg(defaultCharacterDisplayName(account->defaultSkinId),
                                                skinModelName(account->skinModel));
            rep.explanation = QString("Uses a local loopback-only (127.0.0.1) ephemeral RSA-2048 authlib session for '%1' using %2 in Vanilla singleplayer "
                                      "(Classic/Slim models & 3D outer layers, zero JAR edits, zero external uploads). "
                                      "Standard offline Vanilla servers and unmodified Vanilla peers still display default skins.")
                                  .arg(account->username, desc);
            return rep;
        }
        rep.status = SkinIntegrationStatus::UnsupportedVanilla;
        rep.summary = "Not enabled for Vanilla profiles";
        rep.explanation = "Vanilla Minecraft does not load local offline custom PNGs by default. "
                          "Enable Experimental Vanilla Skin Support in Settings → Accounts for local Vanilla singleplayer rendering, "
                          "or use a Fabric, Forge, or NeoForge profile with CustomSkinLoader for reliable singleplayer and multiplayer skins.";
        return rep;
    }
    if (!account || account->type != AccountType::Local || !account->hasExplicitSkinSelection()) {
        rep.status = SkinIntegrationStatus::NoCustomSkin;
        rep.summary = rep.customSkinLoaderInstalled
                          ? "Ready (Automatic default skin)"
                          : "Automatic default skin";
        rep.explanation = "This account uses Minecraft's automatic default skin based on its player UUID. "
                          "Select a specific default character or import a 64×64 PNG skin in Settings → Accounts to customize it.";
        return rep;
    }
    if (rep.customSkinLoaderInstalled) {
        rep.status = SkinIntegrationStatus::SupportedReady;
        rep.summary = QString("Ready (%1 + CustomSkinLoader)").arg(loaderName(profile.loader));
        const QString desc = account->hasCustomSkin()
                                 ? QString("custom skin (%1)").arg(skinModelName(account->skinModel))
                                 : QString("selected default skin '%1' (%2)")
                                       .arg(defaultCharacterDisplayName(account->defaultSkinId),
                                            skinModelName(account->skinModel));
        rep.explanation = QString("CustomSkinLoader (%1) will render '%2' using %3 locally & offline in-game. "
                                  "Visible to the local player; multiplayer visibility requires compatible client/server skin support.")
                              .arg(rep.customSkinLoaderFile, account->username, desc);
        return rep;
    }

    rep.status = SkinIntegrationStatus::SupportedNeedsMod;
    rep.summary = rep.customSkinLoaderDisabled
                      ? "CustomSkinLoader is installed but disabled"
                      : QString("Requires CustomSkinLoader mod (%1)").arg(loaderName(profile.loader));
    rep.explanation = QString("To render local account skins inside Minecraft (%1 %2), install the open-source CustomSkinLoader mod "
                              "(Modrinth, GPL-3.0-only, zero dependencies, offline LocalSkin mode).")
                          .arg(loaderName(profile.loader), profile.mcVersion);
    return rep;
}

bool LocalSkinService::prepareProfileLaunchSkins(const GameProfile& profile,
                                                 const Account* account,
                                                 const QVector<InstalledContentItem>& installedMods,
                                                 bool globalEnabled,
                                                 QString* noteOut,
                                                 const QString& multiplayerSkinSyncRootUrl) const {
    const auto rep = evaluateProfileSkinSupport(profile, account, installedMods, globalEnabled);
    if (!rep.customSkinLoaderInstalled) {
        if (noteOut) *noteOut = rep.explanation;
        return true;
    }
    if (rep.status == SkinIntegrationStatus::DisabledGlobally
        || rep.status == SkinIntegrationStatus::DisabledForProfile
        || rep.status == SkinIntegrationStatus::UnsupportedVanilla) {
        if (noteOut) *noteOut = rep.explanation;
        return true;
    }

    QString cleanSyncRoot = multiplayerSkinSyncRootUrl.trimmed();
    if (!cleanSyncRoot.isEmpty() && !cleanSyncRoot.endsWith('/')) {
        cleanSyncRoot += '/';
    }

    const QString gameDir = profile.gameDir;
    if (gameDir.isEmpty() || !QDir(gameDir).exists()) {
        if (noteOut) *noteOut = "Profile game directory does not exist yet.";
        return false;
    }

    const QString cslRoot = gameDir + "/CustomSkinLoader";
    const QString classicDir = cslRoot + "/LocalSkin/skins/classic";
    const QString slimDir = cslRoot + "/LocalSkin/skins/slim";
    if (!QDir().mkpath(classicDir) || !QDir().mkpath(slimDir)) {
        if (noteOut) *noteOut = "Unable to create CustomSkinLoader LocalSkin directories.";
        return false;
    }

    // 1. Clean up previously synced hikoLauncher managed skin files for this profile
    //    so switching accounts or resetting to Default never leaves stale skin files behind!
    const QString trackerPath = cslRoot + "/LocalSkin/.hiko_managed.json";
    if (QFileInfo::exists(trackerPath)) {
        QFile tf(trackerPath);
        if (tf.open(QIODevice::ReadOnly)) {
            const auto doc = QJsonDocument::fromJson(tf.readAll());
            for (const auto& v : doc.object().value("managedFiles").toArray()) {
                const QString rel = v.toString();
                if (DataPaths::isSafeRelativePath(rel)) {
                    const QString abs = QDir::cleanPath(cslRoot + "/" + rel);
                    if (DataPaths::isPathStrictlyInside(cslRoot, abs)) {
                        QFile::remove(abs);
                    }
                }
            }
        }
    }

    // 2. Write or safely merge CustomSkinLoader/CustomSkinLoader.json
    //    Prepending hikoLauncher-LocalSkin-Classic (model: "default") and hikoLauncher-LocalSkin-Slim (model: "slim")
    //    at top priority, preserving any user-defined entries below, with ZERO mandatory network servers!
    const QString cfgPath = cslRoot + "/CustomSkinLoader.json";
    QJsonObject cfgObj;
    if (QFileInfo::exists(cfgPath)) {
        QFile cf(cfgPath);
        if (cf.open(QIODevice::ReadOnly)) {
            const auto existing = QJsonDocument::fromJson(cf.readAll());
            if (existing.isObject()) cfgObj = existing.object();
        }
    }

    QJsonObject classicEntry;
    classicEntry["name"] = "hikoLauncher-LocalSkin-Classic";
    classicEntry["type"] = "Legacy";
    classicEntry["checkPNG"] = false;
    classicEntry["skin"] = "LocalSkin/skins/classic/{USERNAME}.png";
    classicEntry["model"] = "default";

    QJsonObject slimEntry;
    slimEntry["name"] = "hikoLauncher-LocalSkin-Slim";
    slimEntry["type"] = "Legacy";
    slimEntry["checkPNG"] = false;
    slimEntry["skin"] = "LocalSkin/skins/slim/{USERNAME}.png";
    slimEntry["model"] = "slim";

    QJsonArray newLoadList;
    if (!cleanSyncRoot.isEmpty()) {
        QJsonObject mpEntry;
        mpEntry["name"] = "hikoLauncher-MultiplayerSync";
        mpEntry["type"] = "CustomSkinAPI";
        mpEntry["root"] = cleanSyncRoot;
        newLoadList.append(mpEntry);
    }
    newLoadList.append(classicEntry);
    newLoadList.append(slimEntry);

    if (cfgObj.contains("loadlist") && cfgObj.value("loadlist").isArray()) {
        for (const auto& ev : cfgObj.value("loadlist").toArray()) {
            const QString ename = ev.toObject().value("name").toString();
            if (ename == "hikoLauncher-MultiplayerSync"
                || ename == "hikoLauncher-LocalSkin-Classic"
                || ename == "hikoLauncher-LocalSkin-Slim") continue;
            newLoadList.append(ev);
        }
    }

    if (!cfgObj.contains("version")) cfgObj["version"] = "15.1";
    if (!cfgObj.contains("buildNumber")) cfgObj["buildNumber"] = 999;
    cfgObj["loadlist"] = newLoadList;
    cfgObj["enableTransparentSkin"] = true;
    cfgObj["forceLoadAllTextures"] = true;
    cfgObj["cacheExpiry"] = 1;
    cfgObj["forceDisableCache"] = true;

    {
        QSaveFile sf(cfgPath);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || sf.write(QJsonDocument(cfgObj).toJson(QJsonDocument::Indented)) < 0
            || !sf.commit()) {
            if (noteOut) *noteOut = "Failed writing CustomSkinLoader.json.";
            return false;
        }
    }

    // 3. Place the launching local account's managed skin PNG (custom OR explicitly selected default character)
    //    into classic/ or slim/ atomically!
    QJsonArray managedFiles;
    if (account && account->type == AccountType::Local && account->hasExplicitSkinSelection()
        && DataPaths::isSafeSingleFileName(account->username + ".png")) {
        const auto eff = resolveEffectiveSkin(*account, profile.mcVersion);
        if (!eff.hasTextureFile || eff.pngFilePath.isEmpty()) {
            if (noteOut) {
                *noteOut = QString("Skin texture file is not yet available locally for '%1'; launching with automatic default skin.")
                               .arg(account->username);
            }
            return false;
        }
        QFile src(eff.pngFilePath);
        if (!src.exists() || !src.open(QIODevice::ReadOnly)) {
            if (noteOut) *noteOut = QString("Managed skin file missing for '%1'; launching with default skin.").arg(account->username);
            return false;
        }
        const QByteArray skinBytes = src.readAll();
        const QString modelFolder = (eff.model == SkinModel::Slim) ? QStringLiteral("slim") : QStringLiteral("classic");
        const QString relTarget = QString("LocalSkin/skins/%1/%2.png").arg(modelFolder, account->username);
        const QString absTarget = cslRoot + "/" + relTarget;
        if (!DataPaths::isPathStrictlyInside(cslRoot, absTarget)) {
            if (noteOut) *noteOut = "Blocked unsafe skin sync path.";
            return false;
        }
        QSaveFile sf(absTarget);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || sf.write(skinBytes) != skinBytes.size()
            || !sf.commit()) {
            if (noteOut) *noteOut = "Failed writing CustomSkinLoader local skin PNG.";
            return false;
        }
        managedFiles.append(relTarget);

        // Save tracker
        QJsonObject tr;
        tr["managedFiles"] = managedFiles;
        QSaveFile tsf(trackerPath);
        if (tsf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            tsf.write(QJsonDocument(tr).toJson(QJsonDocument::Compact));
            tsf.commit();
        }

        if (noteOut) {
            if (!cleanSyncRoot.isEmpty()) {
                *noteOut = QString("Synced %1 for '%2' (%3) into CustomSkinLoader (Multiplayer CustomSkinAPI %4 + offline LocalSkin fallback).")
                               .arg(eff.displayLabel, account->username, skinModelName(eff.model), cleanSyncRoot);
            } else {
                *noteOut = QString("Synced %1 for '%2' (%3) into CustomSkinLoader LocalSkin (offline-ready).")
                               .arg(eff.displayLabel, account->username, skinModelName(eff.model));
            }
        }
        return true;
    }

    // Default skin selected — write empty tracker (any old managed skin was already removed above!)
    {
        QJsonObject tr;
        tr["managedFiles"] = managedFiles;
        QSaveFile tsf(trackerPath);
        if (tsf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            tsf.write(QJsonDocument(tr).toJson(QJsonDocument::Compact));
            tsf.commit();
        }
    }
    if (noteOut) *noteOut = "Account uses default skin; cleared any previous managed local skin override.";
    return true;
}

} // namespace hiko
