#include "IconFactory.h"

#include <QPainter>
#include <QPainterPath>
#include <QSvgRenderer>

namespace hiko {

static QPixmap makeCanvas(int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    return pm;
}

QPixmap IconFactory::appLogoPixmap(int size) {
    QPixmap pm = makeCanvas(size);
    QSvgRenderer svg(QString(":/icons/hikolauncher-logo.svg"));
    if (svg.isValid()) {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        svg.render(&p);
        return pm;
    }
    // Fallback programmatic drawing
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(QColor("#1C1F23"));
    p.setPen(QPen(QColor("#343A40"), 1.5));
    p.drawRoundedRect(2, 2, size - 4, size - 4, size * 0.22, size * 0.22);
    p.setBrush(QColor("#72D6A0"));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(size * 0.2, size * 0.2, size * 0.28, size * 0.6, 3, 3);
    p.setBrush(QColor("#E99ABB"));
    p.drawRoundedRect(size * 0.52, size * 0.2, size * 0.28, size * 0.6, 3, 3);
    return pm;
}

QIcon IconFactory::appLogoIcon(int size) {
    return QIcon(appLogoPixmap(size));
}

QPixmap IconFactory::loaderBadge(LoaderType loader, int size) {
    QPixmap pm = makeCanvas(size);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);

    const qreal r = size * 0.24;
    QRectF box(1.5, 1.5, size - 3.0, size - 3.0);

    if (loader == LoaderType::Vanilla) {
        // Grass block inspired clean icon
        p.setPen(QPen(QColor("#3A473E"), 1.2));
        p.setBrush(QColor("#594333"));
        p.drawRoundedRect(box, r, r);
        QPainterPath top;
        top.addRoundedRect(QRectF(1.5, 1.5, size - 3.0, size * 0.42), r, r);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#72D6A0"));
        p.drawPath(top);
        p.drawRect(QRectF(1.5, size * 0.28, size - 3.0, size * 0.16));
    } else if (loader == LoaderType::Fabric) {
        // Fabric parchment & weave badge
        p.setPen(QPen(QColor("#6E6552"), 1.2));
        p.setBrush(QColor("#2E2B24"));
        p.drawRoundedRect(box, r, r);
        p.setBrush(QColor("#DFD3B6"));
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(QRectF(size * 0.24, size * 0.20, size * 0.52, size * 0.60), 3, 3);
        p.setPen(QPen(QColor("#2E2B24"), qMax(1.4, size * 0.06)));
        p.drawLine(QPointF(size * 0.34, size * 0.38), QPointF(size * 0.66, size * 0.38));
        p.drawLine(QPointF(size * 0.34, size * 0.54), QPointF(size * 0.58, size * 0.54));
    } else if (loader == LoaderType::Forge) {
        // Forge anvil silhouette badge
        p.setPen(QPen(QColor("#5C6C80"), 1.2));
        p.setBrush(QColor("#232C3B"));
        p.drawRoundedRect(box, r, r);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#DCE4EE"));
        p.drawRoundedRect(QRectF(size * 0.18, size * 0.28, size * 0.64, size * 0.18), 2, 2);
        p.drawRect(QRectF(size * 0.35, size * 0.46, size * 0.30, size * 0.18));
        p.drawRoundedRect(QRectF(size * 0.24, size * 0.64, size * 0.52, size * 0.14), 2, 2);
    } else {
        // NeoForge warm coral-orange geometric emblem
        p.setPen(QPen(QColor("#9E5E44"), 1.2));
        p.setBrush(QColor("#33231D"));
        p.drawRoundedRect(box, r, r);
        QPolygonF poly;
        poly << QPointF(size * 0.50, size * 0.18)
             << QPointF(size * 0.78, size * 0.44)
             << QPointF(size * 0.65, size * 0.80)
             << QPointF(size * 0.35, size * 0.80)
             << QPointF(size * 0.22, size * 0.44);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#E89262"));
        p.drawPolygon(poly);
        p.setBrush(QColor("#F0F2F4"));
        p.drawEllipse(QPointF(size * 0.50, size * 0.50), size * 0.11, size * 0.11);
    }
    return pm;
}

QIcon IconFactory::loaderIcon(LoaderType loader, int size) {
    return QIcon(loaderBadge(loader, size));
}

