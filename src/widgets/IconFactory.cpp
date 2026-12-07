#include "IconFactory.h"

#include <QFile>
#include <QImageReader>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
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
    QPixmap base;
    if (!target.customIconPath.isEmpty() && QFile::exists(target.customIconPath)) {
        QImageReader reader(target.customIconPath);
        reader.setAutoTransform(true);
        const QSize orig = reader.size();
        if (orig.isValid() && (orig.width() > size * 2 || orig.height() > size * 2)) {
            QSize sc = orig;
            sc.scale(size * 2, size * 2, Qt::KeepAspectRatioByExpanding);
            reader.setScaledSize(sc);
        }
        const QImage img = reader.read();
        if (!img.isNull()) {
            base = makeCanvas(size);
            QPainter ip(&base);
            ip.setRenderHint(QPainter::Antialiasing);
            ip.setRenderHint(QPainter::SmoothPixmapTransform);
            QPainterPath clip;
            clip.addRoundedRect(QRectF(1.0, 1.0, size - 2.0, size - 2.0), size * 0.22, size * 0.22);
            ip.setClipPath(clip);
            const QPixmap scaled = QPixmap::fromImage(img).scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            const int sx = (scaled.width() - size) / 2;
            const int sy = (scaled.height() - size) / 2;
            ip.drawPixmap(0, 0, scaled, sx, sy, size, size);
            ip.setClipping(false);
            ip.setBrush(Qt::NoBrush);
            ip.setPen(QPen(QColor(255, 255, 255, 40), 1.0));
            ip.drawRoundedRect(QRectF(1.0, 1.0, size - 2.0, size - 2.0), size * 0.22, size * 0.22);
        }
    }

    if (base.isNull()) {
        base = target.isInstance ? instanceEmblem(target.iconKey, size)
                                 : loaderBadge(target.loader, size);
    }

    // Subtle status indicator dot (installed = green, running = pink, not installed = muted gray)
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

QStringList IconFactory::availableCoverKeys() {
    return {
        "sakura_valley",
        "emerald_forest",
        "create_gears",
        "vanilla_plains",
        "fabric_loom",
        "classic_forge",
        "nether_bastion",
        "end_citadel",
        "snapshot_lab"
    };
}

QString IconFactory::coverDisplayName(const QString& coverKey) {
    if (coverKey == "sakura_valley") return "Sakura Valley";
    if (coverKey == "emerald_forest") return "Emerald Forest";
    if (coverKey == "create_gears") return "Kinetic Workshop";
    if (coverKey == "vanilla_plains") return "Overworld Plains";
    if (coverKey == "fabric_loom") return "Fabric Horizon";
    if (coverKey == "classic_forge") return "Anvil Highlands";
    if (coverKey == "nether_bastion") return "Crimson Bastion";
    if (coverKey == "end_citadel") return "End Citadel";
    if (coverKey == "snapshot_lab") return "Snapshot Lab";
    return "Default Cover";
}

