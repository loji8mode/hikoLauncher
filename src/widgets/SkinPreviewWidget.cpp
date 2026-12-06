#include "SkinPreviewWidget.h"

#include <QFileInfo>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QTransform>

#include <algorithm>
#include <cmath>

namespace hiko {

namespace {

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct FaceQuad {
    QPointF dst[4];
    QRect srcRect;
    double depth = 0.0;
    double shade = 1.0;
    bool isOverlay = false;
};

Vec3 rotateVec(const Vec3& v, double cosY, double sinY, double cosP, double sinP) {
    // Yaw around Y axis (Minecraft +Z is front, +Y is up)
    const double x1 = v.x * cosY + v.z * sinY;
    const double z1 = -v.x * sinY + v.z * cosY;
    const double y1 = v.y;
    // Pitch around X axis
    const double y2 = y1 * cosP - z1 * sinP;
    const double z2 = y1 * sinP + z1 * cosP;
    return {x1, y2, z2};
}

// Minecraft box UV mapping: given box (w, h, d) in pixels and UV origin (u, v) on 64x64 texture:
// Top:    (u + d,         v,     w, d)
// Bottom: (u + d + w,     v,     w, d)
// Right:  (u,             v + d, d, h)  [box +X or -X depending on viewer — standard MC: +X is viewer left]
// Front:  (u + d,         v + d, w, h)
// Left:   (u + d + w,     v + d, d, h)
// Back:   (u + 2*d + w,   v + d, w, h)
void emitTexturedBox(QVector<FaceQuad>& out,
                     double cx, double cy, double cz,
                     double w, double h, double d,
                     int uvU, int uvV, int texW, int texH, int texD,
                     bool isOverlay,
                     double cosY, double sinY, double cosP, double sinP,
                     double scale, double centerX, double centerY) {
    const double hx = w * 0.5;
    const double hy = h * 0.5;
    const double hz = d * 0.5;

    // 8 corners in model space (+X right of screen when facing front, +Y up, +Z toward viewer)
    const Vec3 p[8] = {
        {cx - hx, cy + hy, cz + hz}, // 0: front-top-left
        {cx + hx, cy + hy, cz + hz}, // 1: front-top-right
        {cx + hx, cy - hy, cz + hz}, // 2: front-bottom-right
        {cx - hx, cy - hy, cz + hz}, // 3: front-bottom-left
        {cx - hx, cy + hy, cz - hz}, // 4: back-top-left
        {cx + hx, cy + hy, cz - hz}, // 5: back-top-right
        {cx + hx, cy - hy, cz - hz}, // 6: back-bottom-right
        {cx - hx, cy - hy, cz - hz}  // 7: back-bottom-left
    };

    Vec3 r[8];
    QPointF s[8];
    for (int i = 0; i < 8; ++i) {
        r[i] = rotateVec(p[i], cosY, sinY, cosP, sinP);
        // Subtle perspective projection
        const double persp = 1.0 / (1.0 - r[i].z * 0.0085);
        s[i] = QPointF(centerX + r[i].x * scale * persp,
                       centerY - r[i].y * scale * persp);
    }

    struct FaceDef {
        int idx[4]; // TL, TR, BR, BL in texture space
        QRect uv;
        double shade;
    };

    const FaceDef faces[6] = {
        // Front (+Z)
        {{0, 1, 2, 3}, QRect(uvU + texD, uvV + texD, texW, texH), 1.00},
        // Back (-Z)
        {{5, 4, 7, 6}, QRect(uvU + 2 * texD + texW, uvV + texD, texW, texH), 0.90},
        // Left side of model (-X, viewer's left -> Minecraft Right face UV at uvU)
        {{4, 0, 3, 7}, QRect(uvU, uvV + texD, texD, texH), 0.86},
        // Right side of model (+X, viewer's right -> Minecraft Left face UV at uvU + texD + texW)
        {{1, 5, 6, 2}, QRect(uvU + texD + texW, uvV + texD, texD, texH), 0.86},
        // Top (+Y)
        {{4, 5, 1, 0}, QRect(uvU + texD, uvV, texW, texD), 1.04},
        // Bottom (-Y)
        {{3, 2, 6, 7}, QRect(uvU + texD + texW, uvV, texW, texD), 0.72}
    };

    for (const auto& f : faces) {
        const QPointF& a = s[f.idx[0]];
        const QPointF& b = s[f.idx[1]];
        const QPointF& c = s[f.idx[2]];
        // 2D screen-space signed area (clockwise = facing viewer in Y-down screen coordinates)
        const double cross = (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x());
        if (!isOverlay && cross <= 0.0) continue;
        if (isOverlay && cross <= 0.0) continue;

        FaceQuad q;
        for (int k = 0; k < 4; ++k) q.dst[k] = s[f.idx[k]];
        q.srcRect = f.uv;
        q.depth = (r[f.idx[0]].z + r[f.idx[1]].z + r[f.idx[2]].z + r[f.idx[3]].z) * 0.25 + (isOverlay ? 0.18 : 0.0);
        q.shade = f.shade;
        q.isOverlay = isOverlay;
        out.push_back(q);
    }
}

} // namespace

SkinPreviewWidget::SkinPreviewWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(195, 250);
    setCursor(Qt::OpenHandCursor);
    m_skinImg = buildDefaultPlaceholderSkin();
    setToolTip("Drag horizontally to rotate skin preview (360°)");
}

