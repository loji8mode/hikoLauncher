#include "ContentMetadataParser.h"
#include "ContentArchiveReader.h"
#include "DataPaths.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QVariantMap>

namespace hiko {

namespace {

bool isRecognizedImageBytes(const QByteArray& bytes, QString* extOut = nullptr) {
    if (bytes.size() < 8) return false;
    const auto* d = reinterpret_cast<const uchar*>(bytes.constData());
    // PNG
    if (d[0] == 0x89 && d[1] == 0x50 && d[2] == 0x4E && d[3] == 0x47 &&
        d[4] == 0x0D && d[5] == 0x0A && d[6] == 0x1A && d[7] == 0x0A) {
        if (extOut) *extOut = "png";
        return true;
    }
    // JPEG
    if (d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) {
        if (extOut) *extOut = "jpg";
        return true;
    }
    // WebP (RIFF....WEBP)
    if (bytes.size() >= 12 && std::memcmp(d, "RIFF", 4) == 0 && std::memcmp(d + 8, "WEBP", 4) == 0) {
        if (extOut) *extOut = "webp";
        return true;
    }
    // BMP
    if (d[0] == 'B' && d[1] == 'M') {
        if (extOut) *extOut = "bmp";
        return true;
    }
    return false;
}

QString cacheIconBytes(const QByteArray& iconBytes, const QString& iconCacheDir) {
    if (iconBytes.isEmpty() || iconCacheDir.isEmpty()) return {};
    QString ext;
    if (!isRecognizedImageBytes(iconBytes, &ext)) return {};
    if (!QDir().mkpath(iconCacheDir)) return {};
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(iconBytes, QCryptographicHash::Sha1).toHex());
    const QString target = iconCacheDir + "/" + hash + "." + ext;
    if (QFileInfo::exists(target)) return target;

    const QString tmp = target + ".tmp";
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return {};
    if (f.write(iconBytes) != iconBytes.size()) {
        f.close();
        QFile::remove(tmp);
        return {};
    }
    f.close();
    if (!QFile::rename(tmp, target)) {
        QFile::remove(tmp);
        if (QFileInfo::exists(target)) return target;
        return {};
    }
    return target;
}

QHash<QString, QString> parseManifestMf(const QByteArray& raw) {
    QHash<QString, QString> map;
    const QString text = QString::fromUtf8(raw);
    const QStringList lines = text.split(QRegularExpression("\r\n|\n|\r"));
    QString curKey;
    QString curVal;
    auto flush = [&]() {
        if (!curKey.isEmpty()) {
            map.insert(curKey.toLower(), curVal.trimmed());
            curKey.clear();
            curVal.clear();
        }
    };
    for (const QString& line : lines) {
        if (line.isEmpty()) {
            flush();
            continue;
        }
        if (line.startsWith(' ') && !curKey.isEmpty()) {
            curVal += line.mid(1);
            continue;
        }
        flush();
        const int colon = line.indexOf(':');
        if (colon > 0) {
            curKey = line.left(colon).trimmed();
            curVal = line.mid(colon + 1).trimmed();
        }
    }
    flush();
    return map;
}

// ================= Lightweight Bounded TOML Parser for mods.toml / neoforge.mods.toml =================
// Handles comments (#), basic/literal/multiline strings, booleans, root keys, [table],
// [[mods]], and [[dependencies.<modId>]] / [[dependencies."<modId>"]] / [[dependencies]].

struct TomlDocument {
    QHash<QString, QString> rootStrings;
    QVector<QHash<QString, QString>> mods;
    QHash<QString, QVector<QHash<QString, QString>>> dependenciesByMod;
};

QString stripTomlInlineComment(const QString& s) {
    bool inDouble = false;
    bool inSingle = false;
    bool escaped = false;
    for (int i = 0; i < s.size(); ++i) {
        const QChar c = s[i];
        if (inDouble) {
            if (escaped) { escaped = false; continue; }
            if (c == '\\') { escaped = true; continue; }
            if (c == '"') inDouble = false;
        } else if (inSingle) {
            if (c == '\'') inSingle = false;
        } else {
            if (c == '"') inDouble = true;
            else if (c == '\'') inSingle = true;
            else if (c == '#') return s.left(i).trimmed();
        }
    }
    return s.trimmed();
}

QString unescapeTomlBasicString(const QString& s) {
    QString out;
    out.reserve(s.size());
    for (int i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const QChar next = s[++i];
            switch (next.unicode()) {
                case 'n': out.append('\n'); break;
                case 'r': out.append('\r'); break;
                case 't': out.append('\t'); break;
                case '"': out.append('"'); break;
                case '\\': out.append('\\'); break;
                default: out.append(next); break;
            }
        } else {
            out.append(s[i]);
        }
    }
    return out;
}

QString cleanTomlHeaderKey(QString s) {
    s = s.trimmed();
    if ((s.startsWith('"') && s.endsWith('"')) || (s.startsWith('\'') && s.endsWith('\''))) {
        if (s.size() >= 2) s = s.mid(1, s.size() - 2);
    }
    return s.trimmed();
}

TomlDocument parseModsToml(const QByteArray& raw) {
    TomlDocument doc;
    const QString text = QString::fromUtf8(raw);
    const QStringList lines = text.split(QRegularExpression("\r\n|\n|\r"));

    enum class Section { Root, Mod, Dependency, Other };
    Section curSection = Section::Root;
    QString curDepOwner;

    for (int i = 0; i < lines.size(); ++i) {
        QString line = lines[i].trimmed();
        if (line.isEmpty() || line.startsWith('#')) continue;

        // Array-of-tables header: [[...]]
        if (line.startsWith("[[")) {
            const int endIdx = line.indexOf("]]");
            if (endIdx < 0) continue;
            const QString header = line.mid(2, endIdx - 2).trimmed();
            if (header == "mods") {
                curSection = Section::Mod;
                doc.mods.push_back({});
            } else if (header == "dependencies") {
                curSection = Section::Dependency;
                curDepOwner = QStringLiteral("*");
                doc.dependenciesByMod[curDepOwner].push_back({});
            } else if (header.startsWith("dependencies.")) {
                curSection = Section::Dependency;
                curDepOwner = cleanTomlHeaderKey(header.mid(QStringLiteral("dependencies.").size()));
                doc.dependenciesByMod[curDepOwner].push_back({});
            } else {
                curSection = Section::Other;
            }
            continue;
        }

        // Standard table header: [...]
        if (line.startsWith('[')) {
            curSection = Section::Other;
            continue;
        }

        // Key = Value
        const int eq = line.indexOf('=');
        if (eq <= 0) continue;
        const QString key = cleanTomlHeaderKey(line.left(eq));
        QString valPart = line.mid(eq + 1).trimmed();

        QString parsedVal;
        if (valPart.startsWith("\"\"\"") || valPart.startsWith("'''")) {
            const QString delim = valPart.left(3);
            const bool isBasic = (delim == "\"\"\"");
            QString rest = valPart.mid(3);
            const int closeSame = rest.indexOf(delim);
            if (closeSame >= 0) {
                parsedVal = rest.left(closeSame);
            } else {
                QStringList ml;
                if (!rest.isEmpty()) ml << rest;
                while (i + 1 < lines.size()) {
                    ++i;
                    const QString& nextLine = lines[i];
                    const int closePos = nextLine.indexOf(delim);
                    if (closePos >= 0) {
                        ml << nextLine.left(closePos);
                        break;
                    }
                    ml << nextLine;
                }
                parsedVal = ml.join('\n');
            }
            if (isBasic) parsedVal = unescapeTomlBasicString(parsedVal);
        } else {
            valPart = stripTomlInlineComment(valPart);
            if (valPart.startsWith('"') && valPart.endsWith('"') && valPart.size() >= 2) {
                parsedVal = unescapeTomlBasicString(valPart.mid(1, valPart.size() - 2));
            } else if (valPart.startsWith('\'') && valPart.endsWith('\'') && valPart.size() >= 2) {
                parsedVal = valPart.mid(1, valPart.size() - 2);
            } else {
                parsedVal = valPart;
            }
        }

        if (curSection == Section::Root) {
            doc.rootStrings.insert(key, parsedVal);
        } else if (curSection == Section::Mod && !doc.mods.isEmpty()) {
            doc.mods.last().insert(key, parsedVal);
        } else if (curSection == Section::Dependency && !doc.dependenciesByMod[curDepOwner].isEmpty()) {
            doc.dependenciesByMod[curDepOwner].last().insert(key, parsedVal);
        }
    }
    return doc;
}

ModSide parseModSideString(const QString& s) {
    const QString low = s.trimmed().toLower();
    if (low == "client") return ModSide::Client;
    if (low == "server") return ModSide::Server;
    if (low == "both" || low == "*") return ModSide::Both;
    return ModSide::Unknown;
}

QVector<int> parseNumericVersionParts(const QString& raw, QString* preReleaseOut = nullptr, bool* hasPreReleaseDashOut = nullptr) {
    QString v = raw.trimmed();
    // Strip build metadata (+...)
    const int plus = v.indexOf('+');
    if (plus >= 0) v = v.left(plus);
    // Split pre-release (-...)
    const int dash = v.indexOf('-');
    if (dash >= 0) {
        if (hasPreReleaseDashOut) *hasPreReleaseDashOut = true;
        if (preReleaseOut) *preReleaseOut = v.mid(dash + 1);
        v = v.left(dash);
    } else {
        if (hasPreReleaseDashOut) *hasPreReleaseDashOut = false;
        if (preReleaseOut) preReleaseOut->clear();
    }
    if (v.startsWith('v', Qt::CaseInsensitive)) v.remove(0, 1);

    QVector<int> parts;
    const QStringList toks = v.split('.', Qt::SkipEmptyParts);
    for (const QString& tok : toks) {
        bool ok = false;
        const int num = tok.toInt(&ok);
        if (!ok) {
            // Try leading digits
            int digitsEnd = 0;
            while (digitsEnd < tok.size() && tok[digitsEnd].isDigit()) ++digitsEnd;
            if (digitsEnd > 0) {
                parts.push_back(tok.left(digitsEnd).toInt());
            } else {
                break;
            }
        } else {
            parts.push_back(num);
        }
    }
    return parts;
}

