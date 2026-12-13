#include "ThemeManager.h"

#include <QFont>
#include <QPalette>
#include <QStyleFactory>
#include <QStyleHints>

namespace hiko {

ThemeManager::ThemeManager(QObject* parent) : QObject(parent) {
    m_palette = buildPalette(ThemeMode::Dark, AccentPreset::BalancedMintSakura);
}

ThemePalette ThemeManager::buildPalette(ThemeMode mode, AccentPreset accent) {
    bool dark = true;
    if (mode == ThemeMode::Light) {
        dark = false;
    } else if (mode == ThemeMode::System) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
        if (auto* hints = QGuiApplication::styleHints()) {
            dark = (hints->colorScheme() != Qt::ColorScheme::Light);
        }
#else
        if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
            dark = (app->palette().color(QPalette::Window).lightness() < 128);
        }
#endif
    }

    ThemePalette p;
    p.isDark = dark;

    if (dark) {
        p.bgMain = "#15171A";
        p.bgSecondary = "#1C1F23";
        p.bgSurface = "#25292E";
        p.bgHover = "#2D3238";
        p.bgSelected = "#30363D";
        p.border = "#343A40";
        p.borderStrong = "#464E56";
        p.textPrimary = "#F0F2F4";
        p.textSecondary = "#A1A8B0";
        p.textMuted = "#777F88";

        p.accentGreen = "#72D6A0";
        p.accentGreenHover = "#87DFB0";
        p.accentGreenText = "#101914";
        p.accentGreenSoft = "rgba(114, 214, 160, 0.14)";

        p.accentPink = "#E99ABB";
        p.accentPinkHover = "#F1B0CB";
        p.accentPinkText = "#1D1117";
        p.accentPinkSoft = "rgba(233, 154, 187, 0.15)";

        p.warning = "#E6B86A";
        p.warningSoft = "rgba(230, 184, 106, 0.15)";
        p.error = "#E57373";
        p.errorSoft = "rgba(229, 115, 115, 0.16)";
        p.info = "#7EB6E8";
        p.infoSoft = "rgba(126, 182, 232, 0.15)";
    } else {
        p.bgMain = "#F5F7F9";
        p.bgSecondary = "#EBEEF2";
        p.bgSurface = "#FFFFFF";
        p.bgHover = "#EFF3F6";
        p.bgSelected = "#E4EAEF";
        p.border = "#D5DCE3";
        p.borderStrong = "#B8C2CC";
        p.textPrimary = "#1B1F24";
        p.textSecondary = "#525B65";
        p.textMuted = "#76818D";

        p.accentGreen = "#2EA36B";
        p.accentGreenHover = "#268E5C";
        p.accentGreenText = "#FFFFFF";
        p.accentGreenSoft = "rgba(46, 163, 107, 0.12)";

        p.accentPink = "#C85A89";
        p.accentPinkHover = "#B44B78";
        p.accentPinkText = "#FFFFFF";
        p.accentPinkSoft = "rgba(200, 90, 137, 0.12)";

        p.warning = "#B5791E";
        p.warningSoft = "rgba(181, 121, 30, 0.12)";
        p.error = "#C94040";
        p.errorSoft = "rgba(201, 64, 64, 0.12)";
        p.info = "#2E6FB3";
        p.infoSoft = "rgba(46, 111, 179, 0.12)";
    }

    if (accent == AccentPreset::PinkPrimary) {
        p.primaryAction = p.accentPink;
        p.primaryActionHover = p.accentPinkHover;
        p.primaryActionText = p.accentPinkText;
    } else {
        p.primaryAction = p.accentGreen;
        p.primaryActionHover = p.accentGreenHover;
        p.primaryActionText = p.accentGreenText;
    }

    return p;
}

