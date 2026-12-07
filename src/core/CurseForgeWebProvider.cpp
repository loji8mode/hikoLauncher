#include "CurseForgeWebProvider.h"

#include "DataPaths.h"

#include <QRegularExpression>
#include <QUrlQuery>

#include <libxml/HTMLparser.h>
#include <libxml/tree.h>

#include <memory>

namespace hiko {

namespace {

struct XmlDocDeleter {
    void operator()(xmlDocPtr doc) const {
        if (doc) xmlFreeDoc(doc);
    }
};
using UniqueHtmlDoc = std::unique_ptr<xmlDoc, XmlDocDeleter>;

struct XmlStrDeleter {
    void operator()(xmlChar* p) const {
        if (p) xmlFree(p);
    }
};
using UniqueXmlStr = std::unique_ptr<xmlChar, XmlStrDeleter>;

QString xmlToQString(const xmlChar* s) {
    if (!s) return {};
    return QString::fromUtf8(reinterpret_cast<const char*>(s));
}

QString attrValue(const xmlNode* node, const char* attrName) {
    if (!node || !attrName) return {};
    UniqueXmlStr val(xmlGetProp(node, reinterpret_cast<const xmlChar*>(attrName)));
    return xmlToQString(val.get()).trimmed();
}

bool tagEquals(const xmlNode* node, const char* name) {
    if (!node || node->type != XML_ELEMENT_NODE || !node->name || !name) return false;
    return xmlStrcasecmp(node->name, reinterpret_cast<const xmlChar*>(name)) == 0;
}

bool hasClassToken(const xmlNode* node, const QString& token) {
    const QString cls = attrValue(node, "class");
    if (cls.isEmpty()) return false;
    const QStringList parts = cls.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
    for (const QString& p : parts) {
        if (p.compare(token, Qt::CaseInsensitive) == 0) return true;
    }
    return false;
}

bool isDangerousTag(const xmlNode* node) {
    return tagEquals(node, "script") || tagEquals(node, "style") ||
           tagEquals(node, "iframe") || tagEquals(node, "object") ||
           tagEquals(node, "embed")  || tagEquals(node, "svg") ||
           tagEquals(node, "noscript") || tagEquals(node, "template");
}

UniqueHtmlDoc parseBoundedHtml(const QByteArray& rawHtml, int maxBytes) {
    if (rawHtml.isEmpty()) return nullptr;
    const int capped = qMin<int>(rawHtml.size(), qMax(1024, maxBytes));
    const int opts = HTML_PARSE_RECOVER | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING |
                     HTML_PARSE_NONET | HTML_PARSE_NODEFDTD;
    return UniqueHtmlDoc(htmlReadMemory(rawHtml.constData(), capped, "about:blank", "UTF-8", opts));
}

void collectPlainText(const xmlNode* node, QString& out, int& visited, int depth) {
    if (!node || visited >= CurseForgeWebProvider::kMaxDomNodes || depth > CurseForgeWebProvider::kMaxDomDepth) {
        return;
    }
    for (const xmlNode* cur = node; cur != nullptr; cur = cur->next) {
        if (++visited >= CurseForgeWebProvider::kMaxDomNodes) return;
        if (cur->type == XML_TEXT_NODE || cur->type == XML_CDATA_SECTION_NODE) {
            QString txt = xmlToQString(cur->content);
            txt.replace(QChar(0x00A0), QChar(' '));
            out.append(txt);
            continue;
        }
        if (cur->type != XML_ELEMENT_NODE) continue;
        if (isDangerousTag(cur)) continue;

        if (tagEquals(cur, "br")) {
            out.append('\n');
            continue;
        }
        const bool isBlock = tagEquals(cur, "p") || tagEquals(cur, "div") ||
                             tagEquals(cur, "section") || tagEquals(cur, "article") ||
                             tagEquals(cur, "blockquote") || tagEquals(cur, "pre") ||
                             tagEquals(cur, "tr") || tagEquals(cur, "h1") ||
                             tagEquals(cur, "h2") || tagEquals(cur, "h3") ||
                             tagEquals(cur, "h4") || tagEquals(cur, "h5") || tagEquals(cur, "h6");
        const bool isListItem = tagEquals(cur, "li");

        if (isListItem) {
            if (!out.isEmpty() && !out.endsWith('\n')) out.append('\n');
            out.append("• ");
        } else if (isBlock && !out.isEmpty() && !out.endsWith('\n')) {
            out.append('\n');
        }

        collectPlainText(cur->children, out, visited, depth + 1);

        if ((isBlock || isListItem) && !out.endsWith('\n')) {
            out.append('\n');
        }
    }
}

QString extractNodeText(const xmlNode* node) {
    QString out;
    int visited = 0;
    collectPlainText(node ? node->children : nullptr, out, visited, 0);
    return out.simplified();
}

QString resolveSafeHttpsUrl(const QString& rawUrl) {
    const QString trimmed = rawUrl.trimmed();
    if (trimmed.isEmpty()) return {};
    QUrl resolved;
    if (trimmed.startsWith('/')) {
        resolved = QUrl(QString::fromLatin1(CurseForgeWebProvider::kWebsiteBaseUrl) + trimmed);
    } else {
        resolved = QUrl(trimmed);
    }
    const QString encoded = resolved.toString(QUrl::FullyEncoded);
    if (!DataPaths::isPublicRemoteHttpsUrl(encoded)) {
        return {};
    }
    return encoded;
}

const xmlNode* findFirstDescendant(const xmlNode* root,
                                   const std::function<bool(const xmlNode*)>& pred,
                                   int& visited,
                                   int depth = 0) {
    if (!root || visited >= CurseForgeWebProvider::kMaxDomNodes || depth > CurseForgeWebProvider::kMaxDomDepth) {
        return nullptr;
    }
    for (const xmlNode* cur = root; cur != nullptr; cur = cur->next) {
        if (++visited >= CurseForgeWebProvider::kMaxDomNodes) return nullptr;
        if (cur->type == XML_ELEMENT_NODE) {
            if (isDangerousTag(cur)) continue;
            if (pred(cur)) return cur;
            if (const xmlNode* found = findFirstDescendant(cur->children, pred, visited, depth + 1)) {
                return found;
            }
        }
    }
    return nullptr;
}

void collectDescendants(const xmlNode* root,
                        const std::function<bool(const xmlNode*)>& pred,
                        QVector<const xmlNode*>& out,
                        int& visited,
                        int depth = 0) {
    if (!root || visited >= CurseForgeWebProvider::kMaxDomNodes || depth > CurseForgeWebProvider::kMaxDomDepth) {
        return;
    }
    for (const xmlNode* cur = root; cur != nullptr; cur = cur->next) {
        if (++visited >= CurseForgeWebProvider::kMaxDomNodes) return;
        if (cur->type == XML_ELEMENT_NODE) {
            if (isDangerousTag(cur)) continue;
            if (pred(cur)) {
                out.push_back(cur);
                continue;
            }
            collectDescendants(cur->children, pred, out, visited, depth + 1);
        }
    }
}

QString curseForgeWebClassSlug(ContentType type) {
    switch (type) {
        case ContentType::Mod:          return "mc-mods";
        case ContentType::Modpack:      return "modpacks";
        case ContentType::ResourcePack: return "texture-packs";
        case ContentType::TexturePack:  return "texture-packs";
        case ContentType::ShaderPack:   return "shaders";
        case ContentType::WorldMap:     return "worlds";
        case ContentType::DataPack:     return "data-packs";
        case ContentType::ServerPlugin: return "bukkit-plugins";
    }
    return "mc-mods";
}

QString curseForgeWebSortSlug(SearchSortMode mode) {
    switch (mode) {
        case SearchSortMode::Relevance: return "relevancy";
        case SearchSortMode::Downloads: return "total-downloads";
        case SearchSortMode::Updated:   return "latest-update";
        case SearchSortMode::Newest:    return "creation-date";
        case SearchSortMode::Followers: return "popularity";
    }
    return "relevancy";
}

} // namespace

QString CurseForgeWebProvider::complianceNotice() {
    return "CurseForge live browsing without an API key is disabled to comply with Overwolf/CurseForge Terms of Use. "
           "Configure a personal CurseForge API key in Settings -> Content Sources for direct API browsing, "
           "or use 'Search CurseForge Web' + 'Import Local File' for seamless manual installation.";
}

QUrl CurseForgeWebProvider::buildWebsiteSearchUrl(const ProviderSearchQuery& query) {
    QUrl url(QString::fromLatin1(kWebsiteBaseUrl) + "/minecraft/search");
    QUrlQuery uq;
    uq.addQueryItem("class", curseForgeWebClassSlug(query.contentType));
    if (!query.queryText.trimmed().isEmpty()) {
        uq.addQueryItem("search", query.queryText.trimmed());
    }
    if (!query.mcVersion.trimmed().isEmpty()) {
        uq.addQueryItem("version", query.mcVersion.trimmed());
    }
    const QString lowLoader = query.loader.trimmed().toLower();
    if (query.contentType == ContentType::Mod || query.contentType == ContentType::Modpack) {
        if (lowLoader == "forge")         uq.addQueryItem("gameVersionTypeId", "1");
        else if (lowLoader == "fabric")   uq.addQueryItem("gameVersionTypeId", "4");
        else if (lowLoader == "quilt")    uq.addQueryItem("gameVersionTypeId", "5");
        else if (lowLoader == "neoforge") uq.addQueryItem("gameVersionTypeId", "6");
    }
    uq.addQueryItem("sortType", curseForgeWebSortSlug(query.sortMode));
    uq.addQueryItem("pageSize", QString::number(qBound(1, query.limit, 50)));
    url.setQuery(uq);
    return url;
}

QString CurseForgeWebProvider::sanitizeHtmlToPlainText(const QByteArray& rawHtml, int maxBytes) {
    if (rawHtml.trimmed().isEmpty()) return {};
    UniqueHtmlDoc doc = parseBoundedHtml(rawHtml, maxBytes);
    if (!doc) return {};

    QString out;
    out.reserve(qMin<int>(rawHtml.size(), 65536));
    int visited = 0;
    collectPlainText(xmlDocGetRootElement(doc.get()), out, visited, 0);

    // Normalize line endings and collapse excessive blank lines while preserving intentional breaks
    out.replace("\r\n", "\n");
    out.replace('\r', '\n');
    const QStringList lines = out.split('\n');
    QStringList cleaned;
    cleaned.reserve(lines.size());
    int blankRun = 0;
    for (const QString& line : lines) {
        const QString trimmed = line.simplified();
        if (trimmed.isEmpty()) {
            if (++blankRun <= 1 && !cleaned.isEmpty()) {
                cleaned.push_back(QString());
            }
        } else {
            blankRun = 0;
            cleaned.push_back(trimmed);
        }
    }
    while (!cleaned.isEmpty() && cleaned.last().isEmpty()) cleaned.removeLast();
    return cleaned.join('\n').trimmed();
}

qint64 CurseForgeWebProvider::parseCompactCount(const QString& raw) {
    QString s = raw.trimmed().toUpper();
    s.remove(',');
    s.remove(' ');
    if (s.isEmpty()) return 0;
    double mult = 1.0;
    if (s.endsWith('K')) { mult = 1e3; s.chop(1); }
    else if (s.endsWith('M')) { mult = 1e6; s.chop(1); }
    else if (s.endsWith('B')) { mult = 1e9; s.chop(1); }
    bool ok = false;
    const double val = s.toDouble(&ok);
    if (!ok || val < 0.0) return 0;
    return static_cast<qint64>(val * mult);
}

ProviderSearchPage CurseForgeWebProvider::parseSearchHtml(const QByteArray& html,
                                                          const ProviderSearchQuery& query,
                                                          QString* errorOut) {
    ProviderSearchPage page;
    page.requestId = query.requestId;
    page.providerId = ProviderId::CurseForge;
    page.offset = query.offset;
    page.limit = query.limit;

    UniqueHtmlDoc doc = parseBoundedHtml(html, kDefaultMaxHtmlBytes);
    if (!doc || !xmlDocGetRootElement(doc.get())) {
        page.ok = false;
        page.errorMessage = "Failed to parse CurseForge web search HTML document.";
        if (errorOut) *errorOut = page.errorMessage;
        return page;
    }

    QVector<const xmlNode*> cards;
    int visited = 0;
    collectDescendants(xmlDocGetRootElement(doc.get()), [](const xmlNode* n) {
        return hasClassToken(n, "project-card") || !attrValue(n, "data-project-id").isEmpty();
    }, cards, visited);

    for (const xmlNode* card : cards) {
        RemoteProjectSummary s;
        s.providerId = ProviderId::CurseForge;
        s.contentType = query.contentType;
        s.allowsDirectDownload = false; // Web catalog pages do not guarantee third-party direct downloads

        QString pid = attrValue(card, "data-project-id");
        QString slug = attrValue(card, "data-project-slug");

        int v = 0;
        if (const xmlNode* titleLink = findFirstDescendant(card->children, [](const xmlNode* n) {
                return tagEquals(n, "a") && (hasClassToken(n, "name") || hasClassToken(n, "project-name"));
            }, v)) {
            s.name = extractNodeText(titleLink);
            const QString href = attrValue(titleLink, "href");
            s.websiteUrl = resolveSafeHttpsUrl(href);
            if (slug.isEmpty() && !href.isEmpty()) {
                const QString cleanPath = QUrl(s.websiteUrl).path();
                const QStringList segs = cleanPath.split('/', Qt::SkipEmptyParts);
                if (!segs.isEmpty()) slug = segs.last();
            }
        }
        if (s.name.isEmpty()) continue;

        s.slug = slug;
        s.projectId = pid.isEmpty() ? slug : pid;
        if (s.projectId.isEmpty()) continue;

        v = 0;
        if (const xmlNode* authNode = findFirstDescendant(card->children, [](const xmlNode* n) {
                return hasClassToken(n, "author") || hasClassToken(n, "author-name");
            }, v)) {
            QString author = extractNodeText(authNode);
            if (author.startsWith("by ", Qt::CaseInsensitive)) author = author.mid(3).trimmed();
            if (!author.isEmpty()) s.authors << author;
        }

        v = 0;
        if (const xmlNode* descNode = findFirstDescendant(card->children, [](const xmlNode* n) {
                return hasClassToken(n, "description") || hasClassToken(n, "summary");
            }, v)) {
            s.summary = extractNodeText(descNode);
        }

        v = 0;
        if (const xmlNode* dlNode = findFirstDescendant(card->children, [](const xmlNode* n) {
                return hasClassToken(n, "detail-downloads") || hasClassToken(n, "downloads");
            }, v)) {
            s.downloads = parseCompactCount(extractNodeText(dlNode));
        }

        v = 0;
        if (const xmlNode* updNode = findFirstDescendant(card->children, [](const xmlNode* n) {
                return hasClassToken(n, "detail-updated") || tagEquals(n, "time");
            }, v)) {
            const QString dt = attrValue(updNode, "datetime");
            s.updatedAt = dt.isEmpty() ? extractNodeText(updNode) : dt;
        }

        v = 0;
        if (const xmlNode* imgNode = findFirstDescendant(card->children, [](const xmlNode* n) {
                return tagEquals(n, "img");
            }, v)) {
            s.iconUrl = resolveSafeHttpsUrl(attrValue(imgNode, "src"));
        }

        v = 0;
        if (const xmlNode* repoNode = findFirstDescendant(card->children, [](const xmlNode* n) {
                return tagEquals(n, "a") && hasClassToken(n, "source-link");
            }, v)) {
            s.sourceRepoUrl = resolveSafeHttpsUrl(attrValue(repoNode, "href"));
        }

        QVector<const xmlNode*> loaderNodes;
        v = 0;
        collectDescendants(card->children, [](const xmlNode* n) {
            return hasClassToken(n, "loader-tag") || hasClassToken(n, "game-version-tag");
        }, loaderNodes, v);
        for (const xmlNode* ln : loaderNodes) {
            const QString val = extractNodeText(ln);
            if (val.isEmpty()) continue;
            if (hasClassToken(ln, "loader-tag")) {
                const QString low = val.toLower();
                if (!s.loaders.contains(low)) s.loaders << low;
            } else if (!s.mcVersions.contains(val)) {
                s.mcVersions << val;
            }
        }

        page.items.push_back(s);
    }

    page.totalHits = page.items.size();
    page.ok = true;
    return page;
}

RemoteProjectDetails CurseForgeWebProvider::parseProjectDetailsHtml(const QByteArray& html,
                                                                    const QString& projectId,
                                                                    QString* errorOut) {
    RemoteProjectDetails det;
    det.summary.providerId = ProviderId::CurseForge;
    det.summary.projectId = projectId;
    det.summary.allowsDirectDownload = false;

    UniqueHtmlDoc doc = parseBoundedHtml(html, kDefaultMaxHtmlBytes);
    if (!doc || !xmlDocGetRootElement(doc.get())) {
        if (errorOut) *errorOut = "Failed to parse CurseForge project details HTML.";
        return det;
    }

    const xmlNode* root = xmlDocGetRootElement(doc.get());
    int v = 0;
    if (const xmlNode* titleNode = findFirstDescendant(root, [](const xmlNode* n) {
            return tagEquals(n, "h1") || hasClassToken(n, "project-title");
        }, v)) {
        det.summary.name = extractNodeText(titleNode);
    }

    v = 0;
    if (const xmlNode* summaryNode = findFirstDescendant(root, [](const xmlNode* n) {
            return hasClassToken(n, "project-summary") || hasClassToken(n, "summary");
        }, v)) {
        det.summary.summary = extractNodeText(summaryNode);
    }

    v = 0;
    if (const xmlNode* descNode = findFirstDescendant(root, [](const xmlNode* n) {
            return hasClassToken(n, "project-description") || hasClassToken(n, "description-body");
        }, v)) {
        QString plain;
        int dv = 0;
        collectPlainText(descNode->children, plain, dv, 0);
        plain.replace("\r\n", "\n");
        plain.replace('\r', '\n');
        det.fullDescription = plain.trimmed();
    }

    v = 0;
    if (const xmlNode* licNode = findFirstDescendant(root, [](const xmlNode* n) {
            return hasClassToken(n, "project-license");
        }, v)) {
        det.licenseId = extractNodeText(licNode);
    }

    QVector<const xmlNode*> links;
    v = 0;
    collectDescendants(root, [](const xmlNode* n) { return tagEquals(n, "a"); }, links, v);
    for (const xmlNode* a : links) {
        const QString href = resolveSafeHttpsUrl(attrValue(a, "href"));
        if (href.isEmpty()) continue;
        if (hasClassToken(a, "source-link") && det.summary.sourceRepoUrl.isEmpty()) {
            det.summary.sourceRepoUrl = href;
        } else if (hasClassToken(a, "issues-link") && det.issuesUrl.isEmpty()) {
            det.issuesUrl = href;
        } else if (hasClassToken(a, "wiki-link") && det.wikiUrl.isEmpty()) {
            det.wikiUrl = href;
        }
    }
    det.bodyFormat = "plain";
    det.loaded = !det.summary.name.isEmpty();

    return det;
}

QVector<RemoteVersionInfo> CurseForgeWebProvider::parseFilesHtml(const QByteArray& html,
                                                                 const QString& projectId,
                                                                 const QString& projectWebsiteUrl,
                                                                 QString* errorOut) {
    QVector<RemoteVersionInfo> versions;
    UniqueHtmlDoc doc = parseBoundedHtml(html, kDefaultMaxHtmlBytes);
    if (!doc || !xmlDocGetRootElement(doc.get())) {
        if (errorOut) *errorOut = "Failed to parse CurseForge files HTML.";
        return versions;
    }

    QVector<const xmlNode*> rows;
    int visited = 0;
    collectDescendants(xmlDocGetRootElement(doc.get()), [](const xmlNode* n) {
        return hasClassToken(n, "file-row") || !attrValue(n, "data-file-id").isEmpty();
    }, rows, visited);

    for (const xmlNode* row : rows) {
        RemoteVersionInfo vi;
        vi.providerId = ProviderId::CurseForge;
        vi.projectId = projectId;
        vi.versionId = attrValue(row, "data-file-id");

        int v = 0;
        if (const xmlNode* nameNode = findFirstDescendant(row->children, [](const xmlNode* n) {
                return hasClassToken(n, "file-name");
            }, v)) {
            vi.name = extractNodeText(nameNode);
            vi.versionNumber = vi.name;
            if (tagEquals(nameNode, "a")) {
                vi.officialPageUrl = resolveSafeHttpsUrl(attrValue(nameNode, "href"));
            }
        }
        if (vi.name.isEmpty()) continue;

        v = 0;
        if (const xmlNode* typeNode = findFirstDescendant(row->children, [](const xmlNode* n) {
                return hasClassToken(n, "release-type");
            }, v)) {
            const QString rt = extractNodeText(typeNode).toLower();
            if (rt == "beta") vi.channel = RemoteReleaseChannel::Beta;
            else if (rt == "alpha") vi.channel = RemoteReleaseChannel::Alpha;
            else vi.channel = RemoteReleaseChannel::Release;
        }

        v = 0;
        if (const xmlNode* dateNode = findFirstDescendant(row->children, [](const xmlNode* n) {
                return hasClassToken(n, "file-date") || tagEquals(n, "time");
            }, v)) {
            const QString dt = attrValue(dateNode, "datetime");
            vi.publishedAt = dt.isEmpty() ? extractNodeText(dateNode) : dt;
        }

        const QString mcVer = attrValue(row, "data-mc-version");
        if (!mcVer.isEmpty()) vi.mcVersions << mcVer;
        const QString loader = attrValue(row, "data-loader").toLower();
        if (!loader.isEmpty()) vi.loaders << loader;

        const QString directDl = resolveSafeHttpsUrl(attrValue(row, "data-download-url"));
        const QString fileName = attrValue(row, "data-file-name");
        if (!directDl.isEmpty() && !fileName.isEmpty()) {
            RemoteVersionFile asset;
            asset.fileName = fileName;
            asset.downloadUrl = directDl;
            asset.primary = true;
            vi.files.push_back(asset);
            vi.allowsDirectDownload = true;
        } else {
            vi.allowsDirectDownload = false;
            if (vi.officialPageUrl.isEmpty()) {
                vi.officialPageUrl = !projectWebsiteUrl.isEmpty()
                                         ? projectWebsiteUrl
                                         : QString::fromLatin1(kWebsiteBaseUrl);
            }
        }

        versions.push_back(vi);
    }

    return versions;
}

} // namespace hiko
