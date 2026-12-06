#include "SkinPreviewWidget.h"
#include "../core/LocalSkinService.h"
#include "../core/SkinModelGeometry.h"

#include <QFile>
#include <QFileInfo>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace hiko {

namespace {

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct ProjectedVertex {
    double sx = 0.0;
    double sy = 0.0;
    double invZ = 0.0;   // 1.0 / zCam
    double uOverZ = 0.0; // u / zCam
    double vOverZ = 0.0; // v / zCam
};

inline Vec3 rotateModelPoint(const Vec3& v, double cosY, double sinY, double cosP, double sinP) {
    // Yaw around +Y, then pitch around +X
    const double x1 = v.x * cosY + v.z * sinY;
    const double z1 = -v.x * sinY + v.z * cosY;
    const double y1 = v.y;
    const double y2 = y1 * cosP - z1 * sinP;
    const double z2 = y1 * sinP + z1 * cosP;
    return {x1, y2, z2};
}

inline double edgeFn(double ax, double ay, double bx, double by, double px, double py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

inline uchar clampU8(int v) {
    return static_cast<uchar>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

void rasterizeTriangle(QImage& outImg,
                       std::vector<float>& zBuf,
                       const QImage& tex,
                       ProjectedVertex v0,
                       ProjectedVertex v1,
                       ProjectedVertex v2,
                       int uMin, int uMax,
                       int vMin, int vMax,
                       double shade,
                       bool isOverlay,
                       bool allowBackface,
                       bool writeDepth) {
    double area = edgeFn(v0.sx, v0.sy, v1.sx, v1.sy, v2.sx, v2.sy);
    if (std::abs(area) < 1e-4) return;
    if (area < 0.0) {
        if (!allowBackface) return;
        std::swap(v1, v2);
        area = -area;
    }

    const int W = outImg.width();
    const int H = outImg.height();
    const int minX = std::max(0, static_cast<int>(std::floor(std::min({v0.sx, v1.sx, v2.sx}))));
    const int maxX = std::min(W - 1, static_cast<int>(std::ceil(std::max({v0.sx, v1.sx, v2.sx}))));
    const int minY = std::max(0, static_cast<int>(std::floor(std::min({v0.sy, v1.sy, v2.sy}))));
    const int maxY = std::min(H - 1, static_cast<int>(std::ceil(std::max({v0.sy, v1.sy, v2.sy}))));
    if (minX > maxX || minY > maxY) return;

    const double invArea = 1.0 / area;
    const uchar* texBase = tex.constBits();
    const int texStride = tex.bytesPerLine();
    uchar* dstBase = outImg.bits();
    const int dstStride = outImg.bytesPerLine();

    for (int py = minY; py <= maxY; ++py) {
        const double cy = py + 0.5;
        uchar* dstRow = dstBase + py * dstStride;
        float* zRow = zBuf.data() + static_cast<size_t>(py) * static_cast<size_t>(W);

        for (int px = minX; px <= maxX; ++px) {
            const double cx = px + 0.5;
            const double w0 = edgeFn(v1.sx, v1.sy, v2.sx, v2.sy, cx, cy);
            const double w1 = edgeFn(v2.sx, v2.sy, v0.sx, v0.sy, cx, cy);
            const double w2 = edgeFn(v0.sx, v0.sy, v1.sx, v1.sy, cx, cy);
            if (w0 < -1e-6 || w1 < -1e-6 || w2 < -1e-6) continue;

            const double b0 = w0 * invArea;
            const double b1 = w1 * invArea;
            const double b2 = w2 * invArea;

            const double invZ = b0 * v0.invZ + b1 * v1.invZ + b2 * v2.invZ;
            if (invZ <= 1e-8) continue;
            const float zCam = static_cast<float>(1.0 / invZ);
            if (zCam >= zRow[px]) continue;

            // Perspective-correct nearest-neighbor texel lookup strictly clamped to face UV bounds
            const double u = (b0 * v0.uOverZ + b1 * v1.uOverZ + b2 * v2.uOverZ) * zCam;
            const double v = (b0 * v0.vOverZ + b1 * v1.vOverZ + b2 * v2.vOverZ) * zCam;
            const int tx = std::clamp(static_cast<int>(std::floor(u)), uMin, uMax - 1);
            const int ty = std::clamp(static_cast<int>(std::floor(v)), vMin, vMax - 1);

            const uchar* tp = texBase + ty * texStride + tx * 4;
            const int srcR = tp[0];
            const int srcG = tp[1];
            const int srcB = tp[2];
            const int srcA = isOverlay ? tp[3] : 255; // Base layer is opaque like Minecraft SkinTextureDownloader
            if (isOverlay && srcA == 0) continue;

            const int litR = static_cast<int>(std::lround(srcR * shade));
            const int litG = static_cast<int>(std::lround(srcG * shade));
            const int litB = static_cast<int>(std::lround(srcB * shade));

            uchar* dp = dstRow + px * 4;
            if (!isOverlay || srcA == 255) {
                dp[0] = clampU8(litR);
                dp[1] = clampU8(litG);
                dp[2] = clampU8(litB);
                dp[3] = 255;
                if (writeDepth) zRow[px] = zCam;
            } else {
                // Translucent overlay pixel: SourceOver blend over existing color buffer
                const double a = srcA / 255.0;
                const double invA = 1.0 - a;
                const double dstA = dp[3] / 255.0;
                const double outA = a + dstA * invA;
                if (outA > 1e-6) {
                    const double outR = (litR * a + dp[0] * dstA * invA) / outA;
                    const double outG = (litG * a + dp[1] * dstA * invA) / outA;
                    const double outB = (litB * a + dp[2] * dstA * invA) / outA;
                    dp[0] = clampU8(static_cast<int>(std::lround(outR)));
                    dp[1] = clampU8(static_cast<int>(std::lround(outG)));
                    dp[2] = clampU8(static_cast<int>(std::lround(outB)));
                    dp[3] = clampU8(static_cast<int>(std::lround(outA * 255.0)));
                }
            }
        }
    }
}

void renderBoxPass(QImage& outImg,
                   std::vector<float>& zBuf,
                   const QImage& tex,
                   const SkinBoxPart& box,
                   double cosY, double sinY, double cosP, double sinP,
                   double camDist, double focalPx, double cx, double cy,
                   bool overlayBackfaceOnly,
                   bool overlayFrontfaceOnly) {
    const double hx = box.w * 0.5;
    const double hy = box.h * 0.5;
    const double hz = box.d * 0.5;

    const Vec3 corners[8] = {
        {box.cx - hx, box.cy + hy, box.cz + hz}, // 0: FTL
        {box.cx + hx, box.cy + hy, box.cz + hz}, // 1: FTR
        {box.cx + hx, box.cy - hy, box.cz + hz}, // 2: FBR
        {box.cx - hx, box.cy - hy, box.cz + hz}, // 3: FBL
        {box.cx - hx, box.cy + hy, box.cz - hz}, // 4: BTL
        {box.cx + hx, box.cy + hy, box.cz - hz}, // 5: BTR
        {box.cx + hx, box.cy - hy, box.cz - hz}, // 6: BBR
        {box.cx - hx, box.cy - hy, box.cz - hz}  // 7: BBL
    };

    Vec3 rot[8];
    double sx[8], sy[8], invZ[8];
    for (int i = 0; i < 8; ++i) {
        rot[i] = rotateModelPoint(corners[i], cosY, sinY, cosP, sinP);
        const double zCam = camDist - rot[i].z;
        invZ[i] = 1.0 / std::max(1.0, zCam);
        sx[i] = cx + rot[i].x * focalPx * invZ[i];
        sy[i] = cy - rot[i].y * focalPx * invZ[i];
    }

    const auto faces = SkinModelGeometry::buildFacesForBox(box);
    for (const auto& f : faces) {
        // Compute rotated normal for subtle view-independent directional lighting
        const Vec3 rn = rotateModelPoint({f.nx, f.ny, f.nz}, cosY, sinY, cosP, sinP);
        // Subtle key light from front-top-slightly-right (Minecraft inventory/skin viewer aesthetic)
        const double lx = 0.20, ly = 0.45, lz = 0.87;
        const double ndotl = std::clamp(rn.x * lx + rn.y * ly + rn.z * lz, -1.0, 1.0);
        const double lit = std::clamp(0.78 + 0.24 * std::max(0.0, ndotl) + (f.shade - 0.90) * 0.22, 0.72, 1.04);

        const double u0 = f.u0, v0 = f.v0, u1 = f.u1, v1 = f.v1;
        const int uMin = std::clamp(static_cast<int>(std::floor(std::min(u0, u1))), 0, 63);
        const int uMax = std::clamp(static_cast<int>(std::ceil(std::max(u0, u1))), uMin + 1, 64);
        const int vMin = std::clamp(static_cast<int>(std::floor(std::min(v0, v1))), 0, 63);
        const int vMax = std::clamp(static_cast<int>(std::ceil(std::max(v0, v1))), vMin + 1, 64);

        const double quadU[4] = {u0, u1, u1, u0};
        const double quadV[4] = {v0, v0, v1, v1};

        ProjectedVertex pv[4];
        for (int k = 0; k < 4; ++k) {
            const int ci = f.cornerIdx[k];
            pv[k].sx = sx[ci];
            pv[k].sy = sy[ci];
            pv[k].invZ = invZ[ci];
            pv[k].uOverZ = quadU[k] * invZ[ci];
            pv[k].vOverZ = quadV[k] * invZ[ci];
        }

        const double faceArea = edgeFn(pv[0].sx, pv[0].sy, pv[1].sx, pv[1].sy, pv[2].sx, pv[2].sy);
        if (box.isOverlay) {
            if (overlayBackfaceOnly && faceArea >= 0.0) continue;
            if (overlayFrontfaceOnly && faceArea <= 0.0) continue;
            const double ovShade = overlayBackfaceOnly ? (lit * 0.86) : lit;
            const bool writeDepth = overlayFrontfaceOnly;
            rasterizeTriangle(outImg, zBuf, tex, pv[0], pv[1], pv[2], uMin, uMax, vMin, vMax,
                              ovShade, true, overlayBackfaceOnly, writeDepth);
            rasterizeTriangle(outImg, zBuf, tex, pv[0], pv[2], pv[3], uMin, uMax, vMin, vMax,
                              ovShade, true, overlayBackfaceOnly, writeDepth);
        } else {
            if (faceArea <= 0.0) continue;
            rasterizeTriangle(outImg, zBuf, tex, pv[0], pv[1], pv[2], uMin, uMax, vMin, vMax,
                              lit, false, false, true);
            rasterizeTriangle(outImg, zBuf, tex, pv[0], pv[2], pv[3], uMin, uMax, vMin, vMax,
                              lit, false, false, true);
        }
    }
}

} // namespace

SkinPreviewWidget::SkinPreviewWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(210, 270);
    setCursor(Qt::OpenHandCursor);
    m_unavailableMessage = "Authentic Minecraft skin texture not loaded yet.";
    setToolTip("Drag to rotate 3D skin preview (360°)");
}

QImage SkinPreviewWidget::normalizeToModern64x64(const QImage& rawImg) {
    if (rawImg.isNull() || rawImg.width() != 64 || (rawImg.height() != 64 && rawImg.height() != 32)) {
        return {};
    }
    const QImage rgba = rawImg.convertToFormat(QImage::Format_RGBA8888);
    if (rgba.height() == 64) {
        return rgba;
    }

    // Legacy 64x32 image: route through LocalSkinService's exact Mojang 64x32 -> 64x64 UV converter!
    QByteArray rawRgba(64 * 32 * 4, '\0');
    for (int y = 0; y < 32; ++y) {
        std::memcpy(rawRgba.data() + y * 64 * 4, rgba.constScanLine(y), 64 * 4);
    }
    const QByteArray legacyPng = LocalSkinService::encodeRgbaPng(rawRgba, 64, 32);
    const auto val = LocalSkinService::validateAndNormalizeSkinPngBytes(legacyPng);
    if (!val.ok || val.normalizedPng64x64.isEmpty()) return {};
    QImage modern;
    if (!modern.loadFromData(val.normalizedPng64x64, "PNG")) return {};
    return modern.convertToFormat(QImage::Format_RGBA8888);
}

void SkinPreviewWidget::setSkinFromFile(const QString& pngPath, const QString& captionLabel) {
    m_captionLabel = captionLabel;
    if (pngPath.trimmed().isEmpty() || !QFileInfo::exists(pngPath)) {
        m_skinImg = QImage();
        m_unavailableMessage = "Default Minecraft skin textures are not cached locally yet.\n"
                               "Install any Minecraft version or click 'Fetch Official Skins'.";
        update();
        return;
    }
    QFile f(pngPath);
    if (f.open(QIODevice::ReadOnly)) {
        const auto val = LocalSkinService::validateAndNormalizeSkinPngBytes(f.read(LocalSkinService::kMaxSkinFileBytes + 1));
        if (val.ok && !val.normalizedPng64x64.isEmpty()) {
            QImage loaded;
            if (loaded.loadFromData(val.normalizedPng64x64, "PNG")) {
                m_skinImg = loaded.convertToFormat(QImage::Format_RGBA8888);
                m_unavailableMessage.clear();
                update();
                return;
            }
        }
    }
    QImage fallback(pngPath);
    m_skinImg = normalizeToModern64x64(fallback);
    if (m_skinImg.isNull()) {
        m_unavailableMessage = "Unable to decode skin PNG texture.";
    } else {
        m_unavailableMessage.clear();
    }
    update();
}

void SkinPreviewWidget::setSkinFromPngBytes(const QByteArray& pngBytes, const QString& captionLabel) {
    m_captionLabel = captionLabel;
    const auto val = LocalSkinService::validateAndNormalizeSkinPngBytes(pngBytes);
    if (val.ok && !val.normalizedPng64x64.isEmpty()) {
        QImage loaded;
        if (loaded.loadFromData(val.normalizedPng64x64, "PNG")) {
            m_skinImg = loaded.convertToFormat(QImage::Format_RGBA8888);
            m_unavailableMessage.clear();
            update();
            return;
        }
    }
    QImage img;
    if (!pngBytes.isEmpty() && img.loadFromData(pngBytes, "PNG")) {
        m_skinImg = normalizeToModern64x64(img);
    } else {
        m_skinImg = QImage();
    }
    if (m_skinImg.isNull()) {
        m_unavailableMessage = "Invalid Minecraft skin PNG data.";
    } else {
        m_unavailableMessage.clear();
    }
    update();
}

void SkinPreviewWidget::setUnavailableTexture(const QString& noticeMessage, const QString& captionLabel) {
    m_skinImg = QImage();
    m_unavailableMessage = noticeMessage;
    m_captionLabel = captionLabel;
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

QImage SkinPreviewWidget::renderSkinToImage(const QImage& skinImg,
                                            SkinModel model,
                                            bool showOverlays,
                                            double yawDeg,
                                            double pitchDeg,
                                            int width,
                                            int height,
                                            const QColor& bgColor) {
    if (width <= 4 || height <= 4) return {};
    const QImage tex = normalizeToModern64x64(skinImg);
    if (tex.isNull()) return {};

    QImage out(width, height, QImage::Format_RGBA8888);
    out.fill(bgColor);

    std::vector<float> zBuf(static_cast<size_t>(width) * static_cast<size_t>(height),
                            std::numeric_limits<float>::infinity());

    // Exact pinhole perspective camera: strict 1:1 aspect ratio so the character is NEVER stretched!
    constexpr double kCamDist = 72.0;
    constexpr double kFitWidth = 22.0;   // Generous horizontal margin around 16-unit wide Classic model
    constexpr double kFitHeight = 38.0;  // Generous vertical margin around 32-unit tall model (33 with Hat)
    const double pxPerUnit = std::min(width / kFitWidth, height / kFitHeight);
    const double focalPx = pxPerUnit * kCamDist;
    const double cx = width * 0.5;
    const double cy = height * 0.50;

    const double yawRad = yawDeg * M_PI / 180.0;
    const double pitchRad = pitchDeg * M_PI / 180.0;
    const double cosY = std::cos(yawRad), sinY = std::sin(yawRad);
    const double cosP = std::cos(pitchRad), sinP = std::sin(pitchRad);

    const auto parts = SkinModelGeometry::buildParts(model, showOverlays);

    // Pass 1: Opaque base body parts (writes color + exact per-pixel Z-buffer)
    for (const auto& box : parts) {
        if (box.isOverlay) continue;
        renderBoxPass(out, zBuf, tex, box, cosY, sinY, cosP, sinP, kCamDist, focalPx, cx, cy, false, false);
    }

    // Pass 2: Outer overlay layers (Hat, Jacket, Sleeves, Pants) — back faces first, then front faces,
    // depth-tested against base body so hollow hats/sleeves/jackets match real Minecraft!
    if (showOverlays) {
        for (const auto& box : parts) {
            if (!box.isOverlay) continue;
            renderBoxPass(out, zBuf, tex, box, cosY, sinY, cosP, sinP, kCamDist, focalPx, cx, cy, true, false);
        }
        for (const auto& box : parts) {
            if (!box.isOverlay) continue;
            renderBoxPass(out, zBuf, tex, box, cosY, sinY, cosP, sinP, kCamDist, focalPx, cx, cy, false, true);
        }
    }

    return out;
}

QPixmap SkinPreviewWidget::extractSkinHeadAvatarFromImage(const QImage& skinImg, int size) {
    if (skinImg.isNull() || skinImg.width() < 64 || skinImg.height() < 32) return {};
    const QImage rgba = skinImg.convertToFormat(QImage::Format_RGBA8888);

    QImage head = rgba.copy(8, 8, 8, 8);
    // Ensure opaque base head pixels (matching Minecraft SkinTextureDownloader)
    for (int y = 0; y < 8; ++y) {
        uchar* row = head.scanLine(y);
        for (int x = 0; x < 8; ++x) row[x * 4 + 3] = 255;
    }
    // Composite outer Hat overlay layer (40,8,8,8) onto base head face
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

    // Themed preview frame
    const QColor bg = palette().color(QPalette::Base);
    const QColor border = palette().color(QPalette::Mid);
    QPainterPath frame;
    frame.addRoundedRect(rect().adjusted(1, 1, -1, -1), 10, 10);
    p.fillPath(frame, bg);
    p.setPen(QPen(border, 1));
    p.drawPath(frame);

    const QRect renderRect = rect().adjusted(6, 6, -6, -26);

    if (m_skinImg.isNull()) {
        p.setPen(palette().color(QPalette::PlaceholderText));
        QFont f = font();
        f.setPointSizeF(qMax(8.5, f.pointSizeF() - 0.5));
        p.setFont(f);
        p.drawText(renderRect.adjusted(10, 10, -10, -10),
                   Qt::AlignCenter | Qt::TextWordWrap,
                   m_unavailableMessage.isEmpty()
                       ? QStringLiteral("Official Minecraft default skin textures are not cached locally yet.")
                       : m_unavailableMessage);
    } else {
        // Subtle ground shadow directly beneath feet (preserves 1:1 aspect ratio)
        const double pxPerUnit = std::min(renderRect.width() / 22.0, renderRect.height() / 38.0);
        const double shadowCy = renderRect.center().y() + 16.5 * pxPerUnit;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 38));
        p.drawEllipse(QPointF(renderRect.center().x(), shadowCy), 5.8 * pxPerUnit, 1.5 * pxPerUnit);

        const qreal dpr = devicePixelRatioF();
        const int rw = std::max(8, static_cast<int>(std::lround(renderRect.width() * dpr)));
        const int rh = std::max(8, static_cast<int>(std::lround(renderRect.height() * dpr)));
        QImage rendered = renderSkinToImage(m_skinImg, m_model, m_showOverlays, m_yawDeg, m_pitchDeg, rw, rh, Qt::transparent);
        rendered.setDevicePixelRatio(dpr);
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        p.drawImage(renderRect.topLeft(), rendered);
    }

    // Footer caption
    p.setPen(palette().color(QPalette::PlaceholderText));
    QFont f = font();
    f.setPointSizeF(qMax(8.0, f.pointSizeF() - 1.5));
    p.setFont(f);
    const QString label = m_captionLabel.isEmpty()
                              ? (m_skinImg.isNull() ? QStringLiteral("Texture Not Cached") : QStringLiteral("Minecraft Skin"))
                              : m_captionLabel;
    const QString cap = QString("%1 • %2 • Drag to rotate").arg(label, skinModelName(m_model));
    p.drawText(rect().adjusted(6, 0, -6, -6), Qt::AlignBottom | Qt::AlignHCenter, cap);
}

} // namespace hiko
