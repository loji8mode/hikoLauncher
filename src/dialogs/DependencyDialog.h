#pragma once

#include "../core/AppState.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>

namespace hiko {

// Real Install Confirmation, Compatibility & Dependency Preview Dialog (Milestone 3.0).
// Fetches releases asynchronously, auto-selects the best compatible version for the destination profile,
// reports missing required dependencies honestly (without speculative auto-solving), and executes
// staged download & verification via ContentInstallService.
class DependencyDialog : public QDialog {
    Q_OBJECT
public:
    explicit DependencyDialog(const RemoteProjectSummary& project,
                              AppState* state,
                              const QString& targetProfileId,
                              QWidget* parent = nullptr);

private slots:
    void onVersionsFinished(ProviderId pid,
                            const QString& projectId,
                            const QVector<RemoteVersionInfo>& versions,
                            bool fromCache,
                            bool cacheExpired,
                            const QString& errorMessage);
    void onVersionChanged(int idx);
    void onInstallClicked();
    void onInstallProgress(const QString& fileName, const DownloadBatchProgress& prog);
    void onInstallFinished(const ContentInstallResult& result);

private:
    void refreshPreview();

    RemoteProjectSummary m_project;
    QVector<RemoteVersionInfo> m_versions;
    AppState* m_state = nullptr;
    QString m_targetProfileId;
    bool m_installing = false;

    QComboBox* m_versionCombo = nullptr;
    QWidget* m_worldRow = nullptr;
    QComboBox* m_worldCombo = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QListWidget* m_depList = nullptr;
    QCheckBox* m_replaceCheck = nullptr;
    QCheckBox* m_overrideCompatCheck = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_installBtn = nullptr;
    QPushButton* m_officialBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

} // namespace hiko
