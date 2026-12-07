#include "LauncherUpdateService.h"
#include "ContentArchiveReader.h"
#include "ServerSupervisorProtocol.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStorageInfo>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>

namespace hiko {

namespace {

QString sha256File(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    char buf[65536];
    while (!f.atEnd()) {
        const qint64 n = f.read(buf, sizeof(buf));
        if (n > 0) h.addData(QByteArrayView(buf, static_cast<qsizetype>(n)));
    }
    return QString::fromLatin1(h.result().toHex());
}

QString normalizedHostArch() {
    const QString a = QSysInfo::currentCpuArchitecture().toLower();
    if (a == "x86_64" || a == "amd64") return QStringLiteral("x86_64");
    if (a == "arm64" || a == "aarch64") return QStringLiteral("aarch64");
    return a;
}

bool atomicReplaceExecutable(const QString& srcFile, const QString& dstFile, QString* errorOut) {
    if (!QFileInfo::exists(srcFile)) {
        if (errorOut) *errorOut = "Staged executable missing: " + srcFile;
        return false;
    }
    const QString tmpDst = dstFile + ".hiko-new";
    QFile::remove(tmpDst);
    if (!QFile::copy(srcFile, tmpDst)) {
        if (errorOut) *errorOut = "Failed staging new binary beside target: " + dstFile;
        return false;
    }
    QFile::setPermissions(tmpDst,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                              | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                              | QFileDevice::ReadOther | QFileDevice::ExeOther);
    // On Linux, POSIX rename() atomically replaces an executable path even while the old inode is mapped!
    if (::rename(QFile::encodeName(tmpDst).constData(), QFile::encodeName(dstFile).constData()) != 0) {
        QFile::remove(tmpDst);
        if (errorOut) *errorOut = "Atomic rename failed replacing " + dstFile;
        return false;
    }
    return true;
}

} // namespace

LauncherUpdateService::LauncherUpdateService(const DataPaths* paths,
                                             BackupService* backups,
                                             ServerProcessManager* serverProcMgr,
                                             const GlobalSettings* settings,
                                             QObject* parent)
    : QObject(parent),
      m_paths(paths),
      m_backups(backups),
      m_serverProcMgr(serverProcMgr),
      m_settings(settings) {}

QString LauncherUpdateService::currentLauncherVersion() {
    const QString appVer = QCoreApplication::applicationVersion().trimmed();
    return appVer.isEmpty() ? QStringLiteral("0.5.0") : appVer;
}

LauncherInstallMode LauncherUpdateService::detectInstallationMode(const QString& executablePath) {
    if (QFileInfo::exists("/.flatpak-info") || !qEnvironmentVariable("FLATPAK_ID").isEmpty()) {
        return LauncherInstallMode::Flatpak;
    }
    if (!qEnvironmentVariable("APPIMAGE").isEmpty()) {
        return LauncherInstallMode::AppImage;
    }
    const QString exe = executablePath.trimmed().isEmpty()
                            ? QCoreApplication::applicationFilePath()
                            : QDir::cleanPath(executablePath);
    if (exe.startsWith("/usr/") || exe.startsWith("/opt/")) {
        return LauncherInstallMode::SystemPackageManaged;
    }
    const QFileInfo dirInfo(QFileInfo(exe).absolutePath());
    if (!dirInfo.isWritable()) {
        return LauncherInstallMode::SystemPackageManaged;
    }
    return LauncherInstallMode::UserLocalPortable;
}

int LauncherUpdateService::compareSemVer(const QString& a, const QString& b) {
    auto parse = [](QString s) -> QVector<int> {
        s = s.trimmed();
        if (s.startsWith('v', Qt::CaseInsensitive)) s.remove(0, 1);
        const int dash = s.indexOf('-');
        const QString core = (dash >= 0) ? s.left(dash) : s;
        const QStringList p = core.split('.');
        return {p.size() > 0 ? p[0].toInt() : 0,
                p.size() > 1 ? p[1].toInt() : 0,
                p.size() > 2 ? p[2].toInt() : 0,
                dash >= 0 ? 0 : 1}; // Release > pre-release for equal major.minor.patch
    };
    const auto va = parse(a);
    const auto vb = parse(b);
    for (int i = 0; i < 4; ++i) {
        if (va[i] != vb[i]) return (va[i] < vb[i]) ? -1 : 1;
    }
    return 0;
}

EphemeralEd25519Keypair LauncherUpdateService::generateEphemeralTestEd25519Keypair() {
    EphemeralEd25519Keypair kp;
    EVP_PKEY_CTX* pctx = EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, nullptr);
    if (!pctx) return kp;
    EVP_PKEY* pkey = nullptr;
    if (EVP_PKEY_keygen_init(pctx) <= 0 || EVP_PKEY_keygen(pctx, &pkey) <= 0 || !pkey) {
        EVP_PKEY_CTX_free(pctx);
        return kp;
    }
    EVP_PKEY_CTX_free(pctx);

