#pragma once

#include "ContentProviderModels.h"

#include <QByteArray>
#include <QString>
#include <QUrl>
#include <QVector>

namespace hiko {

// Widget-free native libxml2 CurseForge web metadata & HTML sanitization engine inside hiko_core.
//
// Terms-of-Use & Compliance Design (Milestone 5.1C, §§12-15):
// - Overwolf / CurseForge Terms of Use prohibit unauthorized automated scraping or bypassing
//   API authentication on public web pages, and CurseForge applies Cloudflare bot protection.
// - Therefore, automated live public-page scraping is DISABLED by default
//   (isLiveWebScrapingPermitted() == false).
// - Users with a personal CurseForge API key use the official CurseForgeProvider (Core API v1).
// - Users without an API key get honest one-click fallback via buildWebsiteSearchUrl()
//   ("Search on CurseForge Website" in the system browser) + local file/modpack import with
//   full local validation, attribution, and missing-dependency resolution.
// - All HTML parsing and sanitization uses native libxml2 (HTML_PARSE_NONET | HTML_PARSE_NOERROR |
//   HTML_PARSE_NOWARNING | HTML_PARSE_RECOVER) with strict byte/node/depth limits, eliminating
//   fragile regex HTML stripping (HIKO-SEC-015).
class CurseForgeWebProvider {
public:
    static constexpr const char* kWebsiteBaseUrl = "https://www.curseforge.com";
    static constexpr int kDefaultMaxHtmlBytes = 512 * 1024;
    static constexpr int kMaxDomNodes = 50000;
    static constexpr int kMaxDomDepth = 64;

    // Terms-of-use gate: false by default so hikoLauncher never performs unauthorized scraping.
    static bool isLiveWebScrapingPermitted() { return false; }

    static QString complianceNotice();

    // Builds an official CurseForge web search URL for one-click system browser fallback.
    static QUrl buildWebsiteSearchUrl(const ProviderSearchQuery& query);

    // Sanitizes arbitrary untrusted HTML into safe, readable plain text using native libxml2 DOM
    // traversal (drops <script>, <style>, <iframe>, <object>, <embed>, <svg>, <noscript> subtrees).
    static QString sanitizeHtmlToPlainText(const QByteArray& rawHtml,
                                           int maxBytes = kDefaultMaxHtmlBytes);

    // Parses CurseForge web search HTML into unified RemoteProjectSummary items (tested on local fixtures).
    static ProviderSearchPage parseSearchHtml(const QByteArray& html,
                                              const ProviderSearchQuery& query,
                                              QString* errorOut = nullptr);

    // Parses a CurseForge project overview HTML page into unified RemoteProjectDetails.
    static RemoteProjectDetails parseProjectDetailsHtml(const QByteArray& html,
                                                        const QString& projectId,
                                                        QString* errorOut = nullptr);

    // Parses a CurseForge project files table HTML page into unified RemoteVersionInfo items.
    static QVector<RemoteVersionInfo> parseFilesHtml(const QByteArray& html,
                                                     const QString& projectId,
                                                     const QString& projectWebsiteUrl = QString(),
                                                     QString* errorOut = nullptr);

    // Compact download-count parser ("1.2M", "45.3K", "12,345" -> qint64).
    static qint64 parseCompactCount(const QString& raw);
};

} // namespace hiko