QPixmap IconFactory::instanceEmblem(const QString& iconKey, int size) {
    if (iconKey == "vanilla") return loaderBadge(LoaderType::Vanilla, size);
    if (iconKey == "fabric") return loaderBadge(LoaderType::Fabric, size);
    if (iconKey == "forge") return loaderBadge(LoaderType::Forge, size);
    if (iconKey == "neoforge") return loaderBadge(LoaderType::NeoForge, size);

    QPixmap pm = makeCanvas(size);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal r = size * 0.24;
    QRectF box(1.5, 1.5, size - 3.0, size - 3.0);

    if (iconKey == "sakura") {
        p.setPen(QPen(QColor("#E99ABB"), 1.4));
        p.setBrush(QColor("#2B2128"));
        p.drawRoundedRect(box, r, r);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#E99ABB"));
        const qreal cx = size * 0.5, cy = size * 0.5, pr = size * 0.15;
        p.drawEllipse(QPointF(cx, cy - pr * 1.15), pr * 0.72, pr);
        p.drawEllipse(QPointF(cx, cy + pr * 1.15), pr * 0.72, pr);
        p.drawEllipse(QPointF(cx - pr * 1.15, cy), pr, pr * 0.72);
        p.drawEllipse(QPointF(cx + pr * 1.15, cy), pr, pr * 0.72);
        p.setBrush(QColor("#F0F2F4"));
        p.drawEllipse(QPointF(cx, cy), pr * 0.55, pr * 0.55);
    } else if (iconKey == "emerald") {
        p.setPen(QPen(QColor("#72D6A0"), 1.4));
        p.setBrush(QColor("#1D2B24"));
        p.drawRoundedRect(box, r, r);
        QPolygonF gem;
        gem << QPointF(size * 0.5, size * 0.18)
            << QPointF(size * 0.74, size * 0.36)
            << QPointF(size * 0.74, size * 0.64)
            << QPointF(size * 0.5, size * 0.82)
            << QPointF(size * 0.26, size * 0.64)
            << QPointF(size * 0.26, size * 0.36);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#72D6A0"));
        p.drawPolygon(gem);
        p.setBrush(QColor("#B6F0CE"));
        QPolygonF inner;
        inner << QPointF(size * 0.5, size * 0.30)
              << QPointF(size * 0.62, size * 0.44)
              << QPointF(size * 0.5, size * 0.66)
              << QPointF(size * 0.38, size * 0.44);
        p.drawPolygon(inner);
    } else {
        // Default hiko cube emblem
        p.setPen(QPen(QColor("#464E56"), 1.3));
        p.setBrush(QColor("#23272D"));
        p.drawRoundedRect(box, r, r);
        QPolygonF top, left, right;
        top << QPointF(size * 0.50, size * 0.20) << QPointF(size * 0.76, size * 0.35)
            << QPointF(size * 0.50, size * 0.50) << QPointF(size * 0.24, size * 0.35);
        left << QPointF(size * 0.24, size * 0.35) << QPointF(size * 0.50, size * 0.50)
             << QPointF(size * 0.50, size * 0.78) << QPointF(size * 0.24, size * 0.63);
        right << QPointF(size * 0.76, size * 0.35) << QPointF(size * 0.50, size * 0.50)
              << QPointF(size * 0.50, size * 0.78) << QPointF(size * 0.76, size * 0.63);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#F0F2F4")); p.drawPolygon(top);
        p.setBrush(QColor("#72D6A0")); p.drawPolygon(left);
        p.setBrush(QColor("#E99ABB")); p.drawPolygon(right);
    }
    return pm;
}

QPixmap IconFactory::targetIcon(const LaunchTarget& target, int size) {
    QPixmap base = target.isInstance ? instanceEmblem(target.iconKey, size)
                                     : loaderBadge(target.loader, size);
    // Overlay subtle installed indicator dot or custom instance tag
    QPainter p(&base);
    p.setRenderHint(QPainter::Antialiasing);
    const int dot = qMax(8, size / 4);
    const QRect dotRect(size - dot - 1, size - dot - 1, dot, dot);
    p.setPen(QPen(QColor("#15171A"), 1.6));
    if (target.running) {
        p.setBrush(QColor("#E99ABB"));
    } else if (target.installed) {
        p.setBrush(QColor("#72D6A0"));
    } else {
        p.setBrush(QColor("#5C646E"));
    }
    p.drawEllipse(dotRect);
    return base;
}

QPixmap IconFactory::avatarPixmap(const QString& username, const QString& colorHex, bool isMicrosoft, int size) {
    QPixmap pm = makeCanvas(size);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QColor bg(colorHex.isEmpty() ? "#72D6A0" : colorHex);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(1, 1, size - 2, size - 2, size * 0.25, size * 0.25);

    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(qMax(10, static_cast<int>(size * 0.48)));
    p.setFont(f);
    p.setPen(QColor("#131619"));
    const QString initial = username.isEmpty() ? "?" : username.left(1).toUpper();
    p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, initial);

    if (isMicrosoft) {
        const int b = qMax(8, size / 3);
        p.setBrush(QColor("#1C1F23"));
        p.drawEllipse(size - b, size - b, b, b);
        p.setBrush(QColor("#7EB6E8"));
        p.drawEllipse(size - b + 2, size - b + 2, b - 4, b - 4);
    }
    return pm;
}

