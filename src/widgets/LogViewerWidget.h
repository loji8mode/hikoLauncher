#pragma once

#include "../core/Models.h"
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QWidget>

namespace hiko {

class LogViewerWidget : public QWidget {
    Q_OBJECT
public:
    explicit LogViewerWidget(const QString& sourceFilter = QString(),
                             const QString& logFilePath = QString("~/.local/share/hikoLauncher-dev/logs/latest.log"),
                             QWidget* parent = nullptr);

    void setEntries(const QVector<LogEntry>& entries);
    void appendEntry(const LogEntry& entry);
    void setRawLines(const QStringList& lines, const QString& sourceName = "Console");

private slots:
    void refreshDisplay();
    void copyAll();
    void exportToFile();

private:
    QString m_sourceFilter;
    QString m_logFilePath;
    QVector<LogEntry> m_entries;

    QLineEdit* m_searchEdit = nullptr;
    QComboBox* m_severityCombo = nullptr;
    QCheckBox* m_autoScrollCheck = nullptr;
    QPlainTextEdit* m_logView = nullptr;
    QFrame* m_hintBanner = nullptr;
    QLabel* m_hintLabel = nullptr;
};

} // namespace hiko
