#pragma once

#include "../core/AppState.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSet>
#include <QTreeWidget>

namespace hiko {

// Native Qt 6 Modpack Installation & Local Archive Import Preview Dialog (§10-§13).
// Supports online Modrinth modpacks (via Browse) and local .mrpack, CurseForge .zip,
// and hikoLauncher .hikoprofile.zip archives. Always creates a new independent profile.
class ModpackInstallDialog : public QDialog {
    Q_OBJECT
public:
    // Online Browse mode (Modrinth / configured CurseForge modpack project)
    explicit ModpackInstallDialog(const RemoteProjectSummary& project,
                                  AppState* state,
                                  const QString& preselectedVersionId = QString(),
                                  QWidget* parent = nullptr);

    // Local archive import mode (.mrpack, CurseForge .zip, .hikoprofile.zip)
    explicit ModpackInstallDialog(const QString& localArchivePath,
                                  AppState* state,
                                  QWidget* parent = nullptr);

    ~ModpackInstallDialog() override;

    bool isManifestReady() const { return m_manifestReady; }
    const ModpackManifest& lastManifest() const { return m_manifest; }
    QString createdProfileId() const { return m_createdProfileId; }

private slots:
    void onRemoteVersionsFinished(ProviderId pid,
                                  const QString& projectId,
                                  const QVector<RemoteVersionInfo>& versions,
                                  bool fromCache,
                                  bool cacheExpired,
                                  const QString& errorMessage);
    void onReleaseComboChanged(int idx);
    void onArchiveDownloadedAndInspected(const ModpackManifest& manifest, const QString& errorMessage);
    void onCurseForgeResolved(const ModpackManifest& manifest, bool ok, const QString& errorMessage);
    void onTreeItemChanged(QTreeWidgetItem* item, int column);
    void onLocateManualFileClicked();
    void onOpenOfficialPageClicked();
    void onInstallClicked();
    void onInstallProgress(const QString& statusText, int percent, const DownloadBatchProgress& dlProgress);
    void onInstallFinished(const ModpackInstallResult& result);

private:
    void buildUi();
    void renderManifestPreview();
    void updateSizeAndInstallState();

    AppState* m_state = nullptr;
    bool m_isLocalImport = false;
    RemoteProjectSummary m_project;
    QString m_preselectedVersionId;
    QVector<RemoteVersionInfo> m_remoteVersions;
    QString m_localArchivePath;

    ModpackManifest m_manifest;
    bool m_manifestReady = false;
    bool m_installing = false;
    bool m_rebuildingTree = false;
    QString m_createdProfileId;

    QSet<QString> m_selectedOptionalPaths;
    QHash<QString, QString> m_manualFilesByRelPath;

    QLabel* m_iconLbl = nullptr;
    QLabel* m_titleLbl = nullptr;
    QLabel* m_subtitleLbl = nullptr;
    QWidget* m_releaseRow = nullptr;
    QComboBox* m_releaseCombo = nullptr;
    QLineEdit* m_profileNameEdit = nullptr;
    QLabel* m_reqsLbl = nullptr;
    QLabel* m_sizeLbl = nullptr;
    QLabel* m_bannerLbl = nullptr;
    QTreeWidget* m_tree = nullptr;
    QCheckBox* m_selectHomeChk = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_statusLbl = nullptr;
    QPushButton* m_openOfficialBtn = nullptr;
    QPushButton* m_locateManualBtn = nullptr;
    QPushButton* m_installBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
};

} // namespace hiko
