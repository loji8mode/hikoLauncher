#pragma once

#include "../core/AppState.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>

namespace hiko {

class ProfileCoverBanner;

// Milestone 2.0 Home / Play Page (§4, §5, §11, §12, §13, §14):
// Preserves the approved two-region layout, now backed by real SQLite ProfileRepository.
class HomePlayPage : public QWidget {
    Q_OBJECT
public:
    explicit HomePlayPage(AppState* state, QWidget* parent = nullptr);

private slots:
    void rebuildLibrary();
    void refreshPreview();

private:
    void showProfileContextMenu(const QString& profileId, const QPoint& globalPos);
    void openCreateProfileDialog();
    void openEditDialog(const QString& profileId, int section = 0);
    void openRenameDialog(const QString& profileId);
    void chooseCustomIconImage(const QString& profileId);
    void chooseCustomCoverImage(const QString& profileId);
    void openProfileFolder(const QString& profileId);
    void confirmAndDeleteProfile(const QString& profileId);

    AppState* m_state = nullptr;

    QFrame* m_dbErrorBanner = nullptr;
    QLabel* m_dbErrorLbl = nullptr;

    // Left: Profile Library
    QLineEdit* m_searchEdit = nullptr;
    QButtonGroup* m_filterGroup = nullptr;
    QComboBox* m_sortCombo = nullptr;
    QListWidget* m_profileList = nullptr;
    QLabel* m_countLbl = nullptr;

    // Right: Selected Profile Preview (or Empty State when 0 profiles)
    QStackedWidget* m_rightStack = nullptr;
    ProfileCoverBanner* m_coverBanner = nullptr;
    QLabel* m_nameLbl = nullptr;
    QLabel* m_originBadge = nullptr;
    QLabel* m_statusBadge = nullptr;
    QLabel* m_verValLbl = nullptr;
    QLabel* m_loaderValLbl = nullptr;
    QLabel* m_modsValLbl = nullptr;
    QLabel* m_installValLbl = nullptr;
    QLabel* m_subMetaLbl = nullptr;
    QPushButton* m_editBtn = nullptr;
    QPushButton* m_moreBtn = nullptr;
};

} // namespace hiko