QPixmap IconFactory::profileCoverPixmap(const LaunchTarget& target, const QSize& size) {
    const int w = qMax(120, size.width());
    const int h = qMax(80, size.height());
    QPixmap pm(w, h);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, w, h), 10.0, 10.0);
    p.setClipPath(clip);

    // 1. Custom local image file if supplied and valid (downscaled via QImageReader for low RAM)
    if (!target.coverImagePath.isEmpty() && QFile::exists(target.coverImagePath)) {
        QImageReader reader(target.coverImagePath);
        reader.setAutoTransform(true);
        const QSize orig = reader.size();
        if (orig.isValid() && (orig.width() > w * 2 || orig.height() > h * 2)) {
            QSize sc = orig;
            sc.scale(w * 2, h * 2, Qt::KeepAspectRatioByExpanding);
            reader.setScaledSize(sc);
        }
        const QImage customImg = reader.read();
        if (!customImg.isNull()) {
            const QPixmap scaled = QPixmap::fromImage(customImg).scaled(w, h, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            const int sx = (scaled.width() - w) / 2;
            const int sy = (scaled.height() - h) / 2;
            p.drawPixmap(0, 0, scaled, sx, sy, w, h);
            QLinearGradient scrim(0, h * 0.45, 0, h);
            scrim.setColorAt(0.0, QColor(14, 16, 19, 0));
            scrim.setColorAt(1.0, QColor(14, 16, 19, 175));
            p.fillRect(0, 0, w, h, scrim);
            return pm;
        }
    }

    // 2. Curated procedural Minecraft-inspired cover palette
    QString key = target.coverKey;
    if (key.isEmpty()) {
        if (target.loader == LoaderType::Fabric) key = "fabric_loom";
        else if (target.loader == LoaderType::Forge) key = "classic_forge";
        else if (target.loader == LoaderType::NeoForge) key = "create_gears";
        else key = "vanilla_plains";
    }

    QColor skyTop("#19222B"), skyMid("#253342"), skyBot("#304352");
    QColor glowCol("#72D6A0"), hillFar("#1F2B2A"), hillMid("#233A31"), hillNear("#1B2D26");
    QColor accentA("#72D6A0"), accentB("#E99ABB");

    if (key == "sakura_valley") {
        skyTop = QColor("#1D1824"); skyMid = QColor("#35243A"); skyBot = QColor("#57374D");
        glowCol = QColor("#E99ABB"); hillFar = QColor("#2D2131"); hillMid = QColor("#24332C"); hillNear = QColor("#192521");
        accentA = QColor("#E99ABB"); accentB = QColor("#72D6A0");
    } else if (key == "emerald_forest") {
        skyTop = QColor("#141F1E"); skyMid = QColor("#1F3832"); skyBot = QColor("#2E5548");
        glowCol = QColor("#72D6A0"); hillFar = QColor("#1A3029"); hillMid = QColor("#1F4034"); hillNear = QColor("#142922");
        accentA = QColor("#72D6A0"); accentB = QColor("#B6F0CE");
    } else if (key == "create_gears") {
        skyTop = QColor("#1F1A18"); skyMid = QColor("#3A2A20"); skyBot = QColor("#5A3E2A");
        glowCol = QColor("#E89262"); hillFar = QColor("#2D231D"); hillMid = QColor("#241E1B"); hillNear = QColor("#1A1614");
        accentA = QColor("#E89262"); accentB = QColor("#E6B86A");
    } else if (key == "classic_forge") {
        skyTop = QColor("#161C26"); skyMid = QColor("#243144"); skyBot = QColor("#374A63");
        glowCol = QColor("#8FB4DE"); hillFar = QColor("#222C3A"); hillMid = QColor("#1C2430"); hillNear = QColor("#151B24");
        accentA = QColor("#DCE4EE"); accentB = QColor("#7EB6E8");
    } else if (key == "fabric_loom") {
        skyTop = QColor("#1D1B18"); skyMid = QColor("#322E27"); skyBot = QColor("#4A4336");
        glowCol = QColor("#DFD3B6"); hillFar = QColor("#2B2822"); hillMid = QColor("#222520"); hillNear = QColor("#181C19");
        accentA = QColor("#DFD3B6"); accentB = QColor("#72D6A0");
    } else if (key == "nether_bastion") {
        skyTop = QColor("#1E1216"); skyMid = QColor("#3B1B22"); skyBot = QColor("#61262D");
        glowCol = QColor("#E57373"); hillFar = QColor("#33181D"); hillMid = QColor("#261216"); hillNear = QColor("#1B0D10");
        accentA = QColor("#E57373"); accentB = QColor("#E6B86A");
    } else if (key == "end_citadel") {
        skyTop = QColor("#12111C"); skyMid = QColor("#231D38"); skyBot = QColor("#3A2B54");
        glowCol = QColor("#B89AE9"); hillFar = QColor("#262038"); hillMid = QColor("#1D182B"); hillNear = QColor("#14111F");
        accentA = QColor("#B89AE9"); accentB = QColor("#E99ABB");
    } else if (key == "snapshot_lab") {
        skyTop = QColor("#151C24"); skyMid = QColor("#1F303F"); skyBot = QColor("#2D4858");
        glowCol = QColor("#7EB6E8"); hillFar = QColor("#1E2C36"); hillMid = QColor("#1A272E"); hillNear = QColor("#141E24");
        accentA = QColor("#7EB6E8"); accentB = QColor("#72D6A0");
    } else {
        // vanilla_plains
        skyTop = QColor("#182530"); skyMid = QColor("#264152"); skyBot = QColor("#375D6B");
        glowCol = QColor("#72D6A0"); hillFar = QColor("#244236"); hillMid = QColor("#2A523F"); hillNear = QColor("#1D392C");
        accentA = QColor("#72D6A0"); accentB = QColor("#E99ABB");
    }

    // Sky gradient
    QLinearGradient sky(0, 0, 0, h);
    sky.setColorAt(0.0, skyTop);
    sky.setColorAt(0.55, skyMid);
    sky.setColorAt(1.0, skyBot);
    p.fillRect(0, 0, w, h, sky);

    // Soft atmospheric glow / sun-moon halo
    QRadialGradient glow(w * 0.76, h * 0.28, qMax(w, h) * 0.48);
    QColor g1 = glowCol; g1.setAlpha(115);
    QColor g2 = glowCol; g2.setAlpha(0);
    glow.setColorAt(0.0, g1);
    glow.setColorAt(1.0, g2);
    p.fillRect(0, 0, w, h, glow);

    // Blocky sun/moon
    p.setPen(Qt::NoPen);
    QColor sunCol = accentA.lighter(135);
    sunCol.setAlpha(210);
    p.setBrush(sunCol);
    const int sunSz = qMax(24, h / 7);
    p.drawRoundedRect(QRectF(w * 0.76 - sunSz * 0.5, h * 0.24 - sunSz * 0.5, sunSz, sunSz), 4, 4);

    // Subtle voxel clouds
    QColor cloudCol(240, 244, 248, 28);
    p.setBrush(cloudCol);
    p.drawRoundedRect(QRectF(w * 0.08, h * 0.16, w * 0.24, h * 0.07), 3, 3);
    p.drawRoundedRect(QRectF(w * 0.14, h * 0.12, w * 0.14, h * 0.06), 3, 3);
    p.drawRoundedRect(QRectF(w * 0.44, h * 0.22, w * 0.18, h * 0.06), 3, 3);

    // Stepped voxel terrain silhouettes (3 parallax bands)
    auto drawVoxelRidge = [&](qreal baseY, qreal amp, const QColor& col, int steps, int seed) {
        p.setBrush(col);
        const qreal stepW = static_cast<qreal>(w) / steps;
        for (int i = 0; i < steps; ++i) {
            const int hash = ((i * 73 + seed * 31) ^ (i * 19)) & 7;
            const qreal y = baseY - (hash / 7.0) * amp;
            p.drawRect(QRectF(i * stepW - 0.5, y, stepW + 1.2, h - y + 2));
        }
    };
    drawVoxelRidge(h * 0.68, h * 0.19, hillFar, 16, 3);
    drawVoxelRidge(h * 0.78, h * 0.15, hillMid, 12, 7);
    drawVoxelRidge(h * 0.87, h * 0.10, hillNear, 10, 11);

    // Theme-specific subtle foreground motifs (petals / emerald blocks / gears / cubes)
    if (key == "sakura_valley") {
        // Stylized voxel sakura canopy on right + drifting pink petals
        p.setBrush(QColor("#E99ABB"));
        p.setOpacity(0.85);
        p.drawRoundedRect(QRectF(w * 0.68, h * 0.46, w * 0.22, h * 0.12), 4, 4);
        p.drawRoundedRect(QRectF(w * 0.73, h * 0.38, w * 0.14, h * 0.10), 4, 4);
        p.setOpacity(0.55);
        for (int i = 0; i < 9; ++i) {
            p.drawRect(QRectF(w * (0.12 + i * 0.09), h * (0.34 + ((i * 17) % 5) * 0.09), 6, 4));
        }
        p.setOpacity(1.0);
    } else if (key == "create_gears") {
        // Subtle isometric gear rings on right
        p.setBrush(Qt::NoBrush);
        QColor ring = accentA; ring.setAlpha(90);
        p.setPen(QPen(ring, 5, Qt::DashLine));
        const qreal r1 = qMin(w, h) * 0.22;
        p.drawEllipse(QPointF(w * 0.78, h * 0.56), r1, r1);
        p.setPen(QPen(ring, 3));
        p.drawEllipse(QPointF(w * 0.78, h * 0.56), r1 * 0.55, r1 * 0.55);
        p.setPen(Qt::NoPen);
    } else {
        // Subtle floating isometric voxel accents
        QColor b1 = accentA; b1.setAlpha(75);
        QColor b2 = accentB; b2.setAlpha(65);
        p.setBrush(b1);
        p.drawRoundedRect(QRectF(w * 0.80, h * 0.50, 22, 22), 4, 4);
        p.setBrush(b2);
        p.drawRoundedRect(QRectF(w * 0.86, h * 0.42, 14, 14), 3, 3);
    }

    // Clean bottom vignette for readable overlay badges/text
    QLinearGradient vignette(0, h * 0.52, 0, h);
    vignette.setColorAt(0.0, QColor(14, 16, 19, 0));
    vignette.setColorAt(1.0, QColor(14, 16, 19, 170));
    p.fillRect(0, 0, w, h, vignette);

    // Subtle crisp inner border
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 24), 1.5));
    p.drawRoundedRect(QRectF(0.75, 0.75, w - 1.5, h - 1.5), 10.0, 10.0);

    return pm;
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
    } else if (key == "content" || key == "browse") {
        p.drawEllipse(QPointF(s * 0.44, s * 0.44), s * 0.25, s * 0.25);
        p.drawLine(QPointF(s * 0.63, s * 0.63), QPointF(s * 0.84, s * 0.84));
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

static QPixmap loadRoundedIconFromPath(const QString& path, int size) {
    if (path.isEmpty() || !QFile::exists(path)) return {};
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize orig = reader.size();
    if (orig.isValid() && (orig.width() > size * 2 || orig.height() > size * 2)) {
        QSize sc = orig;
        sc.scale(size * 2, size * 2, Qt::KeepAspectRatioByExpanding);
        reader.setScaledSize(sc);
    }
    const QImage img = reader.read();
    if (img.isNull()) return {};

    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, size, size), 6.0, 6.0);
    p.setClipPath(clip);
    const QPixmap scaled = QPixmap::fromImage(img).scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    p.drawPixmap((size - scaled.width()) / 2, (size - scaled.height()) / 2, scaled);
    return pm;
}

