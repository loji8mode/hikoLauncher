#include "LogViewerWidget.h"
#include "../core/DirectoryOpener.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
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
    auto* openBtn = new QPushButton("Open Logs Folder", this);
    openBtn->setToolTip("Open logs folder: " + QFileInfo(m_logFilePath).absolutePath());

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
        QString targetDir = m_logFilePath;
        if (targetDir.startsWith("~/")) targetDir = QDir::homePath() + targetDir.mid(1);
        const QFileInfo fi(targetDir);
        const QString dirPath = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
        const auto res = DirectoryOpener::openDirectory(dirPath, true);
        if (!res.ok) {
            QMessageBox::warning(this, "Unable to Open Logs Folder", res.errorMessage);
        }
    });
}

void LogViewerWidget::setEntries(const QVector<LogEntry>& entries) {
    m_entries = entries;
    refreshDisplay();
}

void LogViewerWidget::appendEntry(const LogEntry& entry) {
    if (m_entries.size() >= 1500) m_entries.removeFirst();
    m_entries.push_back(entry);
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
            if (e.message.contains("UnsupportedClassVersionError", Qt::CaseInsensitive) ||
                e.message.contains("more recent version of the Java Runtime", Qt::CaseInsensitive)) {
                deterministicHint = "Diagnostic Hint (Deterministic): Java version mismatch. Enable Automatic Java Selection or select the required Java major version in Profile → Java & Memory.";
            } else if (e.message.contains("Unrecognized VM option", Qt::CaseInsensitive) ||
                       e.message.contains("Could not create the Java Virtual Machine", Qt::CaseInsensitive)) {
                deterministicHint = "Diagnostic Hint (Deterministic): Invalid JVM argument detected. Review Global or Profile Launch Arguments.";
            } else if (e.message.contains("OutOfMemoryError", Qt::CaseInsensitive) ||
                       e.message.contains("Could not reserve enough space", Qt::CaseInsensitive)) {
                deterministicHint = "Diagnostic Hint (Deterministic): Insufficient heap memory (-Xmx). Adjust memory allocation in Profile → Java & Memory.";
            } else if (e.message.contains("UnsatisfiedLinkError", Qt::CaseInsensitive) ||
                       e.message.contains("Failed to locate library", Qt::CaseInsensitive)) {
                deterministicHint = "Diagnostic Hint (Deterministic): Missing native library (LWJGL/GLFW/OpenAL). Run Verify / Repair Files on this profile.";
            } else if (e.message.contains("GLFW error", Qt::CaseInsensitive) ||
                       e.message.contains("Unable to initialize OpenGL", Qt::CaseInsensitive) ||
                       e.message.contains("Cannot open display", Qt::CaseInsensitive)) {
                deterministicHint = "Diagnostic Hint (Deterministic): OpenGL / X11 graphics initialization failure. Verify DISPLAY and GPU drivers.";
            } else if (e.message.contains("ZipException", Qt::CaseInsensitive) ||
                       e.message.contains("Invalid CEN header", Qt::CaseInsensitive)) {
                deterministicHint = "Diagnostic Hint (Deterministic): Corrupted JAR/archive detected. Run Verify / Repair Files to re-download damaged files.";
            } else if (e.message.contains("NoClassDefFoundError", Qt::CaseInsensitive) ||
                       e.message.contains("ClassNotFoundException", Qt::CaseInsensitive)) {
                deterministicHint = "Diagnostic Hint (Deterministic): Missing library class on classpath. Run Verify / Repair Files.";
            } else if (e.message.contains("Missing required dependency", Qt::CaseInsensitive) ||
                       e.message.contains("requires Balm", Qt::CaseInsensitive)) {
                deterministicHint = "Diagnostic Hint (Deterministic): A required mod dependency is missing. Open the profile's Mods tab to review dependencies.";
            } else if (e.message.contains("API key", Qt::CaseInsensitive)) {
                deterministicHint = "Diagnostic Hint (Deterministic): Provider API key is missing. Configure credentials in Settings -> Content Sources.";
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
