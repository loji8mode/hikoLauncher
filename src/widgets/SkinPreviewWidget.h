#pragma once

#include "../core/Models.h"

#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QPoint>
#include <QString>
#include <QWidget>

namespace hiko {

// Pixel-perfect software Z-buffered 3D Minecraft Java Edition skin renderer (v0.3.4).
// Uses exact Minecraft PlayerModel geometry (32 model units tall, Classic 4px / Slim 3px arms,
// Hat +0.5 / Jacket+Sleeves+Pants +0.25 CubeDeformation), exact ModelPart$Cube UV mapping,
// true pinhole perspective (1:1 aspect ratio, never stretches), 1/w perspective-correct
// nearest-neighbor texel sampling, and per-pixel Z-buffering — zero OpenGL / WebEngine overhead.
class SkinPreviewWidget : public QWidget {
    Q_OBJECT
public:
    explicit SkinPreviewWidget(QWidget* parent = nullptr);

    void setSkinFromFile(const QString& pngPath, const QString& captionLabel = QString());
    void setSkinFromPngBytes(const QByteArray& pngBytes, const QString& captionLabel = QString());
    void setUnavailableTexture(const QString& noticeMessage, const QString& captionLabel = QString());

    void setSkinModel(SkinModel model);
    SkinModel skinModel() const { return m_model; }

    void setShowOverlays(bool show);
    bool showOverlays() const { return m_showOverlays; }

    void setAngles(double yawDeg, double pitchDeg = 10.0);
    double yawDegrees() const { return m_yawDeg; }
    double pitchDegrees() const { return m_pitchDeg; }

    bool hasValidTexture() const { return !m_skinImg.isNull(); }

    // Pure software Z-buffered 3D render helper (usable by both paintEvent and automated tests)
    static QImage renderSkinToImage(const QImage& skinImg,
                                    SkinModel model,
                                    bool showOverlays,
                                    double yawDeg,
                                    double pitchDeg,
                                    int width,
                                    int height,
                                    const QColor& bgColor = Qt::transparent);

    // Extract crisp pixel-art 8x8 Head + Hat overlay avatar from any 64x64 or 64x32 skin PNG.
    static QPixmap extractSkinHeadAvatar(const QString& skinPngPath, int size = 28);
    static QPixmap extractSkinHeadAvatarFromImage(const QImage& skinImg, int size = 28);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    static QImage normalizeToModern64x64(const QImage& rawImg);

    QImage m_skinImg;
    QString m_captionLabel;
    QString m_unavailableMessage;
    SkinModel m_model = SkinModel::Classic;
    bool m_showOverlays = true;
    double m_yawDeg = -28.0;
    double m_pitchDeg = 10.0;
    bool m_dragging = false;
    QPoint m_lastDragPos;
};

} // namespace hiko
