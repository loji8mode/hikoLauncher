#include "JavaRuntimeService.h"
#include "ProcessSignalGuard.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QMetaObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <algorithm>

namespace hiko {

static QString nowIso() {
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
}

static QString nonNullJavaStr(const QString& s) {
    return s.isNull() ? QStringLiteral("") : s;
}

static QString stableIdForPath(const QString& path) {
    const QByteArray hash = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex();
    return "java-" + QString::fromLatin1(hash.left(16));
}

static int originPriority(JavaOrigin o) {
    // Prefer LauncherManaged > Manual > SystemDetected when deduplicating canonical duplicates
    switch (o) {
        case JavaOrigin::LauncherManaged: return 3;
        case JavaOrigin::Manual: return 2;
        case JavaOrigin::SystemDetected: return 1;
    }
    return 0;
}

static bool isSymlinkWrapperPath(const QString& path) {
    return path == "/usr/bin/java" || path.contains("/default/") || path.contains("/default-runtime/");
}

JavaRuntimeService::JavaRuntimeService(Database* db, const DataPaths* paths, QObject* parent)
    : QObject(parent), m_db(db), m_paths(paths) {}

JavaRuntimeService::~JavaRuntimeService() {
    cancelScan();
}

ParsedJavaVersion JavaRuntimeService::parseJavaVersionString(const QString& versionStr) {
    ParsedJavaVersion out;
    const QString s = versionStr.trimmed();
    out.raw = s;
    if (s.isEmpty()) return out;

    // Legacy 1.x format: e.g. "1.8.0_432", "1.8.0_432-b06", "1.7.0_80"
    static const QRegularExpression legacyRx(QStringLiteral("^1\\.(\\d+)(?:\\.(\\d+))?(?:_(\\d+))?"));
    const QRegularExpressionMatch lm = legacyRx.match(s);
    if (lm.hasMatch()) {
        out.valid = true;
        out.major = lm.captured(1).toInt();
        out.minor = lm.captured(2).isEmpty() ? 0 : lm.captured(2).toInt();
        out.patch = lm.captured(3).isEmpty() ? 0 : lm.captured(3).toInt();
        return out;
    }

    // Modern JEP 223/322 format: e.g. "21.0.13.1+2", "17.0.13", "25.0.5.1", "27-ea", "21"
    static const QRegularExpression modernRx(QStringLiteral("^(\\d+)(?:\\.(\\d+))?(?:\\.(\\d+))?"));
    const QRegularExpressionMatch mm = modernRx.match(s);
    if (mm.hasMatch()) {
        out.valid = true;
        out.major = mm.captured(1).toInt();
        out.minor = mm.captured(2).isEmpty() ? 0 : mm.captured(2).toInt();
        out.patch = mm.captured(3).isEmpty() ? 0 : mm.captured(3).toInt();
        return out;
    }

    return out;
}

bool JavaRuntimeService::parseJavaProbeOutput(const QByteArray& output,
                                              QString* versionOut,
                                              QString* vendorOut,
                                              QString* archOut) {
    const QString text = QString::fromUtf8(output);
    QString version;
    QString vendor;
    QString arch;

    const QStringList lines = text.split('\n');
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.startsWith("java.version =")) {
            version = line.section('=', 1).trimmed();
        } else if (line.startsWith("java.vendor =") && vendor.isEmpty()) {
            vendor = line.section('=', 1).trimmed();
        } else if (line.startsWith("os.arch =")) {
            arch = line.section('=', 1).trimmed();
        }
    }

    // Fallback: parse `openjdk version "21.0.5"` or `java version "1.8.0_432"`
    if (version.isEmpty()) {
        static const QRegularExpression verLineRx(QStringLiteral("version\\s+\"([^\"]+)\""));
        const QRegularExpressionMatch m = verLineRx.match(text);
        if (m.hasMatch()) version = m.captured(1).trimmed();
    }
    if (vendor.isEmpty()) {
        if (text.contains("Temurin", Qt::CaseInsensitive) || text.contains("Adoptium", Qt::CaseInsensitive)) {
            vendor = "Eclipse Adoptium";
        } else if (text.contains("OpenJDK", Qt::CaseInsensitive)) {
            vendor = "OpenJDK";
        } else if (text.contains("Oracle", Qt::CaseInsensitive)) {
            vendor = "Oracle";
        } else if (text.contains("Graal", Qt::CaseInsensitive)) {
            vendor = "GraalVM";
        } else {
            vendor = "Unknown";
        }
    }
    if (arch.isEmpty()) {
        if (text.contains("64-Bit", Qt::CaseInsensitive) || text.contains("amd64", Qt::CaseInsensitive)) {
            arch = "x86_64";
        } else if (text.contains("aarch64", Qt::CaseInsensitive)) {
            arch = "aarch64";
        } else {
            arch = "unknown";
        }
    } else if (arch == "amd64") {
        arch = "x86_64";
    }

    if (versionOut) *versionOut = version;
    if (vendorOut) *vendorOut = vendor;
    if (archOut) *archOut = arch;
    return !version.isEmpty() && parseJavaVersionString(version).valid;
}

