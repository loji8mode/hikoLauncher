#pragma once

#include "../core/DataPaths.h"
#include <QString>

namespace hiko {

// Safe local image validation, downscaling, and managed copying for profile icons & covers (§14).
class ProfileMediaManager {
public:
    static QString importIconImage(const DataPaths& paths,
                                   const QString& profileId,
                                   const QString& sourceImagePath,
                                   QString* errorOut = nullptr);

    static QString importCoverImage(const DataPaths& paths,
                                    const QString& profileId,
                                    const QString& sourceImagePath,
                                    QString* errorOut = nullptr);

    static bool validateImageFile(const QString& sourceImagePath, QString* errorOut = nullptr);

private:
    static QString importManagedImage(const QString& destDir,
                                      const QString& profileId,
                                      const QString& sourceImagePath,
                                      int maxWidth,
                                      int maxHeight,
                                      QString* errorOut);
};

} // namespace hiko
