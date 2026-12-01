#pragma once

#include "../core/AppState.h"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>

namespace hiko {

// Interactive dialog for verified Eclipse Adoptium Temurin JRE installation into shared/java/.
// Requires explicit user confirmation after showing version, size, and SHA-256 metadata (§10).
class JavaInstallDialog : public QDialog {
    Q_OBJECT
public:
    explicit JavaInstallDialog(AppState* state, int suggestedMajor = 21, QWidget* parent = nullptr);

private:
    void querySelectedMajor();
    void updateOfferUi(const JavaInstallOffer& offer);
    void setBusyUi(bool busy);

    AppState* m_state = nullptr;
    QComboBox* m_majorCombo = nullptr;
    QPushButton* m_checkBtn = nullptr;
    QLabel* m_detailsLbl = nullptr;
    QLabel* m_stageLbl = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_installBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;

    JavaInstallOffer m_currentOffer;
};

} // namespace hiko