void ThemeManager::applyTheme(QApplication* app, const GlobalSettings& settings) {
    if (!app) return;
    m_palette = buildPalette(settings.themeMode, settings.accentPreset);

    app->setStyle(QStyleFactory::create("Fusion"));

    QPalette qp;
    qp.setColor(QPalette::Window, QColor(m_palette.bgMain));
    qp.setColor(QPalette::WindowText, QColor(m_palette.textPrimary));
    qp.setColor(QPalette::Base, QColor(m_palette.bgSurface));
    qp.setColor(QPalette::AlternateBase, QColor(m_palette.bgSecondary));
    qp.setColor(QPalette::ToolTipBase, QColor(m_palette.bgSurface));
    qp.setColor(QPalette::ToolTipText, QColor(m_palette.textPrimary));
    qp.setColor(QPalette::Text, QColor(m_palette.textPrimary));
    qp.setColor(QPalette::Button, QColor(m_palette.bgSurface));
    qp.setColor(QPalette::ButtonText, QColor(m_palette.textPrimary));
    qp.setColor(QPalette::Highlight, QColor(m_palette.bgSelected));
    qp.setColor(QPalette::HighlightedText, QColor(m_palette.textPrimary));
    qp.setColor(QPalette::PlaceholderText, QColor(m_palette.textMuted));
    app->setPalette(qp);

    QFont f = app->font();
    const double scale = qBound(85, settings.uiScalePercent, 125) / 100.0;
    f.setPointSizeF((settings.compactLayout ? 9.5 : 10.0) * scale);
    app->setFont(f);

    app->setStyleSheet(buildStylesheet(m_palette, settings));
    emit themeChanged(m_palette);
}