QImage SkinPreviewWidget::buildDefaultPlaceholderSkin() {
    // Clean, neutral default placeholder skin texture (clearly labeled "Default Skin" in UI)
    QImage img(64, 64, QImage::Format_RGBA8888);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setPen(Qt::NoPen);
    // Head (skin tone + subtle hair + eyes)
    p.fillRect(0, 0, 32, 16, QColor("#C69C7B"));
    p.fillRect(8, 0, 8, 8, QColor("#4A3525"));  // hair top
    p.fillRect(0, 8, 32, 3, QColor("#4A3525")); // hair band
    p.fillRect(10, 12, 1, 1, QColor("#FFFFFF"));
    p.fillRect(11, 12, 1, 1, QColor("#3B6A9C"));
    p.fillRect(13, 12, 1, 1, QColor("#3B6A9C"));
    p.fillRect(14, 12, 1, 1, QColor("#FFFFFF"));
    p.fillRect(11, 14, 2, 1, QColor("#8F5B4A"));
    // Torso (hikoLauncher mint-green shirt)
    p.fillRect(16, 16, 24, 16, QColor("#4BA87A"));
    // Arms (right & left)
    p.fillRect(40, 16, 16, 16, QColor("#C69C7B"));
    p.fillRect(40, 20, 16, 4, QColor("#4BA87A"));
    p.fillRect(32, 48, 16, 16, QColor("#C69C7B"));
    p.fillRect(32, 52, 16, 4, QColor("#4BA87A"));
    // Legs (right & left)
    p.fillRect(0, 16, 16, 16, QColor("#3B4D6B"));
    p.fillRect(0, 29, 16, 3, QColor("#30363F"));
    p.fillRect(16, 48, 16, 16, QColor("#3B4D6B"));
    p.fillRect(16, 61, 16, 3, QColor("#30363F"));
    return img;
}

void SkinPreviewWidget::setSkinFromFile(const QString& pngPath) {
    if (pngPath.trimmed().isEmpty() || !QFileInfo::exists(pngPath)) {
        clearToDefaultSkin();
        return;
    }
    QImage img(pngPath);
    if (img.isNull() || img.width() != 64 || (img.height() != 64 && img.height() != 32)) {
        clearToDefaultSkin();
        return;
    }
    m_skinImg = img.convertToFormat(QImage::Format_RGBA8888);
    m_hasCustomSkin = true;
    update();
}

void SkinPreviewWidget::setSkinFromPngBytes(const QByteArray& pngBytes) {
    QImage img;
    if (pngBytes.isEmpty() || !img.loadFromData(pngBytes, "PNG")
        || img.width() != 64 || (img.height() != 64 && img.height() != 32)) {
        clearToDefaultSkin();
        return;
    }
    m_skinImg = img.convertToFormat(QImage::Format_RGBA8888);
    m_hasCustomSkin = true;
    update();
}

void SkinPreviewWidget::clearToDefaultSkin() {
    m_skinImg = buildDefaultPlaceholderSkin();
    m_hasCustomSkin = false;
    update();
}

void SkinPreviewWidget::setSkinModel(SkinModel model) {
    if (m_model == model) return;
    m_model = model;
    update();
}

void SkinPreviewWidget::setShowOverlays(bool show) {
    if (m_showOverlays == show) return;
    m_showOverlays = show;
    update();
}

void SkinPreviewWidget::setAngles(double yawDeg, double pitchDeg) {
    m_yawDeg = yawDeg;
    m_pitchDeg = qBound(-35.0, pitchDeg, 35.0);
    update();
}

