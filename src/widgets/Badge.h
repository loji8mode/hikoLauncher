#pragma once

#include <QLabel>
#include <QString>

namespace hiko {

enum class BadgeTone {
    Neutral,
    Green,
    Pink,
    Warning,
    Error,
    Info
};

class Badge : public QLabel {
    Q_OBJECT
public:
    explicit Badge(const QString& text, BadgeTone tone = BadgeTone::Neutral, QWidget* parent = nullptr);
    void setBadge(const QString& text, BadgeTone tone);
};

} // namespace hiko
