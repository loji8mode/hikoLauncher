#include "ProfileMediaManager.h"

#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QUuid>

namespace hiko {

static constexpr qint64 kMaxSourceImageBytes = 25LL * 1024 * 1024; // 25 MB safety limit
static constexpr int kMaxSourceDimension = 16384;

bool ProfileMediaManager::validateImageFile(const QString& sourceImagePath, QString* errorOut) {
    QFileInfo fi(sourceImagePath);
    if (!fi.exists() || !fi.isFile()) {
        if (errorOut) *errorOut = "Image file does not exist.";
        return false;
    }
    if (fi.size() <= 0) {
        if (errorOut) *errorOut = "Image file is empty.";
        return false;
    }
    if (fi.size() > kMaxSourceImageBytes) {
        if (errorOut) *errorOut = "Image file exceeds the 25 MB safety limit.";
        return false;
    }

    QImageReader reader(sourceImagePath);
    reader.setAutoTransform(true);
    if (!reader.canRead()) {
        if (errorOut) *errorOut = QString("Unsupported or damaged image file: %1").arg(reader.errorString());
        return false;
    }
    const QSize sz = reader.size();
    if (sz.isValid() && (sz.width() <= 0 || sz.height() <= 0 ||
                         sz.width() > kMaxSourceDimension || sz.height() > kMaxSourceDimension)) {
        if (errorOut) *errorOut = "Image dimensions are invalid or exceed safe limits.";
        return false;
    }
    return true;
}

QString ProfileMediaManager::importManagedImage(const QString& destDir,
                                                const QString& profileId,
                                                const QString& sourceImagePath,
                                                int maxWidth,
                                                int maxHeight,
                                                QString* errorOut) {
    if (!validateImageFile(sourceImagePath, errorOut)) {
        return {};
    }

    QImageReader reader(sourceImagePath);
    reader.setAutoTransform(true);

    // Downscale efficiently during decode so huge images never bloat RAM (§14, §17)
    const QSize origSize = reader.size();
    if (origSize.isValid() && (origSize.width() > maxWidth || origSize.height() > maxHeight)) {
        QSize target = origSize;
        target.scale(maxWidth, maxHeight, Qt::KeepAspectRatio);
        reader.setScaledSize(target);
    }

    QImage img = reader.read();
    if (img.isNull()) {
        if (errorOut) *errorOut = QString("Failed to decode image: %1").arg(reader.errorString());
        return {};
    }

    if (img.width() > maxWidth || img.height() > maxHeight) {
        img = img.scaled(maxWidth, maxHeight, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    if (!QDir().mkpath(destDir)) {
        if (errorOut) *errorOut = "Could not create managed media directory: " + destDir;
        return {};
    }

    const QString safeTag = DataPaths::isValidProfileId(profileId) ? profileId : "profile";
    const QString suffix = QUuid::createUuid().toString(QUuid::Id128).left(8);
    const QString outPath = QDir::cleanPath(destDir + "/" + safeTag + "-" + suffix + ".png");

    if (!img.save(outPath, "PNG")) {
        if (errorOut) *errorOut = "Failed to save managed image to: " + outPath;
        return {};
    }
    return outPath;
}

QString ProfileMediaManager::importIconImage(const DataPaths& paths,
                                             const QString& profileId,
                                             const QString& sourceImagePath,
                                             QString* errorOut) {
    return importManagedImage(paths.iconsDir(), profileId, sourceImagePath, 256, 256, errorOut);
}

QString ProfileMediaManager::importCoverImage(const DataPaths& paths,
                                              const QString& profileId,
                                              const QString& sourceImagePath,
                                              QString* errorOut) {
    return importManagedImage(paths.coversDir(), profileId, sourceImagePath, 1280, 720, errorOut);
}

} // namespace hiko
