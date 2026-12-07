#include "HtmlSanitizer.h"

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

bool tagEquals(const xmlNode* node, const char* name) {
    if (!node || node->type != XML_ELEMENT_NODE || !node->name || !name) return false;
    return xmlStrcasecmp(node->name, reinterpret_cast<const xmlChar*>(name)) == 0;
}

bool isDangerousTag(const xmlNode* node) {
    return tagEquals(node, "script") || tagEquals(node, "style") ||
           tagEquals(node, "iframe") || tagEquals(node, "object") ||
           tagEquals(node, "embed")  || tagEquals(node, "svg") ||
           tagEquals(node, "noscript") || tagEquals(node, "template");
}

void collectPlainText(const xmlNode* node, QString& out, int& visited, int depth) {
    if (!node || visited >= HtmlSanitizer::kMaxDomNodes || depth > HtmlSanitizer::kMaxDomDepth) {
        return;
    }
    for (const xmlNode* cur = node; cur != nullptr; cur = cur->next) {
        if (++visited >= HtmlSanitizer::kMaxDomNodes) return;
        if (cur->type == XML_TEXT_NODE || cur->type == XML_CDATA_SECTION_NODE) {
            if (cur->content) {
                QString txt = QString::fromUtf8(reinterpret_cast<const char*>(cur->content));
                txt.replace(QChar(0x00A0), QChar(' '));
                out.append(txt);
            }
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

QString curseForgeClassSlug(ContentType type) {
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

} // namespace

QString HtmlSanitizer::toPlainText(const QByteArray& rawHtml, int maxBytes) {
    if (rawHtml.trimmed().isEmpty()) return {};
    const int capped = qMin<int>(rawHtml.size(), qMax(1024, maxBytes));
    const int opts = HTML_PARSE_RECOVER | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING |
                     HTML_PARSE_NONET | HTML_PARSE_NODEFDTD;
    UniqueHtmlDoc doc(htmlReadMemory(rawHtml.constData(), capped, "about:blank", "UTF-8", opts));
    if (!doc) return {};

    QString out;
    out.reserve(qMin<int>(rawHtml.size(), 65536));
    int visited = 0;
    collectPlainText(xmlDocGetRootElement(doc.get()), out, visited, 0);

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

QUrl HtmlSanitizer::buildCurseForgeWebsiteUrl(const ProviderSearchQuery& query) {
    const QString cls = curseForgeClassSlug(query.contentType);
    const QString text = query.queryText.trimmed();
    if (text.isEmpty() && query.mcVersion.trimmed().isEmpty() && query.loader.trimmed().isEmpty()) {
        return QUrl(QString("https://www.curseforge.com/minecraft/search?class=%1").arg(cls));
    }
    QUrl url("https://www.curseforge.com/minecraft/search");
    QUrlQuery uq;
    uq.addQueryItem("class", cls);
    if (!text.isEmpty()) {
        uq.addQueryItem("search", text);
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
    url.setQuery(uq);
    return url;
}

} // namespace hiko