JavaRuntime JavaRuntimeService::probeExecutable(const QString& executablePath, JavaOrigin origin, int timeoutMs) {
    JavaRuntime rt;
    rt.path = executablePath.trimmed();
    rt.origin = origin;
    rt.isSystemDetected = (origin == JavaOrigin::SystemDetected);
    rt.isLauncherManaged = (origin == JavaOrigin::LauncherManaged);
    rt.lastCheckedAt = nowIso();

    const QFileInfo fi(rt.path);
    rt.canonicalPath = fi.canonicalFilePath().isEmpty() ? fi.absoluteFilePath() : fi.canonicalFilePath();
    rt.id = stableIdForPath(rt.canonicalPath.isEmpty() ? rt.path : rt.canonicalPath);

    if (rt.path.isEmpty() || !fi.exists()) {
        rt.validationStatus = JavaValidationStatus::Missing;
        rt.verified = false;
        rt.statusMessage = "Executable does not exist.";
        return rt;
    }
    if (fi.isDir()) {
        rt.validationStatus = JavaValidationStatus::NotExecutable;
        rt.verified = false;
        rt.statusMessage = "Path points to a directory rather than a java binary.";
        return rt;
    }
    if (!fi.isExecutable()) {
        rt.validationStatus = JavaValidationStatus::NotExecutable;
        rt.verified = false;
        rt.statusMessage = "File is not executable.";
        return rt;
    }

    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.setProgram(rt.path);
    proc.setArguments({"-XshowSettings:properties", "-version"});
    proc.start();

    if (!proc.waitForStarted(1500)) {
        rt.validationStatus = JavaValidationStatus::ProbeFailed;
        rt.verified = false;
        rt.statusMessage = ProcessSignalGuard::describeProcessFailure("Java probe", proc, false, false, 1500);
        return rt;
    }

    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(500);
        rt.validationStatus = JavaValidationStatus::ProbeTimeout;
        rt.verified = false;
        rt.statusMessage = QString("Java probe timed out after %1 ms.").arg(timeoutMs);
        return rt;
    }

    const QByteArray output = proc.readAllStandardOutput();
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        rt.validationStatus = JavaValidationStatus::ProbeFailed;
        rt.verified = false;
        const QString snippet = QString::fromUtf8(output).trimmed().left(240);
        rt.statusMessage = ProcessSignalGuard::describeProcessFailure("Java probe", proc, true, true, timeoutMs, snippet);
        return rt;
    }

    QString ver, vend, arch;
    if (!parseJavaProbeOutput(output, &ver, &vend, &arch)) {
        rt.validationStatus = JavaValidationStatus::ProbeFailed;
        rt.verified = false;
        rt.statusMessage = "Executable ran, but did not report a recognizable Java version.";
        return rt;
    }

    const ParsedJavaVersion parsed = parseJavaVersionString(ver);
    rt.version = ver;
    rt.majorVersion = parsed.major;
    rt.minorVersion = parsed.minor;
    rt.patchVersion = parsed.patch;
    rt.vendor = vend;
    rt.arch = arch;
    rt.validationStatus = JavaValidationStatus::Valid;
    rt.verified = true;
    rt.statusMessage = QString("Validated Java %1 (%2, %3)").arg(rt.version, rt.vendor, rt.arch);
    return rt;
}