    BIO* pubBio = BIO_new(BIO_s_mem());
    BIO* privBio = BIO_new(BIO_s_mem());
    if (pubBio && privBio
        && PEM_write_bio_PUBKEY(pubBio, pkey) == 1
        && PEM_write_bio_PrivateKey(privBio, pkey, nullptr, nullptr, 0, nullptr, nullptr) == 1) {
        char* pubData = nullptr;
        const long pubLen = BIO_get_mem_data(pubBio, &pubData);
        char* privData = nullptr;
        const long privLen = BIO_get_mem_data(privBio, &privData);
        if (pubData && pubLen > 0 && privData && privLen > 0) {
            kp.publicKeyPem = QByteArray(pubData, static_cast<int>(pubLen));
            kp.privateKeyPem = QByteArray(privData, static_cast<int>(privLen));
            kp.ok = true;
        }
    }
    if (pubBio) BIO_free(pubBio);
    if (privBio) BIO_free(privBio);
    EVP_PKEY_free(pkey);
    return kp;
}

QByteArray LauncherUpdateService::signPayloadEd25519(const QByteArray& payload, const QByteArray& privateKeyPem) {
    BIO* bio = BIO_new_mem_buf(privateKeyPem.constData(), privateKeyPem.size());
    if (!bio) return {};
    EVP_PKEY* pkey = PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    if (!pkey) return {};

    EVP_MD_CTX* md = EVP_MD_CTX_new();
    QByteArray sig;
    if (md && EVP_DigestSignInit(md, nullptr, nullptr, nullptr, pkey) == 1) {
        size_t sigLen = 0;
        if (EVP_DigestSign(md, nullptr, &sigLen,
                           reinterpret_cast<const unsigned char*>(payload.constData()),
                           static_cast<size_t>(payload.size())) == 1 && sigLen > 0) {
            sig.resize(static_cast<int>(sigLen));
            if (EVP_DigestSign(md, reinterpret_cast<unsigned char*>(sig.data()), &sigLen,
                               reinterpret_cast<const unsigned char*>(payload.constData()),
                               static_cast<size_t>(payload.size())) != 1) {
                sig.clear();
            }
        }
    }
    if (md) EVP_MD_CTX_free(md);
    EVP_PKEY_free(pkey);
    return sig;
}

