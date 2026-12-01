#pragma once

#include "../core/AppState.h"

#include <QButtonGroup>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QWidget>

namespace hiko {

class ProfileCoverBanner;

// Milestone 1.1 Home / Play Page (§6):
// Two-region layout: Left unified profile library + Right selected profile cover preview.
class HomePlayPage : public QWidget {
    Q_OBJECT
public:
    explicit HomePlayPage(AppState* state, QWidget* parent = nullptr);

private slots:
    void rebuildLibrary();
    void refreshPreview();

private:
    void showProfileContextMenu(const QString& profileId, const QPoint& globalPos);
    void openEditDialog(const QString& profileId, int section = 0);
    void openRenameDialog(const QString& profileId);
    void openIconPickerDialog(const QString& profileId);
    void chooseCustomCoverImage(const QString& profileId);

    AppState* m_state = nullptr;

    // Left: Profile Library
    QLineEdit* m_searchEdit = nullptr;
    QButtonGroup* m_filterGroup = nullptr;
    QListWidget* m_profileList = nullptr;
    QLabel* m_countLbl = nullptr;

    // Right: Selected Profile Preview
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