QVector<JavaRuntime> JavaRuntimeService::deduplicateRuntimes(const QVector<JavaRuntime>& input) {
    QHash<QString, JavaRuntime> byKey;
    for (const auto& rt : input) {
        const QString key = rt.canonicalPath.isEmpty() ? rt.path : rt.canonicalPath;
        if (key.isEmpty()) continue;

        auto it = byKey.find(key);
        if (it == byKey.end()) {
            byKey.insert(key, rt);
        } else {
            // Keep higher origin priority, or valid over invalid, or direct path over symlink wrapper
            const JavaRuntime& cur = it.value();
            const bool betterOrigin = originPriority(rt.origin) > originPriority(cur.origin);
            const bool sameOrigin = originPriority(rt.origin) == originPriority(cur.origin);
            const bool betterValid = rt.verified && !cur.verified;
            const bool betterPath = !isSymlinkWrapperPath(rt.path) && isSymlinkWrapperPath(cur.path);
            if (betterOrigin || (sameOrigin && (betterValid || (rt.verified == cur.verified && betterPath)))) {
                byKey.insert(key, rt);
            }
        }
    }

    QVector<JavaRuntime> result;
    result.reserve(byKey.size());
    for (auto it = byKey.begin(); it != byKey.end(); ++it) {
        result.push_back(it.value());
    }

    std::sort(result.begin(), result.end(), [](const JavaRuntime& a, const JavaRuntime& b) {
        if (a.verified != b.verified) return a.verified > b.verified;
        if (a.majorVersion != b.majorVersion) return a.majorVersion > b.majorVersion;
        if (a.minorVersion != b.minorVersion) return a.minorVersion > b.minorVersion;
        if (a.patchVersion != b.patchVersion) return a.patchVersion > b.patchVersion;
        return a.path < b.path;
    });
    return result;
}

bool JavaRuntimeService::isRuntimeCompatibleWithRequirement(const JavaRuntime& runtime,
                                                            const MinecraftJavaRequirement& req) {
    if (!runtime.verified || runtime.validationStatus != JavaValidationStatus::Valid || runtime.majorVersion <= 0) {
        return false;
    }
    return runtime.majorVersion >= req.minMajor && runtime.majorVersion <= req.maxMajor;
}

static bool pathsEquivalent(const QString& a, const QString& b) {
    if (a.isEmpty() || b.isEmpty()) return false;
    if (a == b) return true;
    const QString ca = QFileInfo(a).canonicalFilePath();
    const QString cb = QFileInfo(b).canonicalFilePath();
    return !ca.isEmpty() && ca == cb;
}

static const JavaRuntime* findRuntimeMatchingPath(const QVector<JavaRuntime>& runtimes, const QString& path) {
    for (const auto& rt : runtimes) {
        if (pathsEquivalent(rt.path, path) || pathsEquivalent(rt.canonicalPath, path)) {
            return &rt;
        }
    }
    return nullptr;
}

static const JavaRuntime* pickBestCompatibleRuntime(const QVector<JavaRuntime>& runtimes,
                                                    const MinecraftJavaRequirement& req) {
    const JavaRuntime* best = nullptr;
    for (const auto& rt : runtimes) {
        if (!JavaRuntimeService::isRuntimeCompatibleWithRequirement(rt, req)) continue;
        if (!best) {
            best = &rt;
            continue;
        }
        // 1. Strongly prefer exact recommended major version (e.g. Java 21 for 1.21.4, Java 25 for 26.3, Java 8 for 1.12.2)
        const bool curExact = (rt.majorVersion == req.recommendedMajor);
        const bool bestExact = (best->majorVersion == req.recommendedMajor);
        if (curExact != bestExact) {
            if (curExact) best = &rt;
            continue;
        }
        // 2. Otherwise prefer major closest to recommendedMajor
        const int curDist = std::abs(rt.majorVersion - req.recommendedMajor);
        const int bestDist = std::abs(best->majorVersion - req.recommendedMajor);
        if (curDist != bestDist) {
            if (curDist < bestDist) best = &rt;
            continue;
        }
        // 3. Prefer newer minor/patch within same major
        if (rt.minorVersion != best->minorVersion) {
            if (rt.minorVersion > best->minorVersion) best = &rt;
            continue;
        }
        if (rt.patchVersion != best->patchVersion) {
            if (rt.patchVersion > best->patchVersion) best = &rt;
            continue;
        }
        // 4. Prefer existing system/managed consistently
        if (rt.isLauncherManaged && !best->isLauncherManaged) {
            // Keep existing system runtime first when identical version so we don't prefer unnecessary extras
            continue;
        }
    }
    return best;
}

