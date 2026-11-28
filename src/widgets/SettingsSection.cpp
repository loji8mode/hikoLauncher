#include "SettingsSection.h"

namespace hiko {

SettingsSection::SettingsSection(const QString& title, const QString& subtitle, QWidget* parent)
    : QFrame(parent) {
    setObjectName("Card");
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    auto* t = new QLabel(title, this);
    t->setObjectName("SectionTitle");
    root->addWidget(t);

    if (!subtitle.isEmpty()) {
        auto* sub = new QLabel(subtitle, this);
        sub->setObjectName("SecondaryText");
        sub->setWordWrap(true);
        root->addWidget(sub);
    }

    m_body = new QVBoxLayout();
    m_body->setSpacing(10);
    root->addLayout(m_body);
}

void SettingsSection::addRow(const QString& label, const QString& helpText, QWidget* control) {
    auto* row = new QHBoxLayout();
    row->setSpacing(12);

    auto* left = new QVBoxLayout();
    left->setSpacing(2);
    auto* lbl = new QLabel(label, this);
    lbl->setStyleSheet("font-weight: 600;");
    left->addWidget(lbl);
    if (!helpText.isEmpty()) {
        auto* help = new QLabel(helpText, this);
        help->setObjectName("MutedText");
        help->setWordWrap(true);
        left->addWidget(help);
    }

    row->addLayout(left, 1);
    row->addWidget(control, 0, Qt::AlignRight | Qt::AlignVCenter);
    m_body->addLayout(row);
}

void SettingsSection::addFullWidget(QWidget* widget) {
    m_body->addWidget(widget);
}

} // namespace hiko
