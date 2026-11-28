#include "LogViewerWidget.h"

#include <QApplication>
#include <QClipboard>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QScrollBar>
#include <QTextStream>
#include <QVBoxLayout>

namespace hiko {

static QString sevLabel(LogSeverity s) {
    switch (s) {
        case LogSeverity::Debug: return "DEBUG";
        case LogSeverity::Info: return "INFO";
        case LogSeverity::Warning: return "WARN";
        case LogSeverity::Error: return "ERROR";
    }
    return "INFO";
}

LogViewerWidget::LogViewerWidget(const QString& sourceFilter,
                                 const QString& logFilePath,
                                 QWidget* parent)
    : QWidget(parent), m_sourceFilter(sourceFilter), m_logFilePath(logFilePath) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(8);

    // Toolbar
    auto* bar = new QHBoxLayout();
    bar->setSpacing(8);

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText("Search logs...");
    m_searchEdit->setClearButtonEnabled(true);

    m_severityCombo = new QComboBox(this);
    m_severityCombo->addItems({"All Severities", "Errors Only", "Warnings & Errors", "Info+", "Debug"});

    m_autoScrollCheck = new QCheckBox("Auto-scroll", this);
    m_autoScrollCheck->setChecked(true);

    auto* copyBtn = new QPushButton("Copy", this);
    auto* exportBtn = new QPushButton("Save / Export", this);
    auto* openBtn = new QPushButton("Open Log File", this);
    openBtn->setToolTip("Mock path: " + m_logFilePath);

    bar->addWidget(m_searchEdit, 1);
    bar->addWidget(m_severityCombo);
    bar->addWidget(m_autoScrollCheck);
    bar->addWidget(copyBtn);
    bar->addWidget(exportBtn);
    bar->addWidget(openBtn);
    lay->addLayout(bar);

    // Deterministic hint banner (§38 — never AI-based)
    m_hintBanner = new QFrame(this);
    m_hintBanner->setObjectName("BannerWarning");
    auto* hLay = new QHBoxLayout(m_hintBanner);
    hLay->setContentsMargins(10, 6, 10, 6);
    m_hintLabel = new QLabel(m_hintBanner);
    m_hintLabel->setWordWrap(true);
    hLay->addWidget(m_hintLabel);
    m_hintBanner->hide();
    lay->addWidget(m_hintBanner);

    m_logView = new QPlainTextEdit(this);
    m_logView->setReadOnly(true);
    QFont mono("Monospace");
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSize(9);
    m_logView->setFont(mono);
    lay->addWidget(m_logView, 1);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &LogViewerWidget::refreshDisplay);
    connect(m_severityCombo, &QComboBox::currentIndexChanged, this, &LogViewerWidget::refreshDisplay);
    connect(copyBtn, &QPushButton::clicked, this, &LogViewerWidget::copyAll);
    connect(exportBtn, &QPushButton::clicked, this, &LogViewerWidget::exportToFile);
    connect(openBtn, &QPushButton::clicked, this, [this]() {
        QMessageBox::information(this, "Open Log File (Mock)",
                                 QString("In the real backend, this opens the native log file:\n%1").arg(m_logFilePath));
    });
}

void LogViewerWidget::setEntries(const QVector<LogEntry>& entries) {
    m_entries = entries;
    refreshDisplay();
}

void LogViewerWidget::setRawLines(const QStringList& lines, const QString& sourceName) {
    m_entries.clear();
    for (const auto& line : lines) {
        LogEntry e;
        e.source = sourceName;
        e.message = line;
        if (line.contains("ERROR", Qt::CaseInsensitive) || line.contains("FAIL", Qt::CaseInsensitive))
            e.severity = LogSeverity::Error;
        else if (line.contains("WARN", Qt::CaseInsensitive))
            e.severity = LogSeverity::Warning;
        else
            e.severity = LogSeverity::Info;
        m_entries.push_back(e);
    }
    refreshDisplay();
}

void LogViewerWidget::refreshDisplay() {
    const QString query = m_searchEdit->text().trimmed();
    const int sevIdx = m_severityCombo->currentIndex();

    QStringList out;
    QString deterministicHint;

    for (const auto& e : m_entries) {
        if (!m_sourceFilter.isEmpty() && e.source.compare(m_sourceFilter, Qt::CaseInsensitive) != 0)
            continue;

        if (sevIdx == 1 && e.severity != LogSeverity::Error) continue;
        if (sevIdx == 2 && e.severity != LogSeverity::Error && e.severity != LogSeverity::Warning) continue;
        if (sevIdx == 3 && e.severity == LogSeverity::Debug) continue;

        const QString formatted = e.timestamp.isEmpty()
                                      ? e.message
                                      : QString("[%1] [%2/%3] %4").arg(e.timestamp, e.source, sevLabel(e.severity), e.message);

        if (!query.isEmpty() && !formatted.contains(query, Qt::CaseInsensitive)) continue;

        out << formatted;

        if (deterministicHint.isEmpty()) {
            if (e.message.contains("Missing required dependency", Qt::CaseInsensitive) ||
                e.message.contains("requires Balm", Qt::CaseInsensitive)) {
                deterministicHint = "Known Error Pattern (Deterministic): A required mod dependency is missing. Open the instance's Mods tab or Content Browser to install the missing library.";
            } else if (e.message.contains("API key", Qt::CaseInsensitive)) {
                deterministicHint = "Known Error Pattern (Deterministic): Provider API key is missing. Configure credentials in Settings -> Content Sources or use Modrinth.";
            }
        }
    }

    m_logView->setPlainText(out.join("\n"));
    if (m_autoScrollCheck->isChecked()) {
        m_logView->verticalScrollBar()->setValue(m_logView->verticalScrollBar()->maximum());
    }

    if (!deterministicHint.isEmpty()) {
        m_hintLabel->setText(deterministicHint);
        m_hintBanner->show();
    } else {
        m_hintBanner->hide();
    }
}

void LogViewerWidget::copyAll() {
    QApplication::clipboard()->setText(m_logView->toPlainText());
}

void LogViewerWidget::exportToFile() {
    const QString path = QFileDialog::getSaveFileName(this, "Export Log", "hikolauncher-log.txt", "Log Files (*.log *.txt)");
    if (path.isEmpty()) return;
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&f);
        out << m_logView->toPlainText();
    }
}

} // namespace hiko
