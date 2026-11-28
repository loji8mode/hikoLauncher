#pragma once

#include "../core/Models.h"
#include <QApplication>
#include <QColor>
#include <QObject>
#include <QString>

namespace hiko {

struct ThemePalette {
    bool isDark = true;
    QString bgMain;
    QString bgSecondary;
    QString bgSurface;
    QString bgHover;
    QString bgSelected;
    QString border;
    QString borderStrong;
    QString textPrimary;
    QString textSecondary;
    QString textMuted;
    QString accentGreen;
    QString accentGreenHover;
    QString accentGreenText;
    QString accentGreenSoft;
    QString accentPink;
    QString accentPinkHover;
    QString accentPinkText;
    QString accentPinkSoft;
    QString primaryAction;
    QString primaryActionHover;
    QString primaryActionText;
    QString warning;
    QString warningSoft;
    QString error;
    QString errorSoft;
    QString info;
    QString infoSoft;
};

class ThemeManager : public QObject {
    Q_OBJECT
public:
    explicit ThemeManager(QObject* parent = nullptr);

    static ThemePalette buildPalette(ThemeMode mode, AccentPreset accent);
    void applyTheme(QApplication* app, const GlobalSettings& settings);
    const ThemePalette& currentPalette() const { return m_palette; }

signals:
    void themeChanged(const ThemePalette& palette);

private:
    QString buildStylesheet(const ThemePalette& p, const GlobalSettings& settings) const;
    ThemePalette m_palette;
};

} // namespace hiko