JavaSelectionResult JavaRuntimeService::selectJavaForProfile(const GameProfile& profile,
                                                             const GlobalSettings& settings,
                                                             const QVector<JavaRuntime>& runtimes,
                                                             const MinecraftJavaRequirement& req) {
    JavaSelectionResult res;
    res.requirement = req;

    // Determine effective mode
    JavaOverrideMode effMode = profile.javaOverrideMode;
    if (effMode == JavaOverrideMode::InheritGlobal && !profile.useGlobalJava && !profile.javaPath.trimmed().isEmpty()) {
        effMode = JavaOverrideMode::ManualPath;
    }

    const bool useAutomatic =
        (effMode == JavaOverrideMode::AutoForProfile) ||
        (effMode == JavaOverrideMode::InheritGlobal && settings.autoSelectJava);

    if (effMode == JavaOverrideMode::ManualPath) {
        res.modeLabel = "Profile Manual Override";
    } else if (effMode == JavaOverrideMode::AutoForProfile) {
        res.modeLabel = "Profile Automatic";
    } else if (settings.autoSelectJava) {
        res.modeLabel = "Global Automatic";
    } else {
        res.modeLabel = "Global Manual Default";
    }

    if (useAutomatic) {
        const JavaRuntime* chosen = pickBestCompatibleRuntime(runtimes, req);
        if (!chosen) {
            res.found = false;
            res.compatible = false;
            res.statusMessage = QString("No compatible Java %1 runtime found. Install Java %1 in Settings → Java & Performance.")
                                    .arg(req.recommendedMajor);
            return res;
        }
        res.found = true;
        res.compatible = true;
        res.runtimeId = chosen->id;
        res.executablePath = chosen->path;
        res.version = chosen->version;
        res.majorVersion = chosen->majorVersion;
        res.vendor = chosen->vendor;
        res.statusMessage = QString("Compatible: Java %1 (%2) matches %3.")
                                .arg(chosen->version, chosen->vendor, req.summary);
        return res;
    }

    // Manual path (either profile override or global manual default)
    const QString manualPath = (effMode == JavaOverrideMode::ManualPath)
                                   ? profile.javaPath.trimmed()
                                   : settings.defaultJavaPath.trimmed();
    if (manualPath.isEmpty()) {
        res.found = false;
        res.compatible = false;
        res.statusMessage = "No manual Java executable configured. Choose a Java runtime or enable Automatic Java Selection.";
        return res;
    }

    const JavaRuntime* known = findRuntimeMatchingPath(runtimes, manualPath);
    if (!known) {
        res.found = false;
        res.compatible = false;
        res.executablePath = manualPath;
        res.statusMessage = QString("Configured Java path not validated or missing: %1").arg(manualPath);
        return res;
    }

    res.runtimeId = known->id;
    res.executablePath = known->path;
    res.version = known->version;
    res.majorVersion = known->majorVersion;
    res.vendor = known->vendor;

    if (!known->verified || known->validationStatus != JavaValidationStatus::Valid) {
        res.found = false;
        res.compatible = false;
        res.statusMessage = QString("Configured Java is invalid (%1): %2")
                                .arg(javaValidationStatusName(known->validationStatus), known->statusMessage);
        return res;
    }

    res.found = true;
    res.compatible = isRuntimeCompatibleWithRequirement(*known, req);
    if (res.compatible) {
        res.statusMessage = QString("Compatible manual selection: Java %1 (%2).").arg(known->version, known->vendor);
    } else {
        res.statusMessage = QString("Incompatible: Selected Java %1 (major %2), but Minecraft %3 requires Java %4.")
                                .arg(known->version)
                                .arg(known->majorVersion)
                                .arg(req.mcVersionId)
                                .arg(req.minMajor == req.maxMajor
                                         ? QString::number(req.recommendedMajor)
                                         : QString("%1–%2").arg(req.minMajor).arg(req.maxMajor));
    }
    return res;
}

