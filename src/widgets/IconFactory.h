#pragma once

#include "../core/ContentProviderModels.h"
#include "../core/Models.h"
#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

namespace hiko {

class IconFactory {
public:
    static QPixmap appLogoPixmap(int size = 36);
    static QIcon appLogoIcon(int size = 48);

    static QPixmap loaderBadge(LoaderType loader, int size = 28);
    static QIcon loaderIcon(LoaderType loader, int size = 24);

    static QPixmap targetIcon(const LaunchTarget& target, int size = 36);
    static QPixmap instanceEmblem(const QString& iconKey, int size = 36);
    static QPixmap profileCoverPixmap(const LaunchTarget& target, const QSize& size);
    static QStringList availableCoverKeys();
    static QString coverDisplayName(const QString& coverKey);
    static QPixmap avatarPixmap(const QString& username, const QString& colorHex, bool isMicrosoft, int size = 30);
    static QPixmap projectPixmap(const QString& name, const QString& colorHex, ContentType type, int size = 42);
    static QPixmap installedContentPixmap(const InstalledContentItem& item, int size = 32);
    static QPixmap worldIconPixmap(const InstalledWorldItem& world, int size = 32);
    static QPixmap navIcon(const QString& key, const QColor& color, int size = 18);
    static QPixmap statusDot(const QColor& color, int size = 10);
    static QColor providerAccentColor(ProviderId provider);
    static QPixmap providerIcon(ProviderId provider, int size = 14);
};

} // namespace hiko