QString ThemeManager::buildStylesheet(const ThemePalette& p, const GlobalSettings& settings) const {
    const int padV = settings.compactLayout ? 5 : 7;
    const int padH = settings.compactLayout ? 10 : 13;

    QString qss = QString(R"(
        QWidget {
            color: %1;
            selection-background-color: %2;
            selection-color: %3;
        }
        QMainWindow, QDialog {
            background-color: %4;
        }
        QFrame#Sidebar {
            background-color: %5;
            border-right: 1px solid %6;
        }
        QFrame#TopBar {
            background-color: %5;
            border-bottom: 1px solid %6;
        }
        QFrame#LaunchDock {
            background-color: %5;
            border-top: 1px solid %6;
        }
        QFrame#Card, QFrame#SurfacePanel {
            background-color: %7;
            border: 1px solid %6;
            border-radius: 9px;
        }
        QFrame#Card:hover {
            border-color: %8;
        }
        QFrame#SelectedCard {
            background-color: %7;
            border: 1px solid %9;
            border-radius: 9px;
        }
        QFrame#SubPanel {
            background-color: %5;
            border: 1px solid %6;
            border-radius: 8px;
        }
        QFrame#BannerWarning {
            background-color: %10;
            border: 1px solid %11;
            border-radius: 7px;
        }
        QFrame#BannerError {
            background-color: %12;
            border: 1px solid %13;
            border-radius: 7px;
        }
        QFrame#BannerInfo {
            background-color: %14;
            border: 1px solid %15;
            border-radius: 7px;
        }
        QFrame#BannerSuccess {
            background-color: %16;
            border: 1px solid %17;
            border-radius: 7px;
        }
        QLabel#PageTitle {
            font-size: 16px;
            font-weight: 700;
            color: %1;
        }
        QLabel#SectionTitle {
            font-size: 13px;
            font-weight: 700;
            color: %1;
        }
        QLabel#SecondaryText {
            color: %18;
        }
        QLabel#MutedText {
            color: %19;
            font-size: 11px;
        }
        QLabel#HeroTitle {
            font-size: 20px;
            font-weight: 700;
            color: %1;
        }
    )").arg(p.textPrimary, p.bgSelected, p.textPrimary,
            p.bgMain, p.bgSecondary, p.border, p.bgSurface, p.borderStrong,
            p.accentGreen, p.warningSoft, p.warning, p.errorSoft, p.error,
            p.infoSoft, p.info, p.accentGreenSoft, p.accentGreen,
            p.textSecondary, p.textMuted);

    qss += QString(R"(
        QPushButton {
            background-color: %1;
            color: %2;
            border: 1px solid %3;
            border-radius: 6px;
            padding: %4px %5px;
            font-weight: 500;
        }
        QPushButton:hover {
            background-color: %6;
            border-color: %7;
        }
        QPushButton:pressed {
            background-color: %8;
        }
        QPushButton:disabled {
            opacity: 0.5;
            color: %9;
        }
        QPushButton#PrimaryBtn {
            background-color: %10;
            color: %11;
            border: 1px solid %10;
            font-weight: 700;
        }
        QPushButton#PrimaryBtn:hover {
            background-color: %12;
            border-color: %12;
        }
        QPushButton#PlayBtn {
            background-color: %10;
            color: %11;
            border: 1px solid %10;
            border-radius: 8px;
            font-size: 14px;
            font-weight: 700;
            padding: 9px 22px;
        }
        QPushButton#PlayBtn:hover {
            background-color: %12;
            border-color: %12;
        }
        QPushButton#PinkBtn {
            background-color: %13;
            color: %14;
            border: 1px solid %13;
            font-weight: 700;
        }
        QPushButton#PinkBtn:hover {
            background-color: %15;
            border-color: %15;
        }
        QPushButton#DangerBtn {
            background-color: %16;
            color: %17;
            border: 1px solid %17;
            font-weight: 600;
        }
        QPushButton#DangerBtn:hover {
            background-color: %17;
            color: #FFFFFF;
        }
        QPushButton#GhostBtn {
            background-color: transparent;
            border: 1px solid transparent;
            color: %18;
        }
        QPushButton#GhostBtn:hover {
            background-color: %6;
            color: %2;
        }
        QPushButton#NavBtn {
            background-color: transparent;
            border: 1px solid transparent;
            border-radius: 7px;
            text-align: left;
            padding: 9px 12px;
            color: %18;
            font-weight: 500;
            font-size: 13px;
        }
        QPushButton#NavBtn:hover {
            background-color: %6;
            color: %2;
        }
        QPushButton#NavBtn[active="true"] {
            background-color: %19;
            border: 1px solid %10;
            color: %2;
            font-weight: 700;
        }
        QPushButton#MiniBtn {
            background-color: %1;
            color: %2;
            border: 1px solid %3;
            border-radius: 6px;
            padding: 2px 7px;
            font-size: 11px;
            font-weight: 600;
        }
        QPushButton#MiniBtn:hover {
            background-color: %6;
            border-color: %7;
        }
        QPushButton#MiniPrimaryBtn {
            background-color: %10;
            color: %11;
            border: 1px solid %10;
            border-radius: 6px;
            padding: 2px 8px;
            font-size: 11px;
            font-weight: 700;
        }
        QPushButton#MiniPrimaryBtn:hover {
            background-color: %12;
            border-color: %12;
        }
        QPushButton#AccountDockBtn {
            background-color: %1;
            border: 1px solid %3;
            border-radius: 8px;
            text-align: left;
            padding: 4px 10px;
            color: %2;
            font-size: 12px;
        }
        QPushButton#AccountDockBtn:hover {
            background-color: %6;
            border-color: %13;
        }
        QPushButton#CategoryTab {
            background-color: %1;
            border: 1px solid %3;
            border-radius: 7px;
            padding: 6px 14px;
            font-weight: 600;
            color: %18;
        }
        QPushButton#CategoryTab:hover {
            background-color: %6;
            color: %2;
        }
        QPushButton#CategoryTab:checked {
            background-color: %19;
            border-color: %10;
            color: %2;
        }
        QPushButton#LinkTitleBtn {
            background-color: transparent;
            border: none;
            padding: 0px;
            font-size: 13px;
            font-weight: 700;
            color: %2;
            text-align: left;
        }
        QPushButton#LinkTitleBtn:hover {
            color: %10;
        }
        QPushButton#FilterChip {
            background-color: %1;
            border: 1px solid %3;
            border-radius: 13px;
            padding: 4px 10px;
            font-size: 12px;
            color: %18;
        }
        QPushButton#FilterChip:checked {
            background-color: %19;
            border-color: %10;
            color: %2;
            font-weight: 600;
        }
        QSplitter::handle {
            background-color: transparent;
        }
        QSplitter::handle:hover {
            background-color: %3;
            border-radius: 2px;
        }
    )").arg(p.bgSurface, p.textPrimary, p.border).arg(padV).arg(padH)
       .arg(p.bgHover, p.borderStrong, p.bgSelected, p.textMuted,
            p.primaryAction, p.primaryActionText, p.primaryActionHover,
            p.accentPink, p.accentPinkText, p.accentPinkHover,
            p.errorSoft, p.error, p.textSecondary, p.accentGreenSoft);

    qss += QString(R"(
        QLineEdit, QComboBox, QSpinBox, QPlainTextEdit, QTextEdit {
            background-color: %1;
            color: %2;
            border: 1px solid %3;
            border-radius: 6px;
            padding: 5px 9px;
        }
        QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QPlainTextEdit:focus, QTextEdit:focus {
            border-color: %4;
        }
        QComboBox::drop-down {
            border: none;
            width: 22px;
        }
        QComboBox QAbstractItemView {
            background-color: %1;
            color: %2;
            border: 1px solid %5;
            selection-background-color: %6;
            selection-color: %2;
        }
        QTabWidget::pane {
            border: 1px solid %3;
            border-radius: 8px;
            background-color: %7;
            top: -1px;
        }
        QTabBar::tab {
            background-color: %8;
            color: %9;
            border: 1px solid %3;
            border-bottom: none;
            border-top-left-radius: 6px;
            border-top-right-radius: 6px;
            padding: 6px 13px;
            margin-right: 3px;
        }
        QTabBar::tab:selected {
            background-color: %1;
            color: %2;
            border-bottom: 2px solid %4;
            font-weight: 600;
        }
        QTabBar::tab:hover:!selected {
            background-color: %6;
            color: %2;
        }
        QTableWidget, QTreeWidget, QListWidget {
            background-color: %1;
            alternate-background-color: %8;
            color: %2;
            border: 1px solid %3;
            border-radius: 8px;
            gridline-color: %3;
            outline: none;
        }
        QTableWidget::item, QListWidget::item {
            padding: 5px 6px;
        }
        QTableWidget::item:selected, QListWidget::item:selected {
            background-color: %10;
            color: %2;
        }
        QHeaderView::section {
            background-color: %8;
            color: %9;
            padding: 6px 8px;
            border: none;
            border-right: 1px solid %3;
            border-bottom: 1px solid %3;
            font-weight: 600;
        }
        QProgressBar {
            background-color: %8;
            border: 1px solid %3;
            border-radius: 5px;
            text-align: center;
            color: %2;
            min-height: 14px;
        }
        QProgressBar::chunk {
            background-color: %11;
            border-radius: 4px;
        }
        QScrollArea {
            border: none;
            background: transparent;
        }
        QScrollBar:vertical {
            background: transparent;
            width: 9px;
            margin: 2px;
        }
        QScrollBar::handle:vertical {
            background: %5;
            border-radius: 4px;
            min-height: 28px;
        }
        QScrollBar::handle:vertical:hover {
            background: %9;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
            height: 0px; width: 0px;
        }
        QScrollBar:horizontal {
            background: transparent;
            height: 9px;
            margin: 2px;
        }
        QScrollBar::handle:horizontal {
            background: %5;
            border-radius: 4px;
            min-width: 28px;
        }
        QMenu {
            background-color: %1;
            color: %2;
            border: 1px solid %5;
            border-radius: 7px;
            padding: 4px;
        }
        QMenu::item {
            padding: 6px 20px 6px 12px;
            border-radius: 5px;
        }
        QMenu::item:selected {
            background-color: %6;
            color: %2;
        }
        QMenu::separator {
            height: 1px;
            background: %3;
            margin: 4px 8px;
        }
        QCheckBox::indicator, QRadioButton::indicator {
            width: 16px;
            height: 16px;
            border-radius: 4px;
            border: 1px solid %5;
            background-color: %1;
        }
        QRadioButton::indicator {
            border-radius: 8px;
        }
        QCheckBox::indicator:checked, QRadioButton::indicator:checked {
            background-color: %11;
            border-color: %11;
        }
        QSlider::groove:horizontal {
            height: 6px;
            background: %3;
            border-radius: 3px;
        }
        QSlider::handle:horizontal {
            background: %11;
            width: 15px;
            height: 15px;
            margin: -5px 0;
            border-radius: 7px;
        }
        QToolTip {
            background-color: %1;
            color: %2;
            border: 1px solid %5;
            padding: 5px 8px;
            border-radius: 5px;
        }
        QLabel#HikoBadge {
            border-radius: 10px;
            padding: 2px 8px;
            font-size: 11px;
            font-weight: 600;
            background-color: %8;
            color: %9;
            border: 1px solid %3;
        }
    )").arg(p.bgSurface, p.textPrimary, p.border, p.accentPink, p.borderStrong,
            p.bgHover, p.bgMain, p.bgSecondary, p.textSecondary, p.accentPinkSoft,
            p.accentGreen);

    qss += QString(R"(
        QLabel#HikoBadge[badgeTone="green"] {
            background-color: %1; color: %2; border: 1px solid %2;
        }
        QLabel#HikoBadge[badgeTone="pink"] {
            background-color: %3; color: %4; border: 1px solid %4;
        }
        QLabel#HikoBadge[badgeTone="warning"] {
            background-color: %5; color: %6; border: 1px solid %6;
        }
        QLabel#HikoBadge[badgeTone="error"] {
            background-color: %7; color: %8; border: 1px solid %8;
        }
        QLabel#HikoBadge[badgeTone="info"] {
            background-color: %9; color: %10; border: 1px solid %10;
        }
    )").arg(p.accentGreenSoft, p.accentGreen,
            p.accentPinkSoft, p.accentPink,
            p.warningSoft, p.warning,
            p.errorSoft, p.error,
            p.infoSoft, p.info);

    return qss;
}

} // namespace hiko