bool LauncherUpdateService::verifySignatureEd25519(const QByteArray& payload,
                                                   const QByteArray& signatureBytes,
                                                   const QByteArray& publicKeyPem,
                                                   QString* errorOut) {
    if (publicKeyPem.trimmed().isEmpty()) {
        if (errorOut) *errorOut = "No trusted Ed25519 release signing public key configured.";
        return false;
    }
    if (signatureBytes.size() != 64) {
        if (errorOut) *errorOut = "Invalid Ed25519 signature length (expected 64 bytes).";
        return false;
    }
    BIO* bio = BIO_new_mem_buf(publicKeyPem.constData(), publicKeyPem.size());
    if (!bio) {
        if (errorOut) *errorOut = "Failed allocating OpenSSL BIO for public key.";
        return false;
    }
    EVP_PKEY* pkey = PEM_read_bio_PUBKEY(bio, nullptr, nullptr, nullptr);
    BIO_free(bio);
    if (!pkey) {
        if (errorOut) *errorOut = "Invalid Ed25519 PEM public key.";
        return false;
    }

    EVP_MD_CTX* md = EVP_MD_CTX_new();
    bool ok = false;
    if (md && EVP_DigestVerifyInit(md, nullptr, nullptr, nullptr, pkey) == 1) {
        const int vr = EVP_DigestVerify(md,
                                        reinterpret_cast<const unsigned char*>(signatureBytes.constData()),
                                        static_cast<size_t>(signatureBytes.size()),
                                        reinterpret_cast<const unsigned char*>(payload.constData()),
                                        static_cast<size_t>(payload.size()));
        ok = (vr == 1);
    }
    if (md) EVP_MD_CTX_free(md);
    EVP_PKEY_free(pkey);
    if (!ok && errorOut) *errorOut = "Cryptographic Ed25519 signature verification failed (manifest untrusted or tampered).";
    return ok;
}

SignedUpdateManifest LauncherUpdateService::parseAndVerifyManifest(const QByteArray& rawEnvelopeJson,
                                                                   const QByteArray& trustedPublicKeyPem,
                                                                   const QString& currentVersion,
                                                                   const QString& expectedChannel,
                                                                   const QString& expectedOs,
                                                                   const QString& expectedArch,
                                                                   bool allowLocalFileUrlsForTesting) {
    SignedUpdateManifest out;
    if (trustedPublicKeyPem.trimmed().isEmpty()) {
        out.errorMessage = "Production release signing key is not configured yet.";
        return out;
    }
    QJsonParseError pe;
    const auto envDoc = QJsonDocument::fromJson(rawEnvelopeJson, &pe);
    if (pe.error != QJsonParseError::NoError || !envDoc.isObject()) {
        out.errorMessage = "Malformed update manifest JSON: " + pe.errorString();
        return out;
    }
    const QJsonObject env = envDoc.object();
    const QString sigB64 = env.value("signature").toString().trimmed();
    const QString payloadRawStr = env.value("payloadRaw").toString();
    if (sigB64.isEmpty() || payloadRawStr.isEmpty()) {
        out.errorMessage = "Update manifest is missing required cryptographic signature or signed payloadRaw.";
        return out;
    }
    const QByteArray payloadBytes = payloadRawStr.toUtf8();
    const QByteArray sigBytes = QByteArray::fromBase64(sigB64.toLatin1());
    QString sigErr;
    if (!verifySignatureEd25519(payloadBytes, sigBytes, trustedPublicKeyPem, &sigErr)) {
        out.errorMessage = sigErr;
        return out;
    }

    const auto pDoc = QJsonDocument::fromJson(payloadBytes, &pe);
    if (pe.error != QJsonParseError::NoError || !pDoc.isObject()) {
        out.errorMessage = "Signed payloadRaw is not valid JSON: " + pe.errorString();
        return out;
    }
    const QJsonObject p = pDoc.object();
    out.version = p.value("version").toString().trimmed();
    out.channel = p.value("channel").toString("Stable").trimmed();
    out.os = p.value("os").toString().trimmed().toLower();
    out.arch = p.value("arch").toString().trimmed().toLower();
    out.artifactUrl = p.value("artifactUrl").toString().trimmed();
    out.artifactSha256 = p.value("artifactSha256").toString().trimmed().toLower();
    out.artifactSizeBytes = p.value("artifactSizeBytes").toVariant().toLongLong();
    out.supervisorProtocolVersion = p.value("supervisorProtocolVersion").toInt(1);
    out.targetSchemaVersion = p.value("targetSchemaVersion").toInt(Database::kCurrentSchemaVersion);
    out.releaseNotes = p.value("releaseNotes").toString();
    out.publishedAt = p.value("publishedAt").toString();
    out.signatureBase64 = sigB64;
    out.canonicalPayload = payloadBytes;

    // 1. OS & Architecture validation (§20)
    const QString reqArch = expectedArch.trimmed().isEmpty() ? normalizedHostArch() : expectedArch.trimmed().toLower();
    if (out.os != expectedOs.toLower()) {
        out.errorMessage = QString("Rejected update for incompatible OS '%1' (expected '%2').").arg(out.os, expectedOs);
        return out;
    }
    if (out.arch != reqArch) {
        out.errorMessage = QString("Rejected update for incompatible architecture '%1' (expected '%2').").arg(out.arch, reqArch);
        return out;
    }

    // 2. Channel check
    if (!expectedChannel.isEmpty() && out.channel.compare(expectedChannel, Qt::CaseInsensitive) != 0) {
        out.errorMessage = QString("Manifest channel '%1' does not match configured channel '%2'.").arg(out.channel, expectedChannel);
        return out;
    }

    // 3. Strict artifact URL scheme & SHA-256 format check (§20)
    const QUrl u(out.artifactUrl);
    const bool okScheme = (u.scheme() == "https") || (allowLocalFileUrlsForTesting && u.scheme() == "file");
    if (!u.isValid() || !okScheme) {
        out.errorMessage = "Rejected artifact URL (HTTPS required): " + out.artifactUrl;
        return out;
    }
    static const QRegularExpression shaRx(QStringLiteral("^[0-9a-f]{64}$"));
    if (!shaRx.match(out.artifactSha256).hasMatch()) {
        out.errorMessage = "Manifest missing valid 64-char SHA-256 artifact digest.";
        return out;
    }

    // 4. Strict downgrade protection (§20, §22)
    if (out.version.isEmpty() || compareSemVer(out.version, currentVersion) < 0) {
        out.errorMessage = QString("Blocked unexpected downgrade from v%1 to v%2.").arg(currentVersion, out.version);
        return out;
    }

    out.valid = true;
    return out;
}