bool JavaRuntimeService::loadFromDatabase() {
    m_runtimes.clear();
    if (!m_db || !m_db->isOpen()) return false;

    QSqlQuery q(m_db->connection());
    const QString sql =
        "SELECT id, executable_path, canonical_path, version_string, major_version, minor_version, patch_version, "
        "vendor, arch, origin, validation_status, status_message, last_checked_at "
        "FROM java_runtimes ORDER BY major_version DESC, minor_version DESC, patch_version DESC";
    if (!q.exec(sql)) return false;

    while (q.next()) {
        JavaRuntime rt;
        rt.id = q.value(0).toString();
        rt.path = q.value(1).toString();
        rt.canonicalPath = q.value(2).toString();
        rt.version = q.value(3).toString();
        rt.majorVersion = q.value(4).toInt();
        rt.minorVersion = q.value(5).toInt();
        rt.patchVersion = q.value(6).toInt();
        rt.vendor = q.value(7).toString();
        rt.arch = q.value(8).toString();
        rt.origin = static_cast<JavaOrigin>(q.value(9).toInt());
        rt.isSystemDetected = (rt.origin == JavaOrigin::SystemDetected);
        rt.isLauncherManaged = (rt.origin == JavaOrigin::LauncherManaged);
        rt.validationStatus = static_cast<JavaValidationStatus>(q.value(10).toInt());
        rt.verified = (rt.validationStatus == JavaValidationStatus::Valid);
        rt.statusMessage = q.value(11).toString();
        rt.lastCheckedAt = q.value(12).toString();
        m_runtimes.push_back(rt);
    }

    applyDefaultFlag(m_defaultJavaPath);
    emit runtimesChanged();
    return true;
}

