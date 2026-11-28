#include "Badge.h"
#include <QStyle>

namespace hiko {

Badge::Badge(const QString& text, BadgeTone tone, QWidget* parent) : QLabel(parent) {
    setObjectName("HikoBadge");
    setAlignment(Qt::AlignCenter);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    setBadge(text, tone);
}

void Badge::setBadge(const QString& text, BadgeTone tone) {
    setText(text);
    QString key = "neutral";
    switch (tone) {
        case BadgeTone::Green: key = "green"; break;
        case BadgeTone::Pink: key = "pink"; break;
        case BadgeTone::Warning: key = "warning"; break;
        case BadgeTone::Error: key = "error"; break;
        case BadgeTone::Info: key = "info"; break;
        case BadgeTone::Neutral:
        default: key = "neutral"; break;
    }
    setProperty("badgeTone", key);
    if (style()) {
        style()->unpolish(this);
        style()->polish(this);
    }
}

} // namespace hiko