// Sanitize unescaped ASCII control characters (< 0x20) inside JSON string literals
// (some real-world Fabric mods such as bclib emit raw tabs/newlines inside descriptions).
QJsonDocument parseLenientJson(const QByteArray& raw, QJsonParseError* errOut = nullptr) {
    QJsonParseError pe;
    QByteArray clean = raw;
    if (clean.startsWith("\xEF\xBB\xBF")) clean.remove(0, 3);
    QJsonDocument doc = QJsonDocument::fromJson(clean, &pe);
    if (pe.error == QJsonParseError::NoError) {
        if (errOut) *errOut = pe;
        return doc;
    }

    QByteArray sanitized;
    sanitized.reserve(clean.size() + 32);
    bool inStr = false;
    bool escaped = false;
    for (int i = 0; i < clean.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(clean[i]);
        if (inStr) {
            if (escaped) {
                sanitized.append(static_cast<char>(c));
                escaped = false;
            } else if (c == '\\') {
                sanitized.append('\\');
                escaped = true;
            } else if (c == '"') {
                sanitized.append('"');
                inStr = false;
            } else if (c < 0x20) {
                if (c == '\n') sanitized.append("\\n");
                else if (c == '\r') sanitized.append("\\r");
                else if (c == '\t') sanitized.append("\\t");
                else sanitized.append(' ');
            } else {
                sanitized.append(static_cast<char>(c));
            }
        } else {
            if (c == '"') inStr = true;
            sanitized.append(static_cast<char>(c));
        }
    }
    doc = QJsonDocument::fromJson(sanitized, &pe);
    if (errOut) *errOut = pe;
    return doc;
}

bool isParseableConcreteVersion(const QString& raw) {
    const QString s = raw.trimmed();
    if (s.isEmpty() || s == "*" || s.compare("NONE", Qt::CaseInsensitive) == 0 || s.contains("${")) {
        return false;
    }
    return !parseNumericVersionParts(s).isEmpty();
}

bool isRecognizableReleaseMcVersion(const QString& v) {
    static const QRegularExpression rx("^\\d+\\.\\d+(?:\\.\\d+)?$");
    return rx.match(v.trimmed()).hasMatch();
}

// Evaluate a single Fabric version predicate (e.g., ">=1.21", "<1.21.5", "~1.21.1", "^1.21", "1.21.x", "=1.21.1", "*")
bool evalSingleFabricPredicate(const QString& actual, QString pred) {
    pred = pred.trimmed();
    if (pred.isEmpty() || pred == "*" || pred.compare("any", Qt::CaseInsensitive) == 0) return true;

    // Handle wildcard suffix: 1.21.x, 1.21.*, 1.x
    if (pred.endsWith(".x", Qt::CaseInsensitive) || pred.endsWith(".*")) {
        const QString base = pred.chopped(2);
        const auto actualParts = parseNumericVersionParts(actual);
        const auto baseParts = parseNumericVersionParts(base);
        if (baseParts.isEmpty() || actualParts.size() < baseParts.size()) return false;
        for (int i = 0; i < baseParts.size(); ++i) {
            if (actualParts[i] != baseParts[i]) return false;
        }
        return true;
    }

    if (pred.startsWith(">=")) return ContentMetadataParser::compareVersions(actual, pred.mid(2)) >= 0;
    if (pred.startsWith("<=")) return ContentMetadataParser::compareVersions(actual, pred.mid(2)) <= 0;
    if (pred.startsWith(">"))  return ContentMetadataParser::compareVersions(actual, pred.mid(1)) > 0;
    if (pred.startsWith("<"))  return ContentMetadataParser::compareVersions(actual, pred.mid(1)) < 0;
    if (pred.startsWith("!=")) return ContentMetadataParser::compareVersions(actual, pred.mid(2)) != 0;
    if (pred.startsWith("="))  return ContentMetadataParser::compareVersions(actual, pred.mid(1)) == 0;

    if (pred.startsWith('~')) {
        // Fabric ~1.21.1 => >=1.21.1 and <1.22.0 (same major.minor; or ~1.21 => >=1.21 <1.22)
        const QString base = pred.mid(1).trimmed();
        const auto baseParts = parseNumericVersionParts(base);
        if (baseParts.isEmpty()) return true;
        if (ContentMetadataParser::compareVersions(actual, base) < 0) return false;
        const int nextMinor = (baseParts.size() >= 2) ? (baseParts[1] + 1) : 1;
        const QString upper = QString("%1.%2.0").arg(baseParts[0]).arg(nextMinor);
        return ContentMetadataParser::compareVersions(actual, upper) < 0;
    }

    if (pred.startsWith('^')) {
        // Fabric ^1.21.1 => >=1.21.1 and <2.0.0
        const QString base = pred.mid(1).trimmed();
        const auto baseParts = parseNumericVersionParts(base);
        if (baseParts.isEmpty()) return true;
        if (ContentMetadataParser::compareVersions(actual, base) < 0) return false;
        const QString upper = QString("%1.0.0").arg(baseParts[0] + 1);
        return ContentMetadataParser::compareVersions(actual, upper) < 0;
    }

    // Exact match
    return ContentMetadataParser::compareVersions(actual, pred) == 0;
}

bool evalSingleMavenInterval(const QString& actual, QString interval) {
    interval = interval.trimmed();
    if (interval.isEmpty() || interval == "*" || interval == "(,)" || interval == "[,]") return true;

    const bool startsBracket = interval.startsWith('[') || interval.startsWith('(');
    const bool endsBracket = interval.endsWith(']') || interval.endsWith(')');
    if (!startsBracket && !endsBracket) {
        // Bare version in Maven spec means soft minimum (>= version)
        return ContentMetadataParser::compareVersions(actual, interval) >= 0;
    }
    if (!startsBracket || !endsBracket || interval.size() < 2) return true; // Conservative: don't false-positive

    const bool lowerInclusive = interval.startsWith('[');
    const bool upperInclusive = interval.endsWith(']');
    const QString inner = interval.mid(1, interval.size() - 2);
    const int comma = inner.indexOf(',');
    if (comma < 0) {
        // Exact single version [1.21.1]
        return ContentMetadataParser::compareVersions(actual, inner.trimmed()) == 0;
    }

    const QString low = inner.left(comma).trimmed();
    const QString high = inner.mid(comma + 1).trimmed();

    if (!low.isEmpty()) {
        const int cmp = ContentMetadataParser::compareVersions(actual, low);
        if (lowerInclusive ? (cmp < 0) : (cmp <= 0)) return false;
    }
    if (!high.isEmpty()) {
        const int cmp = ContentMetadataParser::compareVersions(actual, high);
        if (upperInclusive ? (cmp > 0) : (cmp >= 0)) return false;
    }
    return true;
}

// Known approximate Resource Pack & Data Pack format tables for Minecraft Java Edition
// (Informational only — never treated as fatal incompatibility if unknown).
struct PackFormatMcRange {
    int fmt;
    const char* mcLabel;
    const char* minMc;
    const char* maxMc;
};

constexpr PackFormatMcRange kResourcePackFormats[] = {
    {1, "1.6.1–1.8.9", "1.6.1", "1.8.9"},
    {2, "1.9–1.10.2", "1.9", "1.10.2"},
    {3, "1.11–1.12.2", "1.11", "1.12.2"},
    {4, "1.13–1.14.4", "1.13", "1.14.4"},
    {5, "1.15–1.16.1", "1.15", "1.16.1"},
    {6, "1.16.2–1.16.5", "1.16.2", "1.16.5"},
    {7, "1.17–1.17.1", "1.17", "1.17.1"},
    {8, "1.18–1.18.2", "1.18", "1.18.2"},
    {9, "1.19–1.19.2", "1.19", "1.19.2"},
    {12, "1.19.3", "1.19.3", "1.19.3"},
    {13, "1.19.4", "1.19.4", "1.19.4"},
    {15, "1.20–1.20.1", "1.20", "1.20.1"},
    {18, "1.20.2", "1.20.2", "1.20.2"},
    {22, "1.20.3–1.20.4", "1.20.3", "1.20.4"},
    {32, "1.20.5–1.20.6", "1.20.5", "1.20.6"},
    {34, "1.21–1.21.1", "1.21", "1.21.1"},
    {42, "1.21.2–1.21.3", "1.21.2", "1.21.3"},
    {46, "1.21.4", "1.21.4", "1.21.4"},
    {55, "1.21.5", "1.21.5", "1.21.5"},
    {63, "1.21.6", "1.21.6", "1.21.6"},
    {64, "1.21.7–1.21.8", "1.21.7", "1.21.8"},
};

constexpr PackFormatMcRange kDataPackFormats[] = {
    {4, "1.13–1.14.4", "1.13", "1.14.4"},
    {5, "1.15–1.16.1", "1.15", "1.16.1"},
    {6, "1.16.2–1.16.5", "1.16.2", "1.16.5"},
    {7, "1.17–1.17.1", "1.17", "1.17.1"},
    {8, "1.18–1.18.1", "1.18", "1.18.1"},
    {9, "1.18.2", "1.18.2", "1.18.2"},
    {10, "1.19–1.19.3", "1.19", "1.19.3"},
    {12, "1.19.4", "1.19.4", "1.19.4"},
    {15, "1.20–1.20.1", "1.20", "1.20.1"},
    {18, "1.20.2", "1.20.2", "1.20.2"},
    {26, "1.20.3–1.20.4", "1.20.3", "1.20.4"},
    {41, "1.20.5–1.20.6", "1.20.5", "1.20.6"},
    {48, "1.21–1.21.1", "1.21", "1.21.1"},
    {57, "1.21.2–1.21.3", "1.21.2", "1.21.3"},
    {61, "1.21.4", "1.21.4", "1.21.4"},
    {71, "1.21.5", "1.21.5", "1.21.5"},
    {80, "1.21.6", "1.21.6", "1.21.6"},
    {81, "1.21.7–1.21.8", "1.21.7", "1.21.8"},
};

int expectedPackFormatForMc(LocalContentType type, const QString& mcVer) {
    if (!isRecognizableReleaseMcVersion(mcVer)) return -1;
    if (type == LocalContentType::DataPack) {
        for (const auto& r : kDataPackFormats) {
            if (ContentMetadataParser::compareVersions(mcVer, r.minMc) >= 0 &&
                ContentMetadataParser::compareVersions(mcVer, r.maxMc) <= 0) {
                return r.fmt;
            }
        }
    } else if (type == LocalContentType::ResourcePack) {
        for (const auto& r : kResourcePackFormats) {
            if (ContentMetadataParser::compareVersions(mcVer, r.minMc) >= 0 &&
                ContentMetadataParser::compareVersions(mcVer, r.maxMc) <= 0) {
                return r.fmt;
            }
        }
    }
    return -1;
}