static ContentType toDisplayContentType(LocalContentType t) {
    switch (t) {
        case LocalContentType::Mod: return ContentType::Mod;
        case LocalContentType::ResourcePack: return ContentType::ResourcePack;
        case LocalContentType::ShaderPack: return ContentType::ShaderPack;
        case LocalContentType::DataPack: return ContentType::DataPack;
        case LocalContentType::World: return ContentType::WorldMap;
        case LocalContentType::TexturePack: return ContentType::TexturePack;
    }
    return ContentType::Mod;
}

QPixmap IconFactory::installedContentPixmap(const InstalledContentItem& item, int size) {
    if (!item.iconCachePath.isEmpty()) {
        const QPixmap custom = loadRoundedIconFromPath(item.iconCachePath, size);
        if (!custom.isNull()) return custom;
    }
    const QString col = item.iconColor.isEmpty() ? "#72D6A0" : item.iconColor;
    return projectPixmap(item.displayName.isEmpty() ? item.fileName : item.displayName,
                         col, toDisplayContentType(item.type), size);
}

QPixmap IconFactory::worldIconPixmap(const InstalledWorldItem& world, int size) {
    if (!world.iconPath.isEmpty()) {
        const QPixmap custom = loadRoundedIconFromPath(world.iconPath, size);
        if (!custom.isNull()) return custom;
    }
    return projectPixmap(world.displayName.isEmpty() ? world.folderName : world.displayName,
                         "#72D6A0", ContentType::WorldMap, size);
}