UpdateCheckResult LauncherUpdateService::checkSignedManifestBytes(const QByteArray& rawEnvelopeJson,
                                                                  bool allowLocalFileUrlsForTesting,
                                                                  const QString& executablePathOverride) const {
    UpdateCheckResult r;
    r.installMode = detectInstallationMode(executablePathOverride);
    const QByteArray pubKey = activeTrustedPublicKeyPem();
    if (pubKey.isEmpty()) {
        r.signingKeyUnconfigured = true;
        r.statusSummary = "Automatic release verification awaits maintainer signing key provisioning.";
        r.errorMessage = "Production Ed25519 release signing public key is not configured yet.";
        return r;
    }

    const QString curVer = currentLauncherVersion();
    const QString chan = m_settings ? m_settings->updates.channel : QStringLiteral("Stable");
    const auto man = parseAndVerifyManifest(rawEnvelopeJson, pubKey, curVer, chan,
                                            QStringLiteral("linux"), normalizedHostArch(),
                                            allowLocalFileUrlsForTesting);
    r.manifest = man;
    if (!man.valid) {
        r.errorMessage = man.errorMessage;
        r.statusSummary = "Update verification rejected: " + man.errorMessage;
        return r;
    }

    r.ok = true;
    r.signatureVerified = true;
    if (compareSemVer(man.version, curVer) <= 0) {
        r.updateAvailable = false;
        r.statusSummary = QString("hikoLauncher v%1 is up to date (%2 channel).").arg(curVer, chan);
        return r;
    }
    if (m_settings && !m_settings->updates.skippedVersion.isEmpty()
        && compareSemVer(man.version, m_settings->updates.skippedVersion) == 0) {
        r.updateAvailable = true;
        r.skippedByUser = true;
        r.statusSummary = QString("Update v%1 available (skipped by user preference).").arg(man.version);
        return r;
    }
    if (r.installMode == LauncherInstallMode::SystemPackageManaged || r.installMode == LauncherInstallMode::Flatpak) {
        r.updateAvailable = true;
        r.deferredPackageManager = true;
        r.statusSummary = QString("Update v%1 available — managed by %2 (update via your package manager).")
                              .arg(man.version, launcherInstallModeName(r.installMode));
        return r;
    }
    r.updateAvailable = true;
    r.statusSummary = QString("Verified update v%1 available (%2 channel).").arg(man.version, man.channel);
    return r;
}