QString lookupFormatLabel(LocalContentType type, int fmt) {
    if (type == LocalContentType::DataPack) {
        for (const auto& r : kDataPackFormats) {
            if (r.fmt == fmt) return QString::fromUtf8(r.mcLabel);
        }
    } else if (type == LocalContentType::ResourcePack) {
        for (const auto& r : kResourcePackFormats) {
            if (r.fmt == fmt) return QString::fromUtf8(r.mcLabel);
        }
    }
    return {};
}

qint64 computeDirectorySizeBounded(const QString& dirPath, int* visitedOut = nullptr, int maxEntries = 20000) {
    QDir dir(dirPath);
    if (!dir.exists()) return 0;
    qint64 total = 0;
    const auto entries = dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const auto& fi : entries) {
        if (visitedOut) {
            if (*visitedOut >= maxEntries) break;
            ++(*visitedOut);
        }
        if (fi.isSymLink()) continue;
        if (fi.isDir()) total += computeDirectorySizeBounded(fi.absoluteFilePath(), visitedOut, maxEntries);
        else if (fi.isFile()) total += fi.size();
    }
    return total;
}

} // namespace

QString ContentMetadataParser::formatByteSize(qint64 bytes) {
    if (bytes < 0) return "0 B";
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1024LL * 1024 * 1024) return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    return QString("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

QString ContentMetadataParser::stripMinecraftFormattingCodes(const QString& text) {
    static const QRegularExpression rx(QStringLiteral("\u00A7[0-9A-Fa-fK-Ok-oRrXx]"));
    QString out = text;
    out.remove(rx);
    return out;
}

static QString extractJsonComponentRaw(const QJsonValue& val) {
    if (val.isString()) return ContentMetadataParser::stripMinecraftFormattingCodes(val.toString());
    if (val.isBool()) return val.toBool() ? "true" : "false";
    if (val.isDouble()) return QString::number(val.toDouble());
    if (val.isArray()) {
        QString out;
        for (const auto& el : val.toArray()) {
            out += extractJsonComponentRaw(el);
        }
        return out;
    }
    if (val.isObject()) {
        const auto obj = val.toObject();
        QString out = ContentMetadataParser::stripMinecraftFormattingCodes(obj.value("text").toString());
        if (out.isEmpty() && obj.contains("translate")) {
            out = ContentMetadataParser::stripMinecraftFormattingCodes(obj.value("translate").toString());
        }
        if (obj.contains("extra")) {
            out += extractJsonComponentRaw(obj.value("extra"));
        }
        return out;
    }
    return {};
}

QString ContentMetadataParser::extractPlainTextFromJsonComponent(const QJsonValue& val) {
    return extractJsonComponentRaw(val).trimmed();
}

QString ContentMetadataParser::deterministicAccentColor(const QString& seed) {
    static const QStringList palette = {
        "#72D6A0", "#F09BB8", "#7FB6F0", "#E8B76A", "#B299F0", "#6BD3C7", "#E6897E"
    };
    uint h = 0;
    for (const QChar& c : seed) h = h * 31u + c.unicode();
    return palette.at(static_cast<int>(h % static_cast<uint>(palette.size())));
}

QString ContentMetadataParser::cleanStemFromFileName(const QString& fileName) {
    QString s = fileName;
    if (s.endsWith(".disabled", Qt::CaseInsensitive)) s.chop(9);
    if (s.endsWith(".jar", Qt::CaseInsensitive)) s.chop(4);
    else if (s.endsWith(".zip", Qt::CaseInsensitive)) s.chop(4);
    return s;
}

InstalledContentItem ContentMetadataParser::parseModFile(const QString& profileId,
                                                         const QString& gameDir,
                                                         const QString& absolutePath,
                                                         const QString& iconCacheDir) {
    InstalledContentItem item;
    const QFileInfo fi(absolutePath);
    item.profileId = profileId;
    item.type = LocalContentType::Mod;
    item.fileName = fi.fileName();
    item.relativePath = QDir(gameDir).relativeFilePath(fi.absoluteFilePath());
    item.id = item.relativePath;
    item.absolutePath = fi.absoluteFilePath();
    item.isDirectory = fi.isDir();
    item.enabled = !item.fileName.endsWith(".disabled", Qt::CaseInsensitive);
    item.supportsEnableToggle = !item.isDirectory &&
                                (item.fileName.endsWith(".jar", Qt::CaseInsensitive) ||
                                 item.fileName.endsWith(".jar.disabled", Qt::CaseInsensitive));
    item.fileSizeBytes = fi.exists() ? fi.size() : 0;
    item.mtimeMs = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;
    item.sizeText = formatByteSize(item.fileSizeBytes);
    item.lastModifiedText = fi.exists() ? fi.lastModified().toString("yyyy-MM-dd HH:mm") : "";
    item.displayName = cleanStemFromFileName(item.fileName);
    item.iconColor = deterministicAccentColor(item.displayName);
    item.sourceLabel = "Local file";
    item.metadataSource = "File Only";
    item.compatStatus = LocalCompatStatus::UnknownCompatibility;
    item.compatSummary = "Unknown Compatibility (no mod metadata)";

    if (!fi.exists() || !fi.isFile() || fi.isSymLink()) {
        return item;
    }

    const QStringList wanted = {
        "fabric.mod.json",
        "META-INF/neoforge.mods.toml",
        "META-INF/mods.toml",
        "META-INF/MANIFEST.MF",
        "mcmod.info",
        "quilt.mod.json",
        "META-INF/jarjar/metadata.json"
    };
    QString zipErr;
    const auto entries = ContentArchiveReader::readZipEntriesBatch(
        absolutePath, wanted, ContentArchiveReader::kDefaultMaxEntryBytes, nullptr, &zipErr);

    if (entries.isEmpty() && !zipErr.isEmpty()) {
        item.compatSummary = "Unreadable or corrupt archive";
        item.compatDetails << zipErr;
        return item;
    }

    QHash<QString, QString> manifest;
    if (entries.contains("META-INF/MANIFEST.MF")) {
        manifest = parseManifestMf(entries.value("META-INF/MANIFEST.MF"));
    }
    QString manifestVersion = manifest.value("implementation-version");
    if (manifestVersion.isEmpty()) manifestVersion = manifest.value("specification-version");
    if (manifestVersion.contains("task ':jar' property 'archiveVersion'", Qt::CaseInsensitive)) {
        manifestVersion.clear();
    }

    auto recordProvided = [&](const QString& modIdRaw, const QString& verRaw) {
        const QString id = modIdRaw.trimmed();
        if (id.isEmpty()) return;
        const QString low = id.toLower();
        if (low != item.modId.trimmed().toLower() && !item.additionalModIds.contains(id)) {
            item.additionalModIds.push_back(id);
        }
        if (!verRaw.trimmed().isEmpty() && !item.providedModVersions.contains(low)) {
            item.providedModVersions.insert(low, verRaw.trimmed());
        } else if (!item.providedModVersions.contains(low)) {
            item.providedModVersions.insert(low, QString());
        }
    };

    // Parse Jar-in-Jar metadata if present (Forge/NeoForge embedded libraries & nested mods)
    QStringList nestedForgeJarPaths;
    if (entries.contains("META-INF/jarjar/metadata.json")) {
        const auto doc = parseLenientJson(entries.value("META-INF/jarjar/metadata.json"));
        if (doc.isObject()) {
            const auto jars = doc.object().value("jars").toArray();
            for (const auto& jv : jars) {
                const auto jo = jv.toObject();
                const auto idObj = jo.value("identifier").toObject();
                const QString artifact = idObj.value("artifact").toString().trimmed();
                const QString artVer = jo.value("version").toObject().value("artifactVersion").toString().trimmed();
                if (!artifact.isEmpty()) {
                    recordProvided(artifact, artVer);
                    const QString lart = artifact.toLower();
                    if (!item.envMeta.embeddedModIds.contains(lart)) item.envMeta.embeddedModIds << lart;
                }
                const QString jarRel = jo.value("path").toString().trimmed();
                QString safeNested;
                if (!jarRel.isEmpty() && ContentArchiveReader::isSafeZipEntryPath(jarRel, &safeNested)
                    && safeNested.endsWith(".jar", Qt::CaseInsensitive)
                    && nestedForgeJarPaths.size() < 128) {
                    nestedForgeJarPaths.push_back(safeNested);
                }
            }
        }
    }

    QStringList detectedLoaders;
    QStringList nestedFabricJarPaths;

    // 1. Fabric metadata (fabric.mod.json)
    if (entries.contains("fabric.mod.json")) {
        QJsonParseError pe;
        const auto doc = parseLenientJson(entries.value("fabric.mod.json"), &pe);
        if (pe.error == QJsonParseError::NoError && doc.isObject()) {
            const auto obj = doc.object();
            item.hasMetadata = true;
            item.metadataSource = "fabric.mod.json";
            detectedLoaders << "Fabric";
            item.modId = obj.value("id").toString().trimmed();
            const QString parsedName = obj.value("name").toString().trimmed();
            if (!parsedName.isEmpty()) item.displayName = parsedName;
            else if (!item.modId.isEmpty()) item.displayName = item.modId;
            item.version = obj.value("version").toString().trimmed();
            if (!item.modId.isEmpty()) {
                item.providedModVersions.insert(item.modId.toLower(), item.version);
            }
            item.description = obj.value("description").toString().trimmed();
            if (obj.contains("environment") && obj.value("environment").isString()) {
                item.envMeta.hasExplicitFabricEnvironment = true;
                item.envMeta.fabricEnvironmentRaw = obj.value("environment").toString().trimmed().toLower();
                item.side = parseModSideString(item.envMeta.fabricEnvironmentRaw);
            } else {
                item.envMeta.hasExplicitFabricEnvironment = false;
                item.envMeta.fabricEnvironmentRaw.clear();
                item.side = ModSide::Unknown;
            }

            // Fabric entrypoints (main / preLaunch / server / client) — §5
            if (obj.contains("entrypoints") && obj.value("entrypoints").isObject()) {
                const auto eps = obj.value("entrypoints").toObject();
                auto hasNonEmptyEp = [&](const QString& key) {
                    const auto v = eps.value(key);
                    if (v.isArray()) return !v.toArray().isEmpty();
                    if (v.isString()) return !v.toString().trimmed().isEmpty();
                    return v.isObject() && !v.toObject().isEmpty();
                };
                if (hasNonEmptyEp("main") || hasNonEmptyEp("preLaunch")) item.envMeta.hasMainEntrypoint = true;
                if (hasNonEmptyEp("server")) item.envMeta.hasServerEntrypoint = true;
                if (hasNonEmptyEp("client")) item.envMeta.hasClientEntrypoint = true;
            }

            // Fabric mixins declarations + bounded mixin config JSON inspection — §5
            QStringList mixinJsonPathsToInspect;
            if (obj.contains("mixins") && obj.value("mixins").isArray()) {
                for (const auto& mv : obj.value("mixins").toArray()) {
                    QString cfgPath;
                    QString mEnv;
                    if (mv.isString()) {
                        cfgPath = mv.toString().trimmed();
                    } else if (mv.isObject()) {
                        const auto mo = mv.toObject();
                        cfgPath = mo.value("config").toString().trimmed();
                        mEnv = mo.value("environment").toString().trimmed().toLower();
                    }
                    if (!mEnv.isEmpty()) {
                        if (!item.envMeta.mixinEnvironments.contains(mEnv)) item.envMeta.mixinEnvironments << mEnv;
                        if (mEnv == "client") item.envMeta.hasClientOnlyMixinConfig = true;
                        else if (mEnv == "server" || mEnv == "*") item.envMeta.hasCommonOrServerMixinConfig = true;
                    } else if (!cfgPath.isEmpty()) {
                        QString safeCfg;
                        if (ContentArchiveReader::isSafeZipEntryPath(cfgPath, &safeCfg)
                            && mixinJsonPathsToInspect.size() < 16
                            && !mixinJsonPathsToInspect.contains(safeCfg)) {
                            mixinJsonPathsToInspect << safeCfg;
                        }
                    }
                }
            }
            if (!mixinJsonPathsToInspect.isEmpty()) {
                const auto mixinFiles = ContentArchiveReader::readZipEntriesBatch(
                    absolutePath, mixinJsonPathsToInspect, 256LL * 1024);
                for (auto mit = mixinFiles.constBegin(); mit != mixinFiles.constEnd(); ++mit) {
                    const auto mdoc = parseLenientJson(mit.value());
                    if (!mdoc.isObject()) continue;
                    const auto mo = mdoc.object();
                    const bool hasClientArr = mo.value("client").isArray() && !mo.value("client").toArray().isEmpty();
                    const bool hasCommonArr = (mo.value("mixins").isArray() && !mo.value("mixins").toArray().isEmpty())
                                              || (mo.value("server").isArray() && !mo.value("server").toArray().isEmpty());
                    if (hasCommonArr) {
                        item.envMeta.hasCommonOrServerMixinConfig = true;
                        if (!item.envMeta.mixinEnvironments.contains("*")) item.envMeta.mixinEnvironments << "*";
                    } else if (hasClientArr) {
                        item.envMeta.hasClientOnlyMixinConfig = true;
                        if (!item.envMeta.mixinEnvironments.contains("client")) item.envMeta.mixinEnvironments << "client";
                    }
                }
            }

            const auto authors = obj.value("authors").toArray();
            for (const auto& a : authors) {
                QString an = a.isObject() ? a.toObject().value("name").toString().trimmed()
                                          : a.toString().trimmed();
                if (!an.isEmpty()) item.authors.push_back(an);
            }

            if (obj.contains("contact") && obj.value("contact").isObject()) {
                const auto c = obj.value("contact").toObject();
                item.homepageUrl = c.value("homepage").toString().trimmed();
                if (item.homepageUrl.isEmpty()) item.homepageUrl = c.value("sources").toString().trimmed();
            }

            const auto lic = obj.value("license");
            if (lic.isString()) item.license = lic.toString().trimmed();
            else if (lic.isArray() && !lic.toArray().isEmpty()) {
                QStringList lics;
                for (const auto& lv : lic.toArray()) {
                    if (lv.isString()) lics << lv.toString().trimmed();
                }
                item.license = lics.join(", ");
            }

            // Icon (string or largest size in object)
            const auto iconVal = obj.value("icon");
            if (iconVal.isString()) {
                item.iconEntryPath = iconVal.toString().trimmed();
            } else if (iconVal.isObject()) {
                const auto io = iconVal.toObject();
                int largest = -1;
                for (auto it = io.begin(); it != io.end(); ++it) {
                    const int sz = it.key().section('x', 0, 0).toInt();
                    if (sz > largest || item.iconEntryPath.isEmpty()) {
                        largest = sz;
                        item.iconEntryPath = it.value().toString().trimmed();
                    }
                }
            }

            // Provides aliases (Fabric "provides" array — string IDs or objects)
            if (obj.contains("provides") && obj.value("provides").isArray()) {
                for (const auto& pv : obj.value("provides").toArray()) {
                    QString pid;
                    if (pv.isString()) pid = pv.toString().trimmed();
                    else if (pv.isObject()) pid = pv.toObject().value("id").toString().trimmed();
                    if (!pid.isEmpty()) {
                        recordProvided(pid, item.version);
                        const QString lowPid = pid.toLower();
                        if (!item.envMeta.providedAliasIds.contains(lowPid)) item.envMeta.providedAliasIds << lowPid;
                    }
                }
            }

            // Embedded Jar-in-Jar paths declared via Fabric "jars": [{"file": "META-INF/jars/..."}]
            if (obj.contains("jars") && obj.value("jars").isArray()) {
                for (const auto& jv : obj.value("jars").toArray()) {
                    if (nestedFabricJarPaths.size() >= 128) break;
                    const QString jf = jv.toObject().value("file").toString().trimmed();
                    QString safeNested;
                    if (!jf.isEmpty() && ContentArchiveReader::isSafeZipEntryPath(jf, &safeNested)
                        && safeNested.endsWith(".jar", Qt::CaseInsensitive)
                        && !nestedFabricJarPaths.contains(safeNested)) {
                        nestedFabricJarPaths.push_back(safeNested);
                    }
                }
            }

            // Declared dependencies
            if (obj.contains("depends") && obj.value("depends").isObject()) {
                const auto deps = obj.value("depends").toObject();
                for (auto it = deps.begin(); it != deps.end(); ++it) {
                    const QString depId = it.key().trimmed();
                    QString rangeStr;
                    if (it.value().isString()) {
                        rangeStr = it.value().toString().trimmed();
                    } else if (it.value().isArray()) {
                        QStringList alts;
                        for (const auto& v : it.value().toArray()) {
                            if (v.isString()) alts << v.toString().trimmed();
                        }
                        rangeStr = alts.join(" || ");
                    }
                    DeclaredDependency dep;
                    dep.modId = depId;
                    dep.versionRange = rangeStr;
                    dep.required = true;
                    dep.side = item.side;
                    const QString lowId = depId.toLower();
                    dep.isPlatformConstraint = (lowId == "minecraft" || lowId == "fabricloader"
                                                || lowId == "fabric-loader" || lowId == "java");
                    if (lowId == "minecraft") item.declaredMcVersionRange = rangeStr;
                    else if (lowId == "fabricloader" || lowId == "fabric-loader") item.declaredLoaderRange = rangeStr;
                    item.dependencies.push_back(dep);
                }
            }

            // Optional dependencies (recommends / suggests)
            auto parseOptionalMap = [&](const char* key) {
                if (!obj.contains(key) || !obj.value(key).isObject()) return;
                const auto optObj = obj.value(key).toObject();
                for (auto it = optObj.begin(); it != optObj.end(); ++it) {
                    const QString depId = it.key().trimmed();
                    if (depId.isEmpty()) continue;
                    QString rangeStr;
                    if (it.value().isString()) rangeStr = it.value().toString().trimmed();
                    else if (it.value().isArray()) {
                        QStringList alts;
                        for (const auto& v : it.value().toArray()) if (v.isString()) alts << v.toString().trimmed();
                        rangeStr = alts.join(" || ");
                    }
                    DeclaredDependency dep;
                    dep.modId = depId;
                    dep.versionRange = rangeStr;
                    dep.required = false;
                    dep.side = item.side;
                    item.dependencies.push_back(dep);
                }
            };
            parseOptionalMap("recommends");
            parseOptionalMap("suggests");

            // Breaks & Conflicts maps (§5)
            auto parseConstraintMap = [&](const char* key, QHash<QString, QString>& dest) {
                if (!obj.contains(key) || !obj.value(key).isObject()) return;
                const auto cObj = obj.value(key).toObject();
                for (auto it = cObj.begin(); it != cObj.end(); ++it) {
                    const QString cid = it.key().trimmed().toLower();
                    if (cid.isEmpty()) continue;
                    QString rangeStr = "*";
                    if (it.value().isString()) rangeStr = it.value().toString().trimmed();
                    else if (it.value().isArray()) {
                        QStringList alts;
                        for (const auto& v : it.value().toArray()) if (v.isString()) alts << v.toString().trimmed();
                        if (!alts.isEmpty()) rangeStr = alts.join(" || ");
                    }
                    dest.insert(cid, rangeStr.isEmpty() ? QStringLiteral("*") : rangeStr);
                }
            };
            parseConstraintMap("breaks", item.envMeta.breaksConstraints);
            parseConstraintMap("conflicts", item.envMeta.conflictsConstraints);
        }
    }

    // 2. NeoForge / Forge TOML metadata (also record dual-loader if Fabric was already found!)
    auto parseTomlMeta = [&](const QString& entryName, bool isExplicitNeoForge) {
        if (!entries.contains(entryName)) return;
        const TomlDocument td = parseModsToml(entries.value(entryName));
        if (td.mods.isEmpty()) return;

        // Distinguish Forge vs NeoForge conservatively
        QString tomlLoader = isExplicitNeoForge ? "NeoForge" : "Forge";
        const auto& firstMod = td.mods.first();
        const QString firstModId = firstMod.value("modId").trimmed();

        // Check declared dependencies to verify if mods.toml targets NeoForge (1.20.4 legacy) vs Forge
        QVector<QHash<QString, QString>> allDeps;
        if (td.dependenciesByMod.contains(firstModId)) allDeps += td.dependenciesByMod.value(firstModId);
        if (td.dependenciesByMod.contains("*")) allDeps += td.dependenciesByMod.value("*");
        if (allDeps.isEmpty() && !td.dependenciesByMod.isEmpty()) {
            allDeps += td.dependenciesByMod.begin().value();
        }
        if (!isExplicitNeoForge) {
            bool hasNeoDep = false;
            bool hasForgeDep = false;
            for (const auto& depMap : allDeps) {
                const QString dId = depMap.value("modId").trimmed().toLower();
                if (dId == "neoforge") hasNeoDep = true;
                if (dId == "forge") hasForgeDep = true;
            }
            if (hasNeoDep && !hasForgeDep) tomlLoader = "NeoForge";
        }

        if (!detectedLoaders.contains(tomlLoader)) detectedLoaders << tomlLoader;

        // If Fabric wasn't already populated as primary, populate primary fields from TOML
        if (!item.hasMetadata) {
            item.hasMetadata = true;
            item.metadataSource = entryName;
            item.modId = firstModId;
            const QString disp = firstMod.value("displayName").trimmed();
            if (!disp.isEmpty()) item.displayName = disp;
            else if (!firstModId.isEmpty()) item.displayName = firstModId;

            QString ver = firstMod.value("version").trimmed();
            if (ver == "${file.jarVersion}") {
                ver = manifestVersion.isEmpty() ? QStringLiteral("NONE") : manifestVersion;
            }
            item.version = ver;
            if (!firstModId.isEmpty()) {
                item.providedModVersions.insert(firstModId.toLower(), ver);
            }
            item.description = firstMod.value("description").trimmed();
            // Forge / NeoForge root clientSideOnly & displayTest (§6):
            // Never assume Both when clientSideOnly is omitted; leave side Unknown so conservative classifier
            // uses provider metadata or flags UnknownEnvironment rather than assuming server compatibility.
            const QString cso = td.rootStrings.value("clientSideOnly").trimmed().toLower();
            if (cso == "true") {
                item.envMeta.hasTomlClientSideOnlyFlag = true;
                item.side = ModSide::Client;
            } else {
                item.side = ModSide::Unknown;
            }
            QString dispTest = firstMod.value("displayTest").trimmed();
            if (dispTest.isEmpty()) dispTest = td.rootStrings.value("displayTest").trimmed();
            item.envMeta.tomlDisplayTest = dispTest;

            QString auth = firstMod.value("authors").trimmed();
            if (auth.isEmpty()) auth = td.rootStrings.value("authors").trimmed();
            if (!auth.isEmpty()) item.authors.push_back(auth);

            item.homepageUrl = firstMod.value("displayURL").trimmed();
            if (item.homepageUrl.isEmpty()) item.homepageUrl = td.rootStrings.value("displayURL").trimmed();
            item.license = firstMod.value("license").trimmed();
            if (item.license.isEmpty()) item.license = td.rootStrings.value("license").trimmed();
            item.iconEntryPath = firstMod.value("logoFile").trimmed();
            if (item.iconEntryPath.isEmpty()) item.iconEntryPath = td.rootStrings.value("logoFile").trimmed();

            // Multiple [[mods]] in one JAR
            for (int mIdx = 1; mIdx < td.mods.size(); ++mIdx) {
                const QString extraId = td.mods[mIdx].value("modId").trimmed();
                QString extraVer = td.mods[mIdx].value("version").trimmed();
                if (extraVer == "${file.jarVersion}") extraVer = ver;
                if (!extraId.isEmpty()) recordProvided(extraId, extraVer);
            }

            // Dependencies
            for (const auto& depMap : allDeps) {
                const QString depId = depMap.value("modId").trimmed();
                if (depId.isEmpty()) continue;
                const QString typeStr = depMap.value("type").trimmed().toLower();
                const QString mandStr = depMap.value("mandatory").trimmed().toLower();
                const QString range = depMap.value("versionRange").trimmed();
                if (typeStr == "incompatible") {
                    item.envMeta.conflictsConstraints.insert(depId.toLower(), range.isEmpty() ? QStringLiteral("*") : range);
                    continue;
                }
                bool required = false;
                if (!typeStr.isEmpty()) {
                    required = (typeStr == "required");
                } else if (!mandStr.isEmpty()) {
                    required = (mandStr == "true");
                } else {
                    required = true;
                }
                const ModSide dSide = parseModSideString(depMap.value("side", "BOTH"));

                DeclaredDependency dep;
                dep.modId = depId;
                dep.versionRange = range;
                dep.required = required;
                dep.side = dSide;
                const QString lowId = depId.toLower();
                dep.isPlatformConstraint = (lowId == "minecraft" || lowId == "forge" || lowId == "neoforge" || lowId == "java");
                if (required && !dep.isPlatformConstraint) {
                    if (dSide == ModSide::Client) item.envMeta.hasClientSideRequiredDeps = true;
                    else if (dSide == ModSide::Server) item.envMeta.hasServerSideRequiredDeps = true;
                }
                if (lowId == "minecraft" && item.declaredMcVersionRange.isEmpty()) {
                    item.declaredMcVersionRange = range;
                } else if ((lowId == "forge" || lowId == "neoforge") && item.declaredLoaderRange.isEmpty()) {
                    item.declaredLoaderRange = range;
                }
                item.dependencies.push_back(dep);
            }
        }
    };

    parseTomlMeta("META-INF/neoforge.mods.toml", true);
    parseTomlMeta("META-INF/mods.toml", false);

    // 3. Legacy Forge mcmod.info
    if (!item.hasMetadata && entries.contains("mcmod.info")) {
        const auto doc = QJsonDocument::fromJson(entries.value("mcmod.info"));
        QJsonArray arr;
        if (doc.isArray()) arr = doc.array();
        else if (doc.isObject()) {
            const auto o = doc.object();
            if (o.value("modList").isArray()) arr = o.value("modList").toArray();
            else if (o.value("modlist").isArray()) arr = o.value("modlist").toArray();
        }
        if (!arr.isEmpty() && arr.first().isObject()) {
            const auto o = arr.first().toObject();
            item.hasMetadata = true;
            item.metadataSource = "mcmod.info";
            detectedLoaders << "Forge";
            item.modId = o.value("modid").toString().trimmed();
            const QString nm = o.value("name").toString().trimmed();
            if (!nm.isEmpty() && nm != "Example Mod") item.displayName = nm;
            else if (!item.modId.isEmpty()) item.displayName = item.modId;
            item.version = o.value("version").toString().trimmed();
            item.description = o.value("description").toString().trimmed();
            item.homepageUrl = o.value("url").toString().trimmed();
            item.iconEntryPath = o.value("logoFile").toString().trimmed();
            item.declaredMcVersionRange = o.value("mcversion").toString().trimmed();
            item.side = ModSide::Both;
            auto authArr = o.value("authorList").toArray();
            if (authArr.isEmpty()) authArr = o.value("authors").toArray();
            for (const auto& a : authArr) {
                const QString s = a.toString().trimmed();
                if (!s.isEmpty()) item.authors.push_back(s);
            }
            for (int k = 1; k < arr.size(); ++k) {
                const QString extraId = arr[k].toObject().value("modid").toString().trimmed();
                if (!extraId.isEmpty() && !item.additionalModIds.contains(extraId)) {
                    item.additionalModIds.push_back(extraId);
                }
            }
        }
    }

    // 4. Quilt metadata fallback (if no Fabric/Forge/NeoForge metadata)
    if (!item.hasMetadata && entries.contains("quilt.mod.json")) {
        const auto doc = QJsonDocument::fromJson(entries.value("quilt.mod.json"));
        if (doc.isObject()) {
            const auto ql = doc.object().value("quilt_loader").toObject();
            const auto md = ql.value("metadata").toObject();
            item.hasMetadata = true;
            item.metadataSource = "quilt.mod.json";
            detectedLoaders << "Quilt";
            item.modId = ql.value("id").toString().trimmed();
            item.version = ql.value("version").toString().trimmed();
            item.displayName = md.value("name").toString(item.modId).trimmed();
            item.description = md.value("description").toString().trimmed();
            item.side = ModSide::Both;
        }
    }

    // 5. Library-only JAR detection (FMLModType in MANIFEST.MF)
    if (!item.hasMetadata && !manifest.isEmpty()) {
        const QString fmlType = manifest.value("fmlmodtype").trimmed().toUpper();
        if (fmlType == "LIBRARY" || fmlType == "GAMELIBRARY" || fmlType == "LANGPROVIDER") {
            item.isLibraryOnly = true;
            item.detectedLoader = "Library";
            item.metadataSource = "META-INF/MANIFEST.MF";
            if (!manifestVersion.isEmpty()) item.version = manifestVersion;
            const QString autoMod = manifest.value("automatic-module-name").trimmed();
            if (!autoMod.isEmpty()) item.modId = autoMod;
        }
    }

    // 6. Bounded in-memory inspection of nested Jar-in-Jar dependencies (Fabric "jars" & Forge/NeoForge JarJar)
    //    Never writes temp files and never executes archive code; reads only mod manifests from nested JARs.
    {
        QStringList allNestedJars = nestedFabricJarPaths;
        for (const QString& fj : nestedForgeJarPaths) {
            if (!allNestedJars.contains(fj) && allNestedJars.size() < 128) allNestedJars.push_back(fj);
        }
        if (!allNestedJars.isEmpty()) {
            const auto nestedBytesMap = ContentArchiveReader::readZipEntriesBatch(
                absolutePath, allNestedJars, 16LL * 1024 * 1024);
            const QStringList nestedMetaNames = {
                "fabric.mod.json",
                "META-INF/neoforge.mods.toml",
                "META-INF/mods.toml",
                "META-INF/MANIFEST.MF"
            };
            for (auto it = nestedBytesMap.constBegin(); it != nestedBytesMap.constEnd(); ++it) {
                const auto nestedEntries = ContentArchiveReader::readZipEntriesFromMemory(
                    it.value(), nestedMetaNames, 1LL * 1024 * 1024);
                if (nestedEntries.contains("fabric.mod.json")) {
                    QJsonParseError npe;
                    const auto ndoc = parseLenientJson(nestedEntries.value("fabric.mod.json"), &npe);
                    if (npe.error == QJsonParseError::NoError && ndoc.isObject()) {
                        const auto nobj = ndoc.object();
                        const QString nid = nobj.value("id").toString().trimmed();
                        const QString nver = nobj.value("version").toString().trimmed();
                        if (!nid.isEmpty()) {
                            recordProvided(nid, nver);
                            const QString lnid = nid.toLower();
                            if (!item.envMeta.embeddedModIds.contains(lnid)) item.envMeta.embeddedModIds << lnid;
                        }
                        if (nobj.contains("provides") && nobj.value("provides").isArray()) {
                            for (const auto& pv : nobj.value("provides").toArray()) {
                                const QString pid = pv.isString() ? pv.toString().trimmed()
                                                                  : pv.toObject().value("id").toString().trimmed();
                                if (!pid.isEmpty()) {
                                    recordProvided(pid, nver);
                                    const QString lpid = pid.toLower();
                                    if (!item.envMeta.embeddedModIds.contains(lpid)) item.envMeta.embeddedModIds << lpid;
                                }
                            }
                        }
                    }
                }
                for (const QString& tomlEntry : {QStringLiteral("META-INF/neoforge.mods.toml"), QStringLiteral("META-INF/mods.toml")}) {
                    if (!nestedEntries.contains(tomlEntry)) continue;
                    const auto ntd = parseModsToml(nestedEntries.value(tomlEntry));
                    QString nManifestVer;
                    if (nestedEntries.contains("META-INF/MANIFEST.MF")) {
                        const auto nmf = parseManifestMf(nestedEntries.value("META-INF/MANIFEST.MF"));
                        nManifestVer = nmf.value("implementation-version");
                        if (nManifestVer.isEmpty()) nManifestVer = nmf.value("specification-version");
                    }
                    for (const auto& nm : ntd.mods) {
                        const QString nid = nm.value("modId").trimmed();
                        QString nver = nm.value("version").trimmed();
                        if (nver == "${file.jarVersion}") nver = nManifestVer;
                        if (!nid.isEmpty()) {
                            recordProvided(nid, nver);
                            const QString lnid = nid.toLower();
                            if (!item.envMeta.embeddedModIds.contains(lnid)) item.envMeta.embeddedModIds << lnid;
                        }
                    }
                }
            }
        }
    }

    if (!detectedLoaders.isEmpty()) {
        item.detectedLoader = detectedLoaders.join(" / ");
    }

    if (item.version.isEmpty() && !manifestVersion.isEmpty()) {
        item.version = manifestVersion;
    }
    if (item.displayName.isEmpty()) {
        item.displayName = cleanStemFromFileName(item.fileName);
    }
    item.iconColor = deterministicAccentColor(item.modId.isEmpty() ? item.displayName : item.modId);

    // Extract & cache icon if declared inside archive
    if (!item.iconEntryPath.isEmpty() && !iconCacheDir.isEmpty()) {
        const auto iconRes = ContentArchiveReader::readZipEntry(absolutePath, item.iconEntryPath, 2LL * 1024 * 1024);
        if (iconRes.ok && !iconRes.data.isEmpty()) {
            item.iconCachePath = cacheIconBytes(iconRes.data, iconCacheDir);
        }
    }

    return item;
}

InstalledContentItem ContentMetadataParser::parsePackItem(const QString& profileId,
                                                          const QString& gameDir,
                                                          LocalContentType type,
                                                          const QString& absolutePath,
                                                          const QString& worldFolder,
                                                          const QString& iconCacheDir) {
    InstalledContentItem item;
    const QFileInfo fi(absolutePath);
    item.profileId = profileId;
    item.type = type;
    item.worldFolder = worldFolder;
    item.fileName = fi.fileName();
    item.relativePath = QDir(gameDir).relativeFilePath(fi.absoluteFilePath());
    item.id = item.relativePath;
    item.absolutePath = fi.absoluteFilePath();
    item.isDirectory = fi.isDir();
    item.enabled = !item.fileName.endsWith(".disabled", Qt::CaseInsensitive);
    item.supportsEnableToggle = false; // Packs are activated in-game by Minecraft; launcher manages installation
    item.displayName = cleanStemFromFileName(item.fileName);
    item.iconColor = deterministicAccentColor(item.displayName);
    item.sourceLabel = "Local file";
    item.metadataSource = "File Only";
    item.mtimeMs = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;
    item.lastModifiedText = fi.exists() ? fi.lastModified().toString("yyyy-MM-dd HH:mm") : "";

    if (fi.isDir()) {
        int visited = 0;
        item.fileSizeBytes = computeDirectorySizeBounded(fi.absoluteFilePath(), &visited, 10000);
        item.sizeText = formatByteSize(item.fileSizeBytes) + " (Folder)";
    } else {
        item.fileSizeBytes = fi.exists() ? fi.size() : 0;
        item.sizeText = formatByteSize(item.fileSizeBytes);
    }

    if (!fi.exists() || fi.isSymLink()) return item;

    QByteArray mcmetaBytes;
    if (fi.isDir()) {
        QFile mf(fi.absoluteFilePath() + "/pack.mcmeta");
        if (mf.exists() && mf.size() <= 1024 * 1024 && mf.open(QIODevice::ReadOnly)) {
            mcmetaBytes = mf.readAll();
            mf.close();
        }
        const QString directIcon = fi.absoluteFilePath() + "/pack.png";
        if (QFileInfo::exists(directIcon) && !QFileInfo(directIcon).isSymLink()) {
            item.iconEntryPath = "pack.png";
            item.iconCachePath = directIcon;
        }
    } else if (fi.isFile() && item.fileName.endsWith(".zip", Qt::CaseInsensitive)) {
        const auto batch = ContentArchiveReader::readZipEntriesBatch(
            absolutePath, {"pack.mcmeta", "pack.png"}, 2LL * 1024 * 1024);
        if (batch.contains("pack.mcmeta")) {
            mcmetaBytes = batch.value("pack.mcmeta");
        }
        if (batch.contains("pack.png") && !iconCacheDir.isEmpty()) {
            item.iconEntryPath = "pack.png";
            item.iconCachePath = cacheIconBytes(batch.value("pack.png"), iconCacheDir);
        }
    }

    if (!mcmetaBytes.isEmpty()) {
        // Strip UTF-8 BOM if present
        if (mcmetaBytes.startsWith("\xEF\xBB\xBF")) mcmetaBytes.remove(0, 3);
        QJsonParseError pe;
        const auto doc = QJsonDocument::fromJson(mcmetaBytes, &pe);
        if (pe.error == QJsonParseError::NoError && doc.isObject() && doc.object().value("pack").isObject()) {
            const auto packObj = doc.object().value("pack").toObject();
            item.hasMetadata = true;
            item.metadataSource = "pack.mcmeta";
            if (packObj.contains("pack_format")) {
                item.packFormat = packObj.value("pack_format").toInt(-1);
            }
            // supported_formats can be int, [min, max], or {"min_inclusive": x, "max_inclusive": y}
            if (packObj.contains("supported_formats")) {
                const auto sf = packObj.value("supported_formats");
                if (sf.isDouble()) {
                    item.supportedFormatMin = sf.toInt(-1);
                    item.supportedFormatMax = item.supportedFormatMin;
                } else if (sf.isArray() && sf.toArray().size() >= 2) {
                    item.supportedFormatMin = sf.toArray().at(0).toInt(-1);
                    item.supportedFormatMax = sf.toArray().at(1).toInt(-1);
                } else if (sf.isObject()) {
                    const auto sfo = sf.toObject();
                    item.supportedFormatMin = sfo.value("min_inclusive").toInt(-1);
                    item.supportedFormatMax = sfo.value("max_inclusive").toInt(-1);
                }
            }
            // Newer 1.21.9+ min_format / max_format
            auto readFmtField = [](const QJsonValue& v) -> int {
                if (v.isDouble()) return v.toInt(-1);
                if (v.isArray() && !v.toArray().isEmpty()) return v.toArray().at(0).toInt(-1);
                return -1;
            };
            if (packObj.contains("min_format")) {
                const int mf = readFmtField(packObj.value("min_format"));
                if (mf >= 0) item.supportedFormatMin = mf;
            }
            if (packObj.contains("max_format")) {
                const int xf = readFmtField(packObj.value("max_format"));
                if (xf >= 0) item.supportedFormatMax = xf;
            }
            if (item.packFormat < 0 && item.supportedFormatMin >= 0) {
                item.packFormat = item.supportedFormatMin;
            }

            item.description = extractPlainTextFromJsonComponent(packObj.value("description"));
            item.packFormatSummary = packFormatDescription(type, item.packFormat, item.supportedFormatMin, item.supportedFormatMax);
            item.version = item.packFormatSummary;
        }
    }

    if (item.version.isEmpty()) {
        item.version = (type == LocalContentType::TexturePack) ? "Legacy Pack" : "Local";
    }

    return item;
}

InstalledContentItem ContentMetadataParser::parseShaderPackItem(const QString& profileId,
                                                                const QString& gameDir,
                                                                const QString& absolutePath) {
    InstalledContentItem item;
    const QFileInfo fi(absolutePath);
    item.profileId = profileId;
    item.type = LocalContentType::ShaderPack;
    item.fileName = fi.fileName();
    item.relativePath = QDir(gameDir).relativeFilePath(fi.absoluteFilePath());
    item.id = item.relativePath;
    item.absolutePath = fi.absoluteFilePath();
    item.isDirectory = fi.isDir();
    item.enabled = true;
    item.supportsEnableToggle = false;
    item.displayName = cleanStemFromFileName(item.fileName);
    item.version = "Shader Pack";
    item.iconColor = deterministicAccentColor(item.displayName);
    item.sourceLabel = "Local file";
    item.metadataSource = fi.isDir() ? "Shader Folder" : "Shader Archive";
    item.mtimeMs = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;
    item.lastModifiedText = fi.exists() ? fi.lastModified().toString("yyyy-MM-dd HH:mm") : "";

    if (fi.isDir()) {
        int visited = 0;
        item.fileSizeBytes = computeDirectorySizeBounded(fi.absoluteFilePath(), &visited, 10000);
        item.sizeText = formatByteSize(item.fileSizeBytes) + " (Folder)";
        const bool hasShadersDir = QDir(fi.absoluteFilePath() + "/shaders").exists();
        item.hasMetadata = hasShadersDir;
        item.description = hasShadersDir
            ? "Installed shader pack folder (contains shaders/). Requires Iris/Oculus and in-game selection."
            : "Local folder in shaderpacks/. Requires Iris/Oculus and in-game selection.";
    } else {
        item.fileSizeBytes = fi.exists() ? fi.size() : 0;
        item.sizeText = formatByteSize(item.fileSizeBytes);
        bool hasShadersEntry = false;
        if (fi.exists() && fi.isFile() && item.fileName.endsWith(".zip", Qt::CaseInsensitive)) {
            const QStringList entries = ContentArchiveReader::listZipEntries(absolutePath, 256);
            for (const QString& e : entries) {
                if (e.contains("shaders/", Qt::CaseInsensitive)) {
                    hasShadersEntry = true;
                    break;
                }
            }
        }
        item.hasMetadata = hasShadersEntry;
        item.description = hasShadersEntry
            ? "Installed shader pack archive. Requires a shader mod (Iris / Oculus) and activation in Video Settings."
            : "Local archive in shaderpacks/. Shader rendering requires Iris/Oculus and in-game activation.";
    }

    item.compatStatus = LocalCompatStatus::UnknownCompatibility;
    item.compatSummary = "Installed locally (requires Iris/Oculus & in-game activation)";
    return item;
}

int ContentMetadataParser::compareVersions(const QString& a, const QString& b) {
    QString preA, preB;
    bool dashA = false, dashB = false;
    const auto pa = parseNumericVersionParts(a, &preA, &dashA);
    const auto pb = parseNumericVersionParts(b, &preB, &dashB);
    const int n = qMax(pa.size(), pb.size());
    for (int i = 0; i < n; ++i) {
        const int va = (i < pa.size()) ? pa[i] : 0;
        const int vb = (i < pb.size()) ? pb[i] : 0;
        if (va != vb) return (va < vb) ? -1 : 1;
    }
    // Release (no '-') > any pre-release ('-rc.1') > bare trailing '-' lower bound (e.g., Fabric '~26.3-')
    if (!dashA && dashB) return 1;
    if (dashA && !dashB) return -1;
    if (!dashA && !dashB) return 0;
    if (preA.isEmpty() && !preB.isEmpty()) return -1;
    if (!preA.isEmpty() && preB.isEmpty()) return 1;
    return preA.compare(preB, Qt::CaseInsensitive);
}

bool ContentMetadataParser::matchesFabricVersionRange(const QString& actualVersion, const QString& rangeExpr) {
    const QString expr = rangeExpr.trimmed();
    if (expr.isEmpty() || expr == "*") return true;

    // OR alternatives separated by "||"
    const QStringList orGroups = expr.split("||");
    for (const QString& grp : orGroups) {
        const QString trimmedGrp = grp.trimmed();
        if (trimmedGrp.isEmpty()) continue;
        // AND predicates separated by whitespace
        const QStringList andPreds = trimmedGrp.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        bool allOk = true;
        for (const QString& p : andPreds) {
            if (!evalSingleFabricPredicate(actualVersion, p)) {
                allOk = false;
                break;
            }
        }
        if (allOk) return true;
    }
    return false;
}

bool ContentMetadataParser::matchesMavenVersionRange(const QString& actualVersion, const QString& rangeExpr) {
    const QString expr = rangeExpr.trimmed();
    if (expr.isEmpty() || expr == "*") return true;

    // Split multi-interval expressions like "[1.20.1,1.20.2),[1.21,1.21.4]" on commas OUTSIDE brackets
    QStringList intervals;
    int depth = 0;
    int start = 0;
    for (int i = 0; i < expr.size(); ++i) {
        const QChar c = expr[i];
        if (c == '[' || c == '(') ++depth;
        else if (c == ']' || c == ')') depth = qMax(0, depth - 1);
        else if (c == ',' && depth == 0) {
            intervals << expr.mid(start, i - start).trimmed();
            start = i + 1;
        }
    }
    intervals << expr.mid(start).trimmed();

    for (const QString& iv : intervals) {
        if (!iv.isEmpty() && evalSingleMavenInterval(actualVersion, iv)) return true;
    }
    return false;
}

void ContentMetadataParser::analyzeModsCompatibility(const GameProfile& profile,
                                                     QVector<InstalledContentItem>& mods) {
    // Build maps of enabled and disabled mod IDs (including multi-mod / provides / nested Jar-in-Jar IDs & versions)
    QHash<QString, QVector<int>> enabledPrimaryIds;
    QSet<QString> enabledProvidedIds;
    QHash<QString, QString> enabledProvidedVersions;   // lowerId -> best known installed version
    QSet<QString> disabledProvidedIds;
    QHash<QString, QString> disabledProvidedVersions;  // lowerId -> disabled installed version

    // Built-in platform & loader runtime IDs always present for this profile
    enabledProvidedIds.insert("minecraft");
    enabledProvidedVersions.insert("minecraft", profile.mcVersion);
    enabledProvidedIds.insert("java");
    if (profile.loader == LoaderType::Fabric) {
        enabledProvidedIds.insert("fabricloader");
        enabledProvidedIds.insert("fabric-loader");
        if (!profile.loaderVersion.trimmed().isEmpty()) {
            enabledProvidedVersions.insert("fabricloader", profile.loaderVersion.trimmed());
            enabledProvidedVersions.insert("fabric-loader", profile.loaderVersion.trimmed());
        }
        // Fabric Loader >= 0.15.0 bundles MixinExtras built-in on the classpath (e.g., Lithium depends on mixinextras)
        if (profile.loaderVersion.trimmed().isEmpty()
            || compareVersions(profile.loaderVersion.trimmed(), "0.15.0") >= 0) {
            enabledProvidedIds.insert("mixinextras");
        }
    } else if (profile.loader == LoaderType::Forge) {
        for (const char* builtIn : {"forge", "fmlcore", "javafmllanguage", "lowcodelanguage", "mclanguage"}) {
            enabledProvidedIds.insert(QString::fromLatin1(builtIn));
        }
        if (!profile.loaderVersion.trimmed().isEmpty()) {
            enabledProvidedVersions.insert("forge", profile.loaderVersion.trimmed());
        }
    } else if (profile.loader == LoaderType::NeoForge) {
        for (const char* builtIn : {"neoforge", "fmlcore", "javafmllanguage", "lowcodelanguage", "mclanguage", "mixinextras"}) {
            enabledProvidedIds.insert(QString::fromLatin1(builtIn));
        }
        if (!profile.loaderVersion.trimmed().isEmpty()) {
            enabledProvidedVersions.insert("neoforge", profile.loaderVersion.trimmed());
        }
    }

    auto registerVersion = [](QHash<QString, QString>& map, const QString& lowId, const QString& ver) {
        if (lowId.isEmpty()) return;
        const QString v = ver.trimmed();
        if (!map.contains(lowId) || (map.value(lowId).isEmpty() && !v.isEmpty())) {
            map.insert(lowId, v);
        }
    };

    for (int i = 0; i < mods.size(); ++i) {
        const auto& m = mods[i];
        const QString primaryId = m.modId.trimmed().toLower();
        if (m.enabled) {
            if (!primaryId.isEmpty() && !m.isLibraryOnly) {
                enabledPrimaryIds[primaryId].push_back(i);
                enabledProvidedIds.insert(primaryId);
                registerVersion(enabledProvidedVersions, primaryId, m.version);
            }
            for (const QString& extra : m.additionalModIds) {
                const QString low = extra.trimmed().toLower();
                if (!low.isEmpty()) {
                    enabledProvidedIds.insert(low);
                    registerVersion(enabledProvidedVersions, low, m.providedModVersions.value(low));
                }
            }
            for (auto it = m.providedModVersions.constBegin(); it != m.providedModVersions.constEnd(); ++it) {
                if (!it.key().isEmpty()) {
                    enabledProvidedIds.insert(it.key());
                    registerVersion(enabledProvidedVersions, it.key(), it.value());
                }
            }
            // Fabric API provides both "fabric-api" and legacy "fabric" plus "fabric-*" sub-modules
            if (primaryId == "fabric-api" || primaryId == "fabric") {
                enabledProvidedIds.insert("fabric-api");
                enabledProvidedIds.insert("fabric");
                registerVersion(enabledProvidedVersions, "fabric-api", m.version);
                registerVersion(enabledProvidedVersions, "fabric", m.version);
            }
        } else {
            if (!primaryId.isEmpty()) {
                disabledProvidedIds.insert(primaryId);
                registerVersion(disabledProvidedVersions, primaryId, m.version);
            }
            for (const QString& extra : m.additionalModIds) {
                const QString low = extra.trimmed().toLower();
                if (!low.isEmpty()) {
                    disabledProvidedIds.insert(low);
                    registerVersion(disabledProvidedVersions, low, m.providedModVersions.value(low));
                }
            }
            for (auto it = m.providedModVersions.constBegin(); it != m.providedModVersions.constEnd(); ++it) {
                if (!it.key().isEmpty()) {
                    disabledProvidedIds.insert(it.key());
                    registerVersion(disabledProvidedVersions, it.key(), it.value());
                }
            }
            if (primaryId == "fabric-api" || primaryId == "fabric") {
                disabledProvidedIds.insert("fabric-api");
                disabledProvidedIds.insert("fabric");
                registerVersion(disabledProvidedVersions, "fabric-api", m.version);
                registerVersion(disabledProvidedVersions, "fabric", m.version);
            }
        }
    }

    const QString profLoaderStr = loaderName(profile.loader);

    for (int i = 0; i < mods.size(); ++i) {
        auto& m = mods[i];
        m.compatDetails.clear();
        m.missingDepIds.clear();
        m.disabledDepIds.clear();
        m.duplicateConflictFile.clear();

        if (m.isLibraryOnly) {
            m.compatStatus = LocalCompatStatus::UnknownCompatibility;
            m.compatSummary = "Library JAR (no mod entry)";
            m.compatDetails << "Detected FML library/provider manifest without mod descriptor.";
            continue;
        }

        if (!m.hasMetadata) {
            m.compatStatus = LocalCompatStatus::UnknownCompatibility;
            m.compatSummary = "Unknown Compatibility (no metadata)";
            m.compatDetails << "No fabric.mod.json, mods.toml, neoforge.mods.toml, or mcmod.info found in archive.";
            continue;
        }

        const QString primaryId = m.modId.trimmed().toLower();
        const QStringList modLoaders = m.detectedLoader.split(" / ", Qt::SkipEmptyParts);
        const QString declLabel = m.displayName.isEmpty() ? m.fileName : m.displayName;

        // 1. Loader compatibility (strictly distinguishes Forge vs NeoForge vs Fabric vs Vanilla)
        bool loaderExplicitlyIncompatible = false;
        if (profile.loader == LoaderType::Vanilla) {
            loaderExplicitlyIncompatible = true;
            m.compatDetails << QString("Profile uses Vanilla %1, which does not load %2 mods.")
                                   .arg(profile.mcVersion, m.detectedLoader);
        } else if (!modLoaders.isEmpty() && !modLoaders.contains(profLoaderStr)) {
            loaderExplicitlyIncompatible = true;
            m.compatDetails << QString("Mod targets %1, but this profile uses %2.")
                                   .arg(m.detectedLoader, profLoaderStr);
        }

        // 2. Declared Minecraft version range compatibility
        bool mcExplicitlyIncompatible = false;
        if (!m.declaredMcVersionRange.isEmpty() && isRecognizableReleaseMcVersion(profile.mcVersion)) {
            bool matches = true;
            if (m.metadataSource == "fabric.mod.json") {
                matches = matchesFabricVersionRange(profile.mcVersion, m.declaredMcVersionRange);
            } else if (m.metadataSource == "META-INF/mods.toml" || m.metadataSource == "META-INF/neoforge.mods.toml") {
                matches = matchesMavenVersionRange(profile.mcVersion, m.declaredMcVersionRange);
            } else if (m.metadataSource == "mcmod.info") {
                if (isRecognizableReleaseMcVersion(m.declaredMcVersionRange)) {
                    matches = (compareVersions(profile.mcVersion, m.declaredMcVersionRange) == 0);
                }
            }
            if (!matches) {
                mcExplicitlyIncompatible = true;
                m.compatDetails << QString("Mod '%1' declares Minecraft %2, but profile is Minecraft %3.")
                                       .arg(declLabel, m.declaredMcVersionRange, profile.mcVersion);
            }
        }

        // 2b. Declared loader version range check (when profile loaderVersion is known & concrete)
        bool loaderVerIncompatible = false;
        if (!loaderExplicitlyIncompatible && !m.declaredLoaderRange.isEmpty()
            && isParseableConcreteVersion(profile.loaderVersion)) {
            bool matchesLoader = true;
            if (m.metadataSource == "fabric.mod.json") {
                matchesLoader = matchesFabricVersionRange(profile.loaderVersion, m.declaredLoaderRange);
            } else if (m.metadataSource == "META-INF/mods.toml" || m.metadataSource == "META-INF/neoforge.mods.toml") {
                matchesLoader = matchesMavenVersionRange(profile.loaderVersion, m.declaredLoaderRange);
            }
            if (!matchesLoader) {
                loaderVerIncompatible = true;
                m.compatDetails << QString("Mod '%1' requires %2 %3, but profile uses %2 %4.")
                                       .arg(declLabel, profLoaderStr, m.declaredLoaderRange, profile.loaderVersion);
            }
        }

        if (loaderExplicitlyIncompatible || mcExplicitlyIncompatible || loaderVerIncompatible) {
            m.compatStatus = LocalCompatStatus::Incompatible;
            if (loaderExplicitlyIncompatible) {
                m.compatSummary = QString("Incompatible loader (%1 mod on %2)").arg(m.detectedLoader, profLoaderStr);
            } else if (mcExplicitlyIncompatible) {
                m.compatSummary = QString("Incompatible MC version (requires %1)").arg(m.declaredMcVersionRange);
            } else {
                m.compatSummary = QString("Incompatible %1 version (requires %2)").arg(profLoaderStr, m.declaredLoaderRange);
            }
            continue;
        }

        // 3. Duplicate enabled mod ID check
        if (m.enabled && !primaryId.isEmpty() && enabledPrimaryIds.value(primaryId).size() > 1) {
            m.compatStatus = LocalCompatStatus::DuplicateModId;
            for (int otherIdx : enabledPrimaryIds.value(primaryId)) {
                if (otherIdx != i) {
                    m.duplicateConflictFile = mods[otherIdx].fileName;
                    break;
                }
            }
            m.compatSummary = QString("Duplicate Mod ID '%1'").arg(m.modId);
            m.compatDetails << QString("Mod ID '%1' is also provided by '%2'.")
                                   .arg(m.modId, m.duplicateConflictFile);
            continue;
        }

        // 4. Required dependencies check (only for enabled mods; disabled mods aren't blocking launch)
        QStringList detailedMissingNotes;
        QStringList detailedDisabledNotes;
        if (m.enabled) {
            for (const auto& dep : m.dependencies) {
                if (!dep.required || dep.isPlatformConstraint) continue;
                const QString depLow = dep.modId.trimmed().toLower();
                if (depLow.isEmpty()) continue;

                const QString reqRange = dep.versionRange.trimmed().isEmpty() ? QStringLiteral("*") : dep.versionRange.trimmed();
                const bool directlyProvided = enabledProvidedIds.contains(depLow);
                const bool viaFabricApiSubmodule = !directlyProvided && depLow.startsWith("fabric-") && enabledProvidedIds.contains("fabric-api");

                if (directlyProvided || viaFabricApiSubmodule) {
                    // Check declared version range when we have an explicit parseable installed version for depLow
                    const QString detectedVer = directlyProvided ? enabledProvidedVersions.value(depLow) : QString();
                    if (reqRange != "*" && isParseableConcreteVersion(detectedVer)) {
                        bool verOk = true;
                        if (m.metadataSource == "fabric.mod.json") {
                            verOk = matchesFabricVersionRange(detectedVer, reqRange);
                        } else if (m.metadataSource == "META-INF/mods.toml" || m.metadataSource == "META-INF/neoforge.mods.toml") {
                            verOk = matchesMavenVersionRange(detectedVer, reqRange);
                        }
                        if (!verOk) {
                            if (!m.missingDepIds.contains(dep.modId)) m.missingDepIds.push_back(dep.modId);
                            detailedMissingNotes << QString("%1 requires '%2' (%3); detected installed version '%4' does not satisfy range.")
                                                        .arg(declLabel, dep.modId, reqRange, detectedVer);
                        }
                    }
                    continue;
                }

                if (disabledProvidedIds.contains(depLow) ||
                    (depLow.startsWith("fabric-") && disabledProvidedIds.contains("fabric-api"))) {
                    if (!m.disabledDepIds.contains(dep.modId)) m.disabledDepIds.push_back(dep.modId);
                    const QString disVer = disabledProvidedVersions.value(depLow);
                    detailedDisabledNotes << QString("%1 requires '%2' (%3); detected installed version %4 is currently disabled.")
                                                 .arg(declLabel, dep.modId, reqRange,
                                                      disVer.isEmpty() ? QStringLiteral("(unknown)") : ("'" + disVer + "'"));
                } else {
                    if (!m.missingDepIds.contains(dep.modId)) m.missingDepIds.push_back(dep.modId);
                    detailedMissingNotes << QString("%1 requires '%2' (%3); no enabled or embedded mod provides '%2'.")
                                                .arg(declLabel, dep.modId, reqRange);
                }
            }
        }

        if (!m.disabledDepIds.isEmpty()) {
            m.compatStatus = LocalCompatStatus::DisabledDependency;
            m.compatSummary = QString("Disabled dependency: %1").arg(m.disabledDepIds.join(", "));
            m.compatDetails = detailedDisabledNotes;
            continue;
        }

        if (!m.missingDepIds.isEmpty()) {
            m.compatStatus = LocalCompatStatus::MissingDependency;
            m.compatSummary = QString("Missing dependency: %1").arg(m.missingDepIds.join(", "));
            m.compatDetails = detailedMissingNotes;
            continue;
        }

        // 5. Compatible!
        m.compatStatus = LocalCompatStatus::Compatible;
        m.compatSummary = m.declaredMcVersionRange.isEmpty()
            ? QString("Compatible (%1)").arg(profLoaderStr)
            : QString("Compatible (%1 • MC %2)").arg(profLoaderStr, m.declaredMcVersionRange);
    }
}

QString ContentMetadataParser::packFormatDescription(LocalContentType type, int packFormat, int minFmt, int maxFmt) {
    if (minFmt >= 0 && maxFmt >= 0 && minFmt != maxFmt) {
        const QString minLbl = lookupFormatLabel(type, minFmt);
        const QString maxLbl = lookupFormatLabel(type, maxFmt);
        if (!minLbl.isEmpty() && !maxLbl.isEmpty()) {
            return QString("Formats %1–%2 (MC %3 to %4)").arg(minFmt).arg(maxFmt).arg(minLbl, maxLbl);
        }
        return QString("Formats %1–%2").arg(minFmt).arg(maxFmt);
    }
    if (packFormat >= 0) {
        const QString lbl = lookupFormatLabel(type, packFormat);
        return lbl.isEmpty() ? QString("Format %1").arg(packFormat)
                             : QString("Format %1 (MC %2)").arg(packFormat).arg(lbl);
    }
    return "Local Pack";
}

void ContentMetadataParser::analyzePackCompatibility(const GameProfile& profile,
                                                     InstalledContentItem& pack) {
    pack.compatDetails.clear();
    if (pack.type == LocalContentType::ShaderPack) {
        pack.compatStatus = LocalCompatStatus::UnknownCompatibility;
        pack.compatSummary = "Installed locally (requires Iris/Oculus & in-game activation)";
        return;
    }
    if (pack.type == LocalContentType::TexturePack) {
        pack.compatStatus = LocalCompatStatus::UnknownCompatibility;
        pack.compatSummary = "Legacy texture pack (pre-1.6 format)";
        return;
    }

    if (!pack.hasMetadata || pack.packFormat < 0) {
        pack.compatStatus = LocalCompatStatus::UnknownCompatibility;
        pack.compatSummary = "Unknown Compatibility (no pack.mcmeta)";
        return;
    }

    const int expected = expectedPackFormatForMc(pack.type, profile.mcVersion);
    if (expected < 0) {
        pack.compatStatus = LocalCompatStatus::UnknownCompatibility;
        pack.compatSummary = pack.packFormatSummary;
        return;
    }

    const int lo = (pack.supportedFormatMin >= 0) ? pack.supportedFormatMin : pack.packFormat;
    const int hi = (pack.supportedFormatMax >= 0) ? pack.supportedFormatMax : pack.packFormat;
    if (expected >= lo && expected <= hi) {
        pack.compatStatus = LocalCompatStatus::Compatible;
        pack.compatSummary = QString("Compatible (%1)").arg(pack.packFormatSummary);
    } else {
        pack.compatStatus = LocalCompatStatus::Incompatible;
        pack.compatSummary = QString("Format mismatch (%1; MC %2 expects %3)")
                                 .arg(pack.packFormatSummary, profile.mcVersion)
                                 .arg(expected);
        pack.compatDetails << QString("Pack declares format %1, whereas Minecraft %2 uses format %3. "
                                      "Minecraft may warn when activating it in-game.")
                                  .arg(pack.packFormatSummary, profile.mcVersion)
                                  .arg(expected);
    }
}

} // namespace hiko
