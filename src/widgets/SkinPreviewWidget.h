#pragma once

#include "../core/Models.h"

#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QWidget>

namespace hiko {

// Lightweight native QPainter rotatable 3D-style Minecraft skin preview (§16, §27).
// Zero OpenGL / Qt3D / web-engine overhead; maps actual 64x64 skin UV regions onto
// depth-sorted 3D body parts with accurate Classic (4px arm) vs Slim (3px arm) geometry
// and optional outer overlay layers (Hat, Jacket, Sleeves, Pants).
class SkinPreviewWidget : public QWidget {
    Q_OBJECT
public:
    explicit SkinPreviewWidget(QWidget* parent = nullptr);

    void setSkinFromFile(const QString& pngPath);
    void setSkinFromPngBytes(const QByteArray& pngBytes);
    void clearToDefaultSkin();

    void setSkinModel(SkinModel model);
    SkinModel skinModel() const { return m_model; }

    void setShowOverlays(bool show);
    bool showOverlays() const { return m_showOverlays; }

    void setAngles(double yawDeg, double pitchDeg = 12.0);
    double yawDegrees() const { return m_yawDeg; }

    bool hasCustomTexture() const { return m_hasCustomSkin; }

    // Extract crisp pixel-art 8x8 Head + Hat overlay avatar from a managed 64x64 skin PNG (§16).
    static QPixmap extractSkinHeadAvatar(const QString& skinPngPath, int size = 28);
    static QPixmap extractSkinHeadAvatarFromImage(const QImage& skinImg, int size = 28);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    static QImage buildDefaultPlaceholderSkin();

    QImage m_skinImg;
    bool m_hasCustomSkin = false;
    SkinModel m_model = SkinModel::Classic;
    bool m_showOverlays = true;
    double m_yawDeg = -28.0;
    double m_pitchDeg = 12.0;
    bool m_dragging = false;
    QPoint m_lastDragPos;
};

} // namespace hiko