UpdateCheckResult LauncherUpdateService::checkForUpdatesSync(const QString& manifestUrlOverride,
                                                             int timeoutMs,
                                                             bool allowLocalFileUrlsForTesting) const {
    UpdateCheckResult r;
    r.installMode = detectInstallationMode();
    if (activeTrustedPublicKeyPem().isEmpty()) {
        r.signingKeyUnconfigured = true;
        r.statusSummary = "Release signing key not yet provisioned (no unofficial/unsigned updates allowed).";
        r.errorMessage = "Production Ed25519 signing key is unconfigured.";
        return r;
    }
    const QString rawUrl = !manifestUrlOverride.trimmed().isEmpty()
                               ? manifestUrlOverride.trimmed()
                               : (m_settings ? m_settings->updates.customManifestUrl.trimmed() : QString());
    if (rawUrl.isEmpty()) {
        r.ok = true;
        r.statusSummary = QString("Current version v%1 — no signed manifest endpoint configured.").arg(currentLauncherVersion());
        return r;
    }
    const QUrl u(rawUrl);
    if (allowLocalFileUrlsForTesting && u.isLocalFile()) {
        QFile f(u.toLocalFile());
        if (!f.open(QIODevice::ReadOnly)) {
            r.errorMessage = "Failed reading local test manifest: " + u.toLocalFile();
            return r;
        }
        return checkSignedManifestBytes(f.readAll(), true);
    }
    if (u.scheme() != "https") {
        r.errorMessage = "Refused insecure non-HTTPS update manifest URL.";
        return r;
    }

    QNetworkAccessManager nam;
    QNetworkRequest req(u);
    req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/" + currentLauncherVersion());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply* reply = nam.get(req);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    bool timedOut = false;
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() { timedOut = true; reply->abort(); loop.quit(); });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(qBound(1000, timeoutMs, 30000));
    loop.exec();
    const QByteArray bytes = reply->readAll();
    const auto err = reply->error();
    const QString errStr = reply->errorString();
    reply->deleteLater();
    if (timedOut || err != QNetworkReply::NoError) {
        r.errorMessage = timedOut ? QStringLiteral("Update check timed out.") : ("Network error checking updates: " + errStr);
        return r;
    }
    return checkSignedManifestBytes(bytes, allowLocalFileUrlsForTesting);
}

