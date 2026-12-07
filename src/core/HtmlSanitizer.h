#pragma once

#include "ContentProviderModels.h"

#include <QByteArray>
#include <QString>
#include <QUrl>

namespace hiko {

// Native libxml2 bounded HTML-to-plain-text sanitizer (HIKO-SEC-015) and official
// CurseForge website URL builder (opens in user's default browser — zero HTML scraping).
class HtmlSanitizer {
public:
    static constexpr int kDefaultMaxHtmlBytes = 512 * 1024;
    static constexpr int kMaxDomNodes = 50000;
    static constexpr int kMaxDomDepth = 64;

    // Safely strips all HTML markup and dangerous subtrees (<script>, <style>, <iframe>,
    // <object>, <embed>, <svg>, <noscript>, <template>) via libxml2 HTML_PARSE_NONET.
    static QString toPlainText(const QByteArray& rawHtml, int maxBytes = kDefaultMaxHtmlBytes);

    // Builds an official CurseForge Minecraft website URL (either general browse or search query)
    // for the compact external-link button in Browse. Never fetches or scrapes CurseForge pages.
    static QUrl buildCurseForgeWebsiteUrl(const ProviderSearchQuery& query);
};

} // namespace hiko
