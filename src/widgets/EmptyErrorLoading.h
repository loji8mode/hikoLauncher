#pragma once

#include <QFrame>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace hiko {

class StatePlaceholderWidget : public QFrame {
    Q_OBJECT
public:
    enum class Kind { Empty, Error, Loading };

    explicit StatePlaceholderWidget(Kind kind,
                                    const QString& title,
                                    const QString& description,
                                    const QString& actionText = QString(),
                                    QWidget* parent = nullptr)
        : QFrame(parent) {
        setObjectName("SubPanel");
        auto* lay = new QVBoxLayout(this);
        lay->setContentsMargins(24, 24, 24, 24);
        lay->setSpacing(8);
        lay->setAlignment(Qt::AlignCenter);

        auto* titleLbl = new QLabel(title, this);
        titleLbl->setObjectName("SectionTitle");
        titleLbl->setAlignment(Qt::AlignCenter);

        auto* descLbl = new QLabel(description, this);
        descLbl->setObjectName("SecondaryText");
        descLbl->setWordWrap(true);
        descLbl->setAlignment(Qt::AlignCenter);
        descLbl->setMaximumWidth(460);

        lay->addWidget(titleLbl);
        lay->addWidget(descLbl);

        if (kind == Kind::Loading) {
            auto* bar = new QProgressBar(this);
            bar->setRange(0, 0);
            bar->setMaximumWidth(260);
            lay->addWidget(bar, 0, Qt::AlignCenter);
        } else if (!actionText.isEmpty()) {
            auto* btn = new QPushButton(actionText, this);
            btn->setObjectName(kind == Kind::Error ? "DangerBtn" : "PrimaryBtn");
            connect(btn, &QPushButton::clicked, this, &StatePlaceholderWidget::actionTriggered);
            lay->addWidget(btn, 0, Qt::AlignCenter);
        }
    }

signals:
    void actionTriggered();
};

} // namespace hiko
