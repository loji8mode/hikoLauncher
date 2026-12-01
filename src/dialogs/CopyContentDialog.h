#pragma once

#include "../core/AppState.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QPushButton>

namespace hiko {

// Reusable dialog for safely copying installed mods, resource packs, shader packs,
// legacy texture packs, worlds, or world data packs to another profile (or world).
// Always creates independent copies, shows compatibility warnings & conflicts explicitly,
// and never silently overwrites existing files.
class CopyContentDialog : public QDialog {
    Q_OBJECT
public:
    explicit CopyContentDialog(AppState* state,
                               const QString& sourceProfileId,
                               LocalContentType type,
                               const QStringList& itemRelativePaths,
                               const QString& sourceWorldFolder = QString(),
                               QWidget* parent = nullptr);

    ContentCopyResult copyResult() const { return m_result; }

private slots:
    void rebuildTargetWorlds();
    void refreshPreview();
    void executeCopy();

private:
    AppState* m_state = nullptr;
    QString m_sourceProfileId;
    LocalContentType m_type = LocalContentType::Mod;
    QStringList m_relativePaths;
    QString m_sourceWorldFolder;

    QComboBox* m_targetProfileCombo = nullptr;
    QLabel* m_targetWorldLbl = nullptr;
    QComboBox* m_targetWorldCombo = nullptr;
    QLabel* m_compatSummaryLbl = nullptr;
    QLabel* m_conflictLbl = nullptr;
    QCheckBox* m_replaceChk = nullptr;
    QPushButton* m_copyBtn = nullptr;

    ContentCopyResult m_result;
};

} // namespace hiko
