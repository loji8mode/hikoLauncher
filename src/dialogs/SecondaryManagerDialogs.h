#pragma once

#include "../core/AppState.h"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QListWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace hiko {

// Popup/Dialog Download & Task Manager (§20)
class DownloadsManagerDialog : public QDialog {
    Q_OBJECT
public:
    explicit DownloadsManagerDialog(AppState* state, QWidget* parent = nullptr);

private slots:
    void rebuildTasks();

private:
    AppState* m_state = nullptr;
    QComboBox* m_stateFilter = nullptr;
    QVBoxLayout* m_cardsLay = nullptr;
};

// Full Backup Manager Dialog accessible from Settings -> Backups (§20)
class BackupManagerDialog : public QDialog {
    Q_OBJECT
public:
    explicit BackupManagerDialog(AppState* state, QWidget* parent = nullptr);

private slots:
    void rebuildTable();

private:
    const BackupItem* selectedBackup() const;
    AppState* m_state = nullptr;
    QComboBox* m_typeFilter = nullptr;
    QLabel* m_policySummary = nullptr;
    QTableWidget* m_table = nullptr;
};

// Import Mods into a Local Server from an existing profile, preset, or local JARs (§17, §18)
class ServerModImportDialog : public QDialog {
    Q_OBJECT
public:
    enum Mode {
        FromProfile = 0,
        FromPreset = 1,
        FromLocalJars = 2
    };

    explicit ServerModImportDialog(AppState* state,
                                   Mode initialMode = FromProfile,
                                   const QString& presetProfileId = QString(),
                                   QWidget* parent = nullptr);
    QVector<ModItem> selectedMods() const;

private slots:
    void rebuildProfileMods();
    void rebuildPresetMods();

private:
    AppState* m_state = nullptr;
    QComboBox* m_profileCombo = nullptr;
    QListWidget* m_profileModList = nullptr;
    QComboBox* m_presetCombo = nullptr;
    QListWidget* m_presetModList = nullptr;
    QListWidget* m_localJarList = nullptr;
    QVector<ModItem> m_localJars;
    QLabel* m_summaryLbl = nullptr;
    void updateSummary();
};

// Choose another compatible version of an installed mod/pack while preserving MC version & loader (§14)
class SelectContentVersionDialog : public QDialog {
    Q_OBJECT
public:
    explicit SelectContentVersionDialog(const QString& itemName,
                                        const QString& currentVersion,
                                        const QString& latestVersion,
                                        const QString& mcVersion,
                                        const QString& loaderText,
                                        QWidget* parent = nullptr);
    QString selectedVersion() const;

private:
    QListWidget* m_list = nullptr;
};

} // namespace hiko