QPixmap IconFactory::projectPixmap(const QString& name, const QString& colorHex, ContentType type, int size) {
    QPixmap pm = makeCanvas(size);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QColor accent(colorHex.isEmpty() ? "#72D6A0" : colorHex);
    QColor bg = accent;
    bg.setAlpha(38);
    p.setBrush(bg);
    p.setPen(QPen(accent, 1.5));
    p.drawRoundedRect(1.5, 1.5, size - 3.0, size - 3.0, size * 0.22, size * 0.22);

    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(qMax(12, static_cast<int>(size * 0.38)));
    p.setFont(f);
    p.setPen(accent.lighter(115));
    QString letters = name.left(2).toUpper();
    if (type == ContentType::ShaderPack) letters = "SH";
    else if (type == ContentType::WorldMap) letters = "WM";
    else if (type == ContentType::ServerPlugin) letters = "PL";
    p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, letters);
    return pm;
}

QPixmap IconFactory::navIcon(const QString& key, const QColor& color, int size) {
    QPixmap pm = makeCanvas(size);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QPen pen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    const qreal s = size;
    if (key == "home") {
        QPolygonF play;
        play << QPointF(s * 0.28, s * 0.20) << QPointF(s * 0.80, s * 0.50) << QPointF(s * 0.28, s * 0.80);
        p.drawPolygon(play);
    } else if (key == "versions") {
        p.drawRoundedRect(QRectF(s * 0.18, s * 0.18, s * 0.64, s * 0.24), 2, 2);
        p.drawRoundedRect(QRectF(s * 0.18, s * 0.56, s * 0.64, s * 0.24), 2, 2);
    } else if (key == "instances") {
        p.drawRoundedRect(QRectF(s * 0.16, s * 0.16, s * 0.28, s * 0.28), 2, 2);
        p.drawRoundedRect(QRectF(s * 0.56, s * 0.16, s * 0.28, s * 0.28), 2, 2);
        p.drawRoundedRect(QRectF(s * 0.16, s * 0.56, s * 0.28, s * 0.28), 2, 2);
        p.drawRoundedRect(QRectF(s * 0.56, s * 0.56, s * 0.28, s * 0.28), 2, 2);
    } else if (key == "content") {
        p.drawEllipse(QPointF(s * 0.44, s * 0.44), s * 0.26, s * 0.26);
        p.drawLine(QPointF(s * 0.64, s * 0.64), QPointF(s * 0.84, s * 0.84));
    } else if (key == "templates") {
        p.drawRoundedRect(QRectF(s * 0.22, s * 0.16, s * 0.56, s * 0.68), 2, 2);
        p.drawLine(QPointF(s * 0.34, s * 0.36), QPointF(s * 0.66, s * 0.36));
        p.drawLine(QPointF(s * 0.34, s * 0.52), QPointF(s * 0.66, s * 0.52));
        p.drawLine(QPointF(s * 0.34, s * 0.68), QPointF(s * 0.54, s * 0.68));
    } else if (key == "servers") {
        p.drawRoundedRect(QRectF(s * 0.16, s * 0.20, s * 0.68, s * 0.24), 2, 2);
        p.drawRoundedRect(QRectF(s * 0.16, s * 0.56, s * 0.68, s * 0.24), 2, 2);
        p.drawPoint(QPointF(s * 0.30, s * 0.32));
        p.drawPoint(QPointF(s * 0.30, s * 0.68));
    } else if (key == "downloads") {
        p.drawLine(QPointF(s * 0.50, s * 0.18), QPointF(s * 0.50, s * 0.66));
        p.drawLine(QPointF(s * 0.32, s * 0.50), QPointF(s * 0.50, s * 0.68));
        p.drawLine(QPointF(s * 0.68, s * 0.50), QPointF(s * 0.50, s * 0.68));
        p.drawLine(QPointF(s * 0.20, s * 0.82), QPointF(s * 0.80, s * 0.82));
    } else if (key == "backups") {
        p.drawArc(QRectF(s * 0.20, s * 0.20, s * 0.60, s * 0.60), 40 * 16, 290 * 16);
        p.drawLine(QPointF(s * 0.50, s * 0.34), QPointF(s * 0.50, s * 0.52));
        p.drawLine(QPointF(s * 0.50, s * 0.52), QPointF(s * 0.64, s * 0.58));
    } else if (key == "settings") {
        p.drawEllipse(QPointF(s * 0.50, s * 0.50), s * 0.16, s * 0.16);
        p.drawEllipse(QPointF(s * 0.50, s * 0.50), s * 0.32, s * 0.32);
    } else {
        p.drawRoundedRect(QRectF(s * 0.20, s * 0.20, s * 0.60, s * 0.60), 3, 3);
    }
    return pm;
}

QPixmap IconFactory::statusDot(const QColor& color, int size) {
    QPixmap pm = makeCanvas(size);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(1, 1, size - 2, size - 2);
    return pm;
}

} // namespace hiko