bool JavaRuntimeService::saveAllToDatabase() {
    if (!m_db || !m_db->isOpen()) return false;
    if (!m_db->beginTransaction()) return false;

    QSqlDatabase db = m_db->connection();
    QSqlQuery del(db);
    if (!del.exec("DELETE FROM java_runtimes")) {
        m_db->rollbackTransaction();
        return false;
    }

    QSqlQuery ins(db);
    ins.prepare("INSERT INTO java_runtimes("
                "id, executable_path, canonical_path, version_string, major_version, minor_version, patch_version, "
                "vendor, arch, origin, validation_status, status_message, last_checked_at"
                ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");

    for (const auto& rt : m_runtimes) {
        ins.addBindValue(nonNullJavaStr(rt.id));
        ins.addBindValue(nonNullJavaStr(rt.path));
        ins.addBindValue(nonNullJavaStr(rt.canonicalPath));
        ins.addBindValue(nonNullJavaStr(rt.version));
        ins.addBindValue(rt.majorVersion);
        ins.addBindValue(rt.minorVersion);
        ins.addBindValue(rt.patchVersion);
        ins.addBindValue(nonNullJavaStr(rt.vendor));
        ins.addBindValue(nonNullJavaStr(rt.arch));
        ins.addBindValue(static_cast<int>(rt.origin));
        ins.addBindValue(static_cast<int>(rt.validationStatus));
        ins.addBindValue(nonNullJavaStr(rt.statusMessage));
        ins.addBindValue(nonNullJavaStr(rt.lastCheckedAt));
        if (!ins.exec()) {
            m_db->rollbackTransaction();
            return false;
        }
    }

    if (!m_db->commitTransaction()) {
        m_db->rollbackTransaction();
        return false;
    }
    return true;
}

QVector<JavaRuntimeService::CandidateEntry> JavaRuntimeService::collectDiscoveryCandidates(const QStringList& extraSearchDirs) const {
    QVector<CandidateEntry> candidates;
    QSet<QString> seenPaths;

    auto addCandidate = [&](const QString& path, JavaOrigin origin) {
        const QString clean = QDir::cleanPath(path.trimmed());
        if (clean.isEmpty() || seenPaths.contains(clean)) return;
        seenPaths.insert(clean);
        candidates.push_back({clean, origin});
    };

    // 1. Launcher-managed shared/java/ directory (highest priority)
    if (m_paths) {
        const QString managedRoot = m_paths->sharedJavaDir();
        QDir managedDir(managedRoot);
        if (managedDir.exists()) {
            const auto entries = managedDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const auto& dirInfo : entries) {
                if (dirInfo.fileName().startsWith(".staging-")) continue;
                const QString directBin = dirInfo.absoluteFilePath() + "/bin/java";
                if (QFileInfo::exists(directBin)) {
                    addCandidate(directBin, JavaOrigin::LauncherManaged);
                    continue;
                }
                // Handle single nested top-level folder inside extracted archive (e.g. jdk-21.../bin/java)
                QDir sub(dirInfo.absoluteFilePath());
                const auto subDirs = sub.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
                for (const auto& sd : subDirs) {
                    const QString nestedBin = sd.absoluteFilePath() + "/bin/java";
                    if (QFileInfo::exists(nestedBin)) {
                        addCandidate(nestedBin, JavaOrigin::LauncherManaged);
                    }
                }
            }
        }
    }

    // 2. Previously saved manual & launcher-managed entries (re-validate even if missing now)
    for (const auto& existing : m_runtimes) {
        if (existing.origin == JavaOrigin::Manual) {
            addCandidate(existing.path, JavaOrigin::Manual);
        }
    }

    // 3. System JVM directories across Arch, Debian/Ubuntu/Mint, Fedora, openSUSE, Flatpak SDK & user toolchains
    QStringList jvmRoots = {
        "/usr/lib/jvm",
        "/usr/lib64/jvm",
        "/usr/java",
        "/app/jre",
        "/usr/lib/sdk",
        "/opt",
        QDir::homePath() + "/.sdkman/candidates/java",
        QDir::homePath() + "/.jdks"
    };
    for (const QString& extra : extraSearchDirs) jvmRoots << extra;

    for (const QString& rootPath : jvmRoots) {
        QDir root(rootPath);
        if (!root.exists()) continue;
        // Direct bin/java inside root
        const QString rootBin = root.filePath("bin/java");
        if (QFileInfo::exists(rootBin)) addCandidate(rootBin, JavaOrigin::SystemDetected);

        const auto subDirs = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto& sub : subDirs) {
            const QString cand = sub.absoluteFilePath() + "/bin/java";
            if (QFileInfo::exists(cand)) {
                addCandidate(cand, JavaOrigin::SystemDetected);
            }
            const QString jreCand = sub.absoluteFilePath() + "/jre/bin/java";
            if (QFileInfo::exists(jreCand)) {
                addCandidate(jreCand, JavaOrigin::SystemDetected);
            }
        }
    }

    // 4. JAVA_HOME
    const QString javaHome = qEnvironmentVariable("JAVA_HOME").trimmed();
    if (!javaHome.isEmpty()) {
        const QString jhBin = QDir(javaHome).filePath("bin/java");
        if (QFileInfo::exists(jhBin)) addCandidate(jhBin, JavaOrigin::SystemDetected);
    }

    // 5. PATH entries
    const QString pathEnv = qEnvironmentVariable("PATH");
    const QStringList pathDirs = pathEnv.split(':', Qt::SkipEmptyParts);
    for (const QString& dir : pathDirs) {
        const QString cand = QDir(dir).filePath("java");
        if (QFileInfo::exists(cand)) addCandidate(cand, JavaOrigin::SystemDetected);
    }

    // Pre-deduplicate canonical paths before spawning java processes (big performance win!)
    QHash<QString, CandidateEntry> dedupMap;
    QVector<CandidateEntry> finalCandidates;
    for (const auto& c : candidates) {
        const QFileInfo fi(c.path);
        const QString canon = fi.canonicalFilePath();
        if (canon.isEmpty()) {
            // Keep missing manual paths so they are reported honestly as Missing
            if (c.origin == JavaOrigin::Manual) finalCandidates.push_back(c);
            continue;
        }
        auto it = dedupMap.find(canon);
        if (it == dedupMap.end()) {
            dedupMap.insert(canon, c);
        } else {
            const auto& cur = it.value();
            const bool betterOrigin = originPriority(c.origin) > originPriority(cur.origin);
            const bool sameOrigin = originPriority(c.origin) == originPriority(cur.origin);
            const bool betterPath = !isSymlinkWrapperPath(c.path) && isSymlinkWrapperPath(cur.path);
            if (betterOrigin || (sameOrigin && betterPath)) {
                dedupMap.insert(canon, c);
            }
        }
    }
    for (auto it = dedupMap.begin(); it != dedupMap.end(); ++it) {
        finalCandidates.push_back(it.value());
    }
    return finalCandidates;
}

void JavaRuntimeService::startAsyncScan() {
    if (m_scanning) return;

    const auto candidates = collectDiscoveryCandidates();
    m_cancelFlag.store(false);
    m_scanning = true;
    emit scanStarted();

    m_scanThread = QThread::create([this, candidates]() {
        QVector<JavaRuntime> results;
        results.reserve(candidates.size());
        for (const auto& c : candidates) {
            if (m_cancelFlag.load()) return;
            results.push_back(JavaRuntimeService::probeExecutable(c.path, c.origin, 3000));
        }
        if (m_cancelFlag.load()) return;

        QVector<JavaRuntime> deduped = JavaRuntimeService::deduplicateRuntimes(results);
        QMetaObject::invokeMethod(this, [this, deduped]() {
            m_scanning = false;
            commitScanResults(deduped);
        }, Qt::QueuedConnection);
    });

    connect(m_scanThread, &QThread::finished, m_scanThread, &QObject::deleteLater);
    connect(m_scanThread, &QThread::finished, this, [this]() {
        m_scanThread = nullptr;
        m_scanning = false;
    });
    m_scanThread->start();
}