UpdateApplyResult LauncherUpdateService::applyVerifiedUpdateSync(const SignedUpdateManifest& manifest,
                                                                 const QString& targetInstallDir,
                                                                 bool hasRunningGames,
                                                                 bool allowLocalFileUrlsForTesting,
                                                                 qint64 simulatedAvailableBytesOverride,
                                                                 bool simulatePostInstallHealthFailure) {
    UpdateApplyResult res;
    if (!manifest.valid) {
        res.errorMessage = "Refused applying unverified update manifest.";
        return res;
    }

    // 1. NEVER interrupt a running Minecraft client or running dedicated server (§18, §19, §22)!
    const int runningSrvs = m_serverProcMgr ? m_serverProcMgr->runningServerCount() : 0;
    if (hasRunningGames || runningSrvs > 0) {
        res.deferredRunningProcesses = true;
        res.errorMessage = QString("Update v%1 deferred: %2 active game(s) and %3 running dedicated server(s) must not be interrupted.")
                               .arg(manifest.version).arg(hasRunningGames ? 1 : 0).arg(runningSrvs);
        return res;
    }
    if (manifest.supervisorProtocolVersion != ServerSupervisorProtocol::kProtocolVersion) {
        res.errorMessage = QString("Update supervisor IPC protocol v%1 incompatible with current v%2 while supervisor is active.")
                               .arg(manifest.supervisorProtocolVersion)
                               .arg(ServerSupervisorProtocol::kProtocolVersion);
        return res;
    }

    const QString updatesRoot = m_paths ? (m_paths->rootDir() + "/updates") : (targetInstallDir + "/.hiko-updates");
    const QString stageDir = updatesRoot + "/staging/" + manifest.version;
    const QString rollbackDir = updatesRoot + "/rollback/" + currentLauncherVersion();
    const QString journalPath = updatesRoot + "/update-state.json";
    QDir(stageDir).removeRecursively();
    if (!QDir().mkpath(stageDir) || !QDir().mkpath(rollbackDir)) {
        res.errorMessage = "Unable to create update staging/rollback directories.";
        return res;
    }

    // 2. Check free disk space (§22)
    const qint64 availBytes = (simulatedAvailableBytesOverride >= 0)
                                  ? simulatedAvailableBytesOverride
                                  : QStorageInfo(updatesRoot).bytesAvailable();
    const qint64 requiredBytes = qMax<qint64>(manifest.artifactSizeBytes * 3, 1024 * 1024) + 32LL * 1024 * 1024;
    if (availBytes >= 0 && availBytes < requiredBytes) {
        res.errorMessage = QString("Insufficient storage for update v%1.").arg(manifest.version);
        return res;
    }

    // 3. Acquire artifact into staging
    const QString stagedZip = stageDir + "/update-bundle.zip";
    const QUrl artUrl(manifest.artifactUrl);
    if (allowLocalFileUrlsForTesting && artUrl.isLocalFile()) {
        if (!QFile::copy(artUrl.toLocalFile(), stagedZip)) {
            res.errorMessage = "Failed staging local update bundle.";
            return res;
        }
    } else if (artUrl.scheme() == "https") {
        QNetworkAccessManager nam;
        QNetworkRequest req(artUrl);
        req.setHeader(QNetworkRequest::UserAgentHeader, "hikoLauncher/" + currentLauncherVersion());
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply* reply = nam.get(req);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const QByteArray payload = reply->readAll();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();
        if (err != QNetworkReply::NoError || payload.isEmpty()) {
            res.errorMessage = "Failed downloading update bundle: " + errStr;
            return res;
        }
        QSaveFile sf(stagedZip);
        if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || sf.write(payload) != payload.size()
            || !sf.commit()) {
            res.errorMessage = "Failed saving staged update bundle.";
            return res;
        }
    } else {
        res.errorMessage = "Unsupported artifact URL scheme.";
        return res;
    }

    // 4. Verify SHA-256 against the cryptographically signed manifest BEFORE extraction (§20, §22)
    const QString actualSha = sha256File(stagedZip);
    if (actualSha != manifest.artifactSha256) {
        QDir(stageDir).removeRecursively();
        res.errorMessage = QString("Artifact SHA-256 checksum mismatch (expected %1, got %2).")
                               .arg(manifest.artifactSha256, actualSha);
        return res;
    }

    // 5. Extract safely and verify BOTH hikoLauncher & hikoServerSupervisor exist in bundle (§19)
    const QString extractedDir = stageDir + "/extracted";
    QString extErr;
    if (!ContentArchiveReader::extractZipSafely(stagedZip, extractedDir, QString(), 4096, 512LL * 1024 * 1024, &extErr)) {
        QDir(stageDir).removeRecursively();
        res.errorMessage = "Failed extracting update bundle safely: " + extErr;
        return res;
    }
    const QString newGui = extractedDir + "/hikoLauncher";
    const QString newSup = extractedDir + "/hikoServerSupervisor";
    if (!QFileInfo::exists(newGui) || !QFileInfo::exists(newSup)) {
        QDir(stageDir).removeRecursively();
        res.errorMessage = "Incomplete update bundle: BOTH hikoLauncher and hikoServerSupervisor must be present together.";
        return res;
    }

    // 6. Create pre-update SQLite database safety backup (§22) + back up current executables for rollback
    if (m_backups) {
        const auto dbBk = m_backups->createDatabaseBackupSync("pre_update_" + manifest.version);
        if (dbBk.ok) res.dbBackupArchivePath = dbBk.record.archivePath;
    }
    const QString dstGui = QDir(targetInstallDir).filePath("hikoLauncher");
    const QString dstSup = QDir(targetInstallDir).filePath("hikoServerSupervisor");
    const QString bakGui = QDir(rollbackDir).filePath("hikoLauncher");
    const QString bakSup = QDir(rollbackDir).filePath("hikoServerSupervisor");
    QFile::remove(bakGui);
    QFile::remove(bakSup);
    if (QFileInfo::exists(dstGui)) QFile::copy(dstGui, bakGui);
    if (QFileInfo::exists(dstSup)) QFile::copy(dstSup, bakSup);

    // Persist atomic update journal before swapping binaries
    {
        QJsonObject j;
        j["state"] = "applying";
        j["oldVersion"] = currentLauncherVersion();
        j["newVersion"] = manifest.version;
        j["targetInstallDir"] = targetInstallDir;
        j["rollbackDir"] = rollbackDir;
        j["dbBackupArchivePath"] = res.dbBackupArchivePath;
        j["timestamp"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        QSaveFile jf(journalPath);
        if (jf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            jf.write(QJsonDocument(j).toJson(QJsonDocument::Indented));
            jf.commit();
        }
    }

    // 7. Atomically replace BOTH binaries together (rollback automatically on any failure!)
    QString repErr;
    const bool okGui = atomicReplaceExecutable(newGui, dstGui, &repErr);
    const bool okSup = okGui && atomicReplaceExecutable(newSup, dstSup, &repErr);
    if (!okGui || !okSup || simulatePostInstallHealthFailure) {
        QString rbSummary, rbErr;
        rollbackUpdateFromJournal(&rbSummary, &rbErr);
        QDir(stageDir).removeRecursively();
        res.rolledBack = true;
        res.errorMessage = simulatePostInstallHealthFailure
                               ? "Post-update startup health check failed — automatically rolled back to previous version."
                               : ("Atomic replacement failed (rolled back): " + repErr);
        return res;
    }

    // Mark journal pending_health_check so the freshly started binary confirms startup health
    {
        QJsonObject j;
        j["state"] = "pending_health_check";
        j["oldVersion"] = currentLauncherVersion();
        j["newVersion"] = manifest.version;
        j["targetInstallDir"] = targetInstallDir;
        j["rollbackDir"] = rollbackDir;
        j["dbBackupArchivePath"] = res.dbBackupArchivePath;
        j["timestamp"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        QSaveFile jf(journalPath);
        if (jf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            jf.write(QJsonDocument(j).toJson(QJsonDocument::Indented));
            jf.commit();
        }
    }

    QDir(stageDir).removeRecursively();
    res.ok = true;
    res.readyForReexec = true;
    res.newExecutablePath = dstGui;
    res.rollbackDir = rollbackDir;
    res.summary = QString("Verified update v%1 atomically applied to %2 (hikoLauncher + hikoServerSupervisor).")
                      .arg(manifest.version, targetInstallDir);
    emit logMessage(LogSeverity::Info, "Updater", res.summary);
    return res;
}

bool LauncherUpdateService::rollbackUpdateFromJournal(QString* summaryOut, QString* errorOut) {
    if (!m_paths) {
        if (errorOut) *errorOut = "Data paths unavailable.";
        return false;
    }
    const QString journalPath = m_paths->rootDir() + "/updates/update-state.json";
    QFile jf(journalPath);
    if (!jf.exists() || !jf.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = "No pending update journal found for rollback.";
        return false;
    }
    const auto j = QJsonDocument::fromJson(jf.readAll()).object();
    jf.close();

    const QString targetDir = j.value("targetInstallDir").toString();
    const QString rollbackDir = j.value("rollbackDir").toString();
    const QString oldVer = j.value("oldVersion").toString();
    if (targetDir.isEmpty() || rollbackDir.isEmpty()) {
        if (errorOut) *errorOut = "Corrupt update rollback journal.";
        return false;
    }

    QString err;
    const QString bakGui = QDir(rollbackDir).filePath("hikoLauncher");
    const QString bakSup = QDir(rollbackDir).filePath("hikoServerSupervisor");
    if (QFileInfo::exists(bakGui)) {
        if (!atomicReplaceExecutable(bakGui, QDir(targetDir).filePath("hikoLauncher"), &err)) {
            if (errorOut) *errorOut = err;
            return false;
        }
    }
    if (QFileInfo::exists(bakSup)) {
        if (!atomicReplaceExecutable(bakSup, QDir(targetDir).filePath("hikoServerSupervisor"), &err)) {
            if (errorOut) *errorOut = err;
            return false;
        }
    }
    QFile::remove(journalPath);
    const QString msg = QString("Rolled back launcher binaries safely to v%1.").arg(oldVer);
    if (summaryOut) *summaryOut = msg;
    emit logMessage(LogSeverity::Warning, "Updater", msg);
    return true;
}

bool LauncherUpdateService::confirmPostUpdateStartupHealthy() {
    if (!m_paths) return false;
    const QString journalPath = m_paths->rootDir() + "/updates/update-state.json";
    if (!QFileInfo::exists(journalPath)) return true;
    QFile jf(journalPath);
    if (!jf.open(QIODevice::ReadOnly)) return false;
    const auto j = QJsonDocument::fromJson(jf.readAll()).object();
    jf.close();
    if (j.value("state").toString() == "pending_health_check") {
        QFile::remove(journalPath);
        const QString rb = j.value("rollbackDir").toString();
        if (!rb.isEmpty() && DataPaths::isPathStrictlyInside(m_paths->rootDir() + "/updates", rb)) {
            QDir(rb).removeRecursively();
        }
        emit logMessage(LogSeverity::Info, "Updater",
                        QString("Post-update health check passed for v%1.").arg(j.value("newVersion").toString()));
    }
    return true;
}

int LauncherUpdateService::recoverInterruptedUpdateOnStartup(QString* noteOut) {
    if (!m_paths) return 0;
    const QString updatesRoot = m_paths->rootDir() + "/updates";
    const QString journalPath = updatesRoot + "/update-state.json";
    int actions = 0;

    if (QFileInfo::exists(journalPath)) {
        QFile jf(journalPath);
        if (jf.open(QIODevice::ReadOnly)) {
            const auto j = QJsonDocument::fromJson(jf.readAll()).object();
            jf.close();
            if (j.value("state").toString() == "applying") {
                QString rbSum;
                if (rollbackUpdateFromJournal(&rbSum)) {
                    ++actions;
                    if (noteOut) *noteOut = rbSum;
                }
            }
        }
    }
    const QString stageRoot = updatesRoot + "/staging";
    if (QDir(stageRoot).exists()) {
        QDir(stageRoot).removeRecursively();
        ++actions;
    }
    return actions;
}

} // namespace hiko