QColor IconFactory::providerAccentColor(ProviderId provider) {
    switch (provider) {
        case ProviderId::Modrinth:   return QColor("#1BD96A"); // Modrinth green accent
        case ProviderId::CurseForge: return QColor("#F16436"); // CurseForge orange accent
        case ProviderId::GitHub:     return QColor("#6E7781");
        case ProviderId::GitLab:     return QColor("#E24329");
        case ProviderId::DirectUrl:  return QColor("#3B82F6");
        case ProviderId::LocalFiles: return QColor("#64748B");
        default:                     return QColor("#6B7280");
    }
}

QPixmap IconFactory::providerIcon(ProviderId provider, int size) {
    const int s = qMax(10, size);
    QPixmap pm(s, s);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);

    const qreal u = static_cast<qreal>(s);
    const QColor accent = providerAccentColor(provider);

    if (provider == ProviderId::Modrinth) {
        // Crisp green rounded badge with stylized geometric M-ring / wrench glyph
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawEllipse(QRectF(u * 0.04, u * 0.04, u * 0.92, u * 0.92));

        p.setPen(QPen(QColor("#0F2418"), qMax(1.3, u * 0.13), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        QPainterPath path;
        path.moveTo(u * 0.27, u * 0.70);
        path.lineTo(u * 0.27, u * 0.34);
        path.lineTo(u * 0.50, u * 0.55);
        path.lineTo(u * 0.73, u * 0.34);
        path.lineTo(u * 0.73, u * 0.70);
        p.drawPath(path);
    } else if (provider == ProviderId::CurseForge) {
        // Crisp orange rounded badge with stylized anvil silhouette
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(u * 0.04, u * 0.04, u * 0.92, u * 0.92), u * 0.26, u * 0.26);

        p.setBrush(QColor("#FFFFFF"));
        QPainterPath anvil;
        anvil.moveTo(u * 0.18, u * 0.30);
        anvil.lineTo(u * 0.84, u * 0.30);
        anvil.lineTo(u * 0.72, u * 0.46);
        anvil.lineTo(u * 0.63, u * 0.46);
        anvil.lineTo(u * 0.67, u * 0.64);
        anvil.lineTo(u * 0.78, u * 0.74);
        anvil.lineTo(u * 0.28, u * 0.74);
        anvil.lineTo(u * 0.38, u * 0.64);
        anvil.lineTo(u * 0.41, u * 0.48);
        anvil.lineTo(u * 0.26, u * 0.46);
        anvil.closeSubpath();
        p.drawPath(anvil);
    } else if (provider == ProviderId::GitHub) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#24292F"));
        p.drawEllipse(QRectF(u * 0.04, u * 0.04, u * 0.92, u * 0.92));
        p.setBrush(QColor("#FFFFFF"));
        p.drawEllipse(QPointF(u * 0.50, u * 0.48), u * 0.22, u * 0.19);
        p.drawRect(QRectF(u * 0.38, u * 0.62, u * 0.24, u * 0.26));
    } else if (provider == ProviderId::GitLab) {
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        QPolygonF poly;
        poly << QPointF(u * 0.50, u * 0.86)
             << QPointF(u * 0.12, u * 0.46)
             << QPointF(u * 0.24, u * 0.14)
             << QPointF(u * 0.38, u * 0.44)
             << QPointF(u * 0.62, u * 0.44)
             << QPointF(u * 0.76, u * 0.14)
             << QPointF(u * 0.88, u * 0.46);
        p.drawPolygon(poly);
    } else if (provider == ProviderId::DirectUrl) {
        p.setPen(QPen(accent, qMax(1.3, u * 0.14), Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(u * 0.14, u * 0.32, u * 0.42, u * 0.36), u * 0.16, u * 0.16);
        p.drawRoundedRect(QRectF(u * 0.44, u * 0.32, u * 0.42, u * 0.36), u * 0.16, u * 0.16);
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(u * 0.10, u * 0.26, u * 0.80, u * 0.60), u * 0.14, u * 0.14);
        p.drawRoundedRect(QRectF(u * 0.10, u * 0.16, u * 0.36, u * 0.20), u * 0.08, u * 0.08);
    }

    return pm;
}

} // namespace hiko
