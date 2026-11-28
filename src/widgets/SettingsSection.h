#pragma once

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>

namespace hiko {

class SettingsSection : public QFrame {
    Q_OBJECT
public:
    explicit SettingsSection(const QString& title,
                             const QString& subtitle = QString(),
                             QWidget* parent = nullptr);

    void addRow(const QString& label, const QString& helpText, QWidget* control);
    void addFullWidget(QWidget* widget);

private:
    QVBoxLayout* m_body = nullptr;
};

} // namespace hiko