void JavaRuntimeService::cancelScan() {
    m_cancelFlag.store(true);
    if (m_scanThread) {
        m_scanThread->wait(3500);
        m_scanThread = nullptr;
    }
    m_scanning = false;
}

void JavaRuntimeService::scanNow(const QStringList& extraSearchDirs) {
    cancelScan();
    const auto candidates = collectDiscoveryCandidates(extraSearchDirs);
    QVector<JavaRuntime> results;
    results.reserve(candidates.size());
    for (const auto& c : candidates) {
        results.push_back(probeExecutable(c.path, c.origin, 3000));
    }
    commitScanResults(deduplicateRuntimes(results));
}

void JavaRuntimeService::commitScanResults(const QVector<JavaRuntime>& probed) {
    m_runtimes = probed;
    applyDefaultFlag(m_defaultJavaPath);
    saveAllToDatabase();

    int validCount = 0;
    for (const auto& rt : m_runtimes) {
        if (rt.verified) ++validCount;
    }

    emit logMessage(LogSeverity::Info, "Java",
                    QString("Java scan complete: %1 valid runtime%2 detected (%3 total entries).")
                        .arg(validCount)
                        .arg(validCount == 1 ? "" : "s")
                        .arg(m_runtimes.size()));
    emit runtimesChanged();
    emit scanFinished(validCount, m_runtimes.size());
}

const JavaRuntime* JavaRuntimeService::findById(const QString& id) const {
    for (const auto& rt : m_runtimes) {
        if (rt.id == id) return &rt;
    }
    return nullptr;
}

const JavaRuntime* JavaRuntimeService::findByPath(const QString& path) const {
    return findRuntimeMatchingPath(m_runtimes, path);
}

bool JavaRuntimeService::addManualRuntime(const QString& executablePath, QString* errorOut) {
    const QString clean = executablePath.trimmed();
    if (clean.isEmpty()) {
        if (errorOut) *errorOut = "Java executable path is empty.";
        return false;
    }

    const JavaRuntime probed = probeExecutable(clean, JavaOrigin::Manual, 3000);
    if (!probed.verified) {
        if (errorOut) *errorOut = QString("Java validation failed (%1): %2")
                                      .arg(javaValidationStatusName(probed.validationStatus), probed.statusMessage);
        return false;
    }

    // Merge / deduplicate
    bool replaced = false;
    for (auto& rt : m_runtimes) {
        if (pathsEquivalent(rt.canonicalPath, probed.canonicalPath) || pathsEquivalent(rt.path, probed.path)) {
            rt = probed;
            replaced = true;
            break;
        }
    }
    if (!replaced) m_runtimes.push_back(probed);
    m_runtimes = deduplicateRuntimes(m_runtimes);
    applyDefaultFlag(m_defaultJavaPath);
    saveAllToDatabase();

    emit logMessage(LogSeverity::Info, "Java",
                    QString("Added manual Java runtime: %1 (%2) at %3").arg(probed.version, probed.vendor, probed.path));
    emit runtimesChanged();
    return true;
}

bool JavaRuntimeService::registerManagedRuntime(const QString& executablePath, QString* errorOut) {
    if (!m_paths || !DataPaths::isPathStrictlyInside(m_paths->sharedJavaDir(), executablePath)) {
        if (errorOut) *errorOut = "Managed Java runtime must reside inside hikoLauncher's shared/java directory.";
        return false;
    }

    const JavaRuntime probed = probeExecutable(executablePath, JavaOrigin::LauncherManaged, 3000);
    if (!probed.verified) {
        if (errorOut) *errorOut = QString("Installed Java failed validation: %1").arg(probed.statusMessage);
        return false;
    }

    m_runtimes.push_back(probed);
    m_runtimes = deduplicateRuntimes(m_runtimes);
    applyDefaultFlag(m_defaultJavaPath);
    saveAllToDatabase();

    emit logMessage(LogSeverity::Info, "Java",
                    QString("Registered launcher-managed Java %1 (%2) at %3").arg(probed.version, probed.vendor, probed.path));
    emit runtimesChanged();
    return true;
}