QPixmap SkinPreviewWidget::extractSkinHeadAvatarFromImage(const QImage& skinImg, int size) {
    if (skinImg.isNull() || skinImg.width() < 64 || skinImg.height() < 32) return {};
    const QImage rgba = skinImg.convertToFormat(QImage::Format_RGBA8888);

    QImage head = rgba.copy(8, 8, 8, 8);
    // Composite outer Hat overlay layer (40,8,8,8) onto base head face!
    const QImage hat = rgba.copy(40, 8, 8, 8);
    {
        QPainter hp(&head);
        hp.setCompositionMode(QPainter::CompositionMode_SourceOver);
        hp.drawImage(0, 0, hat);
    }

    const QImage scaled = head.scaled(size, size, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    QPixmap out(size, size);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath clip;
    clip.addRoundedRect(QRectF(0, 0, size, size), qMax(4.0, size * 0.22), qMax(4.0, size * 0.22));
    p.setClipPath(clip);
    p.drawImage(0, 0, scaled);
    return out;
}

QPixmap SkinPreviewWidget::extractSkinHeadAvatar(const QString& skinPngPath, int size) {
    if (skinPngPath.trimmed().isEmpty() || !QFileInfo::exists(skinPngPath)) return {};
    QImage img(skinPngPath);
    if (img.isNull()) return {};
    return extractSkinHeadAvatarFromImage(img, size);
}

void SkinPreviewWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_lastDragPos = event->pos();
        setCursor(Qt::ClosedHandCursor);
    }
}

void SkinPreviewWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!m_dragging) return;
    const QPoint delta = event->pos() - m_lastDragPos;
    m_lastDragPos = event->pos();
    m_yawDeg += delta.x() * 1.1;
    m_pitchDeg = qBound(-32.0, m_pitchDeg + delta.y() * 0.45, 32.0);
    update();
}

void SkinPreviewWidget::mouseReleaseEvent(QMouseEvent*) {
    m_dragging = false;
    setCursor(Qt::OpenHandCursor);
}

void SkinPreviewWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    // Subtle themed backdrop card
    const QColor bg = palette().color(QPalette::Base);
    const QColor border = palette().color(QPalette::Mid);
    QPainterPath frame;
    frame.addRoundedRect(rect().adjusted(1, 1, -1, -1), 10, 10);
    p.fillPath(frame, bg);
    p.setPen(QPen(border, 1));
    p.drawPath(frame);

    const double cx = width() * 0.5;
    const double cy = height() * 0.50;
    const double scale = qMin(width() / 22.0, (height() - 32) / 36.0);

    // Subtle ground shadow ellipse
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 42));
    p.drawEllipse(QPointF(cx, cy + 16.5 * scale), 6.2 * scale, 1.8 * scale);

    const double yawRad = m_yawDeg * M_PI / 180.0;
    const double pitchRad = m_pitchDeg * M_PI / 180.0;
    const double cosY = std::cos(yawRad), sinY = std::sin(yawRad);
    const double cosP = std::cos(pitchRad), sinP = std::sin(pitchRad);

    const bool modern64 = (m_skinImg.height() >= 64);
    const int armW = (m_model == SkinModel::Slim) ? 3 : 4;
    const double armOffset = 4.0 + armW * 0.5;

    QVector<FaceQuad> quads;
    quads.reserve(96);

    // Base body parts (model Y: feet at -16, top of head at +16)
    emitTexturedBox(quads, 0.0, 12.0, 0.0, 8, 8, 8, 0, 0, 8, 8, 8, false, cosY, sinY, cosP, sinP, scale, cx, cy);                  // Head
    emitTexturedBox(quads, 0.0, 2.0, 0.0, 8, 12, 4, 16, 16, 8, 12, 4, false, cosY, sinY, cosP, sinP, scale, cx, cy);               // Body
    emitTexturedBox(quads, -armOffset, 2.0, 0.0, armW, 12, 4, 40, 16, armW, 12, 4, false, cosY, sinY, cosP, sinP, scale, cx, cy);  // Right Arm
    emitTexturedBox(quads, +armOffset, 2.0, 0.0, armW, 12, 4, modern64 ? 32 : 40, modern64 ? 48 : 16, armW, 12, 4, false, cosY, sinY, cosP, sinP, scale, cx, cy); // Left Arm
    emitTexturedBox(quads, -2.0, -10.0, 0.0, 4, 12, 4, 0, 16, 4, 12, 4, false, cosY, sinY, cosP, sinP, scale, cx, cy);             // Right Leg
    emitTexturedBox(quads, +2.0, -10.0, 0.0, 4, 12, 4, modern64 ? 16 : 0, modern64 ? 48 : 16, 4, 12, 4, false, cosY, sinY, cosP, sinP, scale, cx, cy); // Left Leg

    // Outer overlay layers (Hat, Jacket, Sleeves, Pants)
    if (m_showOverlays) {
        const double ov = 0.52;
        emitTexturedBox(quads, 0.0, 12.0, 0.0, 8 + ov * 2, 8 + ov * 2, 8 + ov * 2, 32, 0, 8, 8, 8, true, cosY, sinY, cosP, sinP, scale, cx, cy); // Hat
        if (modern64) {
            emitTexturedBox(quads, 0.0, 2.0, 0.0, 8 + ov, 12 + ov, 4 + ov, 16, 32, 8, 12, 4, true, cosY, sinY, cosP, sinP, scale, cx, cy);           // Jacket
            emitTexturedBox(quads, -armOffset, 2.0, 0.0, armW + ov, 12 + ov, 4 + ov, 40, 32, armW, 12, 4, true, cosY, sinY, cosP, sinP, scale, cx, cy); // Right Sleeve
            emitTexturedBox(quads, +armOffset, 2.0, 0.0, armW + ov, 12 + ov, 4 + ov, 48, 48, armW, 12, 4, true, cosY, sinY, cosP, sinP, scale, cx, cy); // Left Sleeve
            emitTexturedBox(quads, -2.0, -10.0, 0.0, 4 + ov, 12 + ov, 4 + ov, 0, 32, 4, 12, 4, true, cosY, sinY, cosP, sinP, scale, cx, cy);          // Right Pants
            emitTexturedBox(quads, +2.0, -10.0, 0.0, 4 + ov, 12 + ov, 4 + ov, 0, 48, 4, 12, 4, true, cosY, sinY, cosP, sinP, scale, cx, cy);          // Left Pants
        }
    }

    // Painter's algorithm: back-to-front depth sort
    std::stable_sort(quads.begin(), quads.end(), [](const FaceQuad& a, const FaceQuad& b) {
        return a.depth < b.depth;
    });

    p.setRenderHint(QPainter::SmoothPixmapTransform, false); // Crisp Minecraft pixel art!
    for (const auto& q : quads) {
        const QImage patch = m_skinImg.copy(q.srcRect);
        if (patch.isNull()) continue;
        // Skip completely transparent overlay faces for speed & clean look
        if (q.isOverlay) {
            bool anyOpaque = false;
            for (int y = 0; y < patch.height() && !anyOpaque; ++y) {
                const auto* row = reinterpret_cast<const uchar*>(patch.constScanLine(y));
                for (int x = 0; x < patch.width(); ++x) {
                    if (row[x * 4 + 3] > 0) { anyOpaque = true; break; }
                }
            }
            if (!anyOpaque) continue;
        }

        const QPolygonF srcPoly({
            QPointF(0, 0),
            QPointF(patch.width(), 0),
            QPointF(patch.width(), patch.height()),
            QPointF(0, patch.height())
        });
        const QPolygonF dstPoly({q.dst[0], q.dst[1], q.dst[2], q.dst[3]});
        QTransform xf;
        if (!QTransform::quadToQuad(srcPoly, dstPoly, xf)) continue;

        p.save();
        p.setTransform(xf, true);
        p.drawImage(0, 0, patch);
        if (!q.isOverlay && q.shade < 0.99) {
            const int alpha = qBound(0, static_cast<int>((1.0 - q.shade) * 180.0), 90);
            p.fillRect(QRectF(0, 0, patch.width(), patch.height()), QColor(0, 0, 0, alpha));
        }
        p.restore();
    }

    // Footer hint caption
    p.setPen(palette().color(QPalette::PlaceholderText));
    QFont f = font();
    f.setPointSizeF(qMax(8.0, f.pointSizeF() - 1.5));
    p.setFont(f);
    const QString cap = QString("%1 • %2 • Drag to rotate")
                            .arg(m_hasCustomSkin ? "Custom Skin" : "Default Skin",
                                 m_model == SkinModel::Slim ? "Slim (3px)" : "Classic (4px)");
    p.drawText(rect().adjusted(6, 0, -6, -6), Qt::AlignBottom | Qt::AlignHCenter, cap);
}

} // namespace hiko