bool JavaRuntimeService::removeManagedRuntime(const QString& runtimeId, QString* errorOut) {
    int idx = -1;
    for (int i = 0; i < m_runtimes.size(); ++i) {
        if (m_runtimes[i].id == runtimeId) { idx = i; break; }
    }
    if (idx < 0) {
        if (errorOut) *errorOut = "Java runtime not found.";
        return false;
    }

    const JavaRuntime rt = m_runtimes[idx];
    if (rt.origin != JavaOrigin::LauncherManaged) {
        if (errorOut) *errorOut = "System-managed and manually registered Java installations cannot be deleted from disk by hikoLauncher.";
        return false;
    }
    if (!m_paths) {
        if (errorOut) *errorOut = "Managed Java directory is not configured.";
        return false;
    }

    // Find top-level directory inside shared/java/ owning this runtime
    const QString managedRoot = QFileInfo(m_paths->sharedJavaDir()).canonicalFilePath();
    const QString exePath = QFileInfo(rt.path).exists() ? QFileInfo(rt.path).canonicalFilePath() : rt.path;
    if (managedRoot.isEmpty() || !exePath.startsWith(managedRoot + "/")) {
        if (errorOut) *errorOut = "Refused to delete runtime outside shared/java directory.";
        return false;
    }
    const QString rel = exePath.mid(managedRoot.size() + 1);
    const QString topDirName = rel.section('/', 0, 0);
    const QString targetDir = managedRoot + "/" + topDirName;

    if (QDir(targetDir).exists()) {
        if (!DataPaths::safeRemoveDirectoryInside(managedRoot, targetDir, errorOut)) {
            return false;
        }
    }

    m_runtimes.removeAt(idx);
    applyDefaultFlag(m_defaultJavaPath);
    saveAllToDatabase();

    emit logMessage(LogSeverity::Info, "Java",
                    QString("Removed launcher-managed Java %1 (%2).").arg(rt.version, topDirName));
    emit runtimesChanged();
    return true;
}

bool JavaRuntimeService::removeManualRuntime(const QString& runtimeId, QString* errorOut) {
    int idx = -1;
    for (int i = 0; i < m_runtimes.size(); ++i) {
        if (m_runtimes[i].id == runtimeId) { idx = i; break; }
    }
    if (idx < 0) {
        if (errorOut) *errorOut = "Java runtime not found.";
        return false;
    }
    if (m_runtimes[idx].origin != JavaOrigin::Manual) {
        if (errorOut) *errorOut = "Only manually added entries can be unregistered here.";
        return false;
    }
    m_runtimes.removeAt(idx);
    saveAllToDatabase();
    emit runtimesChanged();
    return true;
}

JavaRuntime JavaRuntimeService::testRuntime(const QString& executablePath) {
    JavaOrigin origin = JavaOrigin::SystemDetected;
    if (const auto* existing = findByPath(executablePath)) origin = existing->origin;
    const JavaRuntime probed = probeExecutable(executablePath, origin, 3000);

    for (auto& rt : m_runtimes) {
        if (pathsEquivalent(rt.path, executablePath) || pathsEquivalent(rt.canonicalPath, executablePath)) {
            const bool wasDef = rt.isDefault;
            rt = probed;
            rt.isDefault = wasDef;
            saveAllToDatabase();
            emit runtimesChanged();
            break;
        }
    }
    return probed;
}

void JavaRuntimeService::applyDefaultFlag(const QString& defaultJavaPath) {
    m_defaultJavaPath = defaultJavaPath.trimmed();
    bool anyMatch = false;
    for (auto& rt : m_runtimes) {
        rt.isDefault = (!m_defaultJavaPath.isEmpty() &&
                        (pathsEquivalent(rt.path, m_defaultJavaPath) ||
                         pathsEquivalent(rt.canonicalPath, m_defaultJavaPath)));
        if (rt.isDefault) anyMatch = true;
    }
    if (!anyMatch && m_defaultJavaPath.isEmpty()) {
        for (auto& rt : m_runtimes) {
            if (rt.verified) {
                rt.isDefault = true;
                break;
            }
        }
    }
}

} // namespace hiko
