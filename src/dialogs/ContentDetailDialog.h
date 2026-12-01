#pragma once

#include "../core/AppState.h"
#include <QComboBox>
#include <QDialog>

namespace hiko {

// §19 & §21 Content Project Details + Canonical Multi-Source Identity Dialog
class ContentDetailDialog : public QDialog {
    Q_OBJECT
public:
    explicit ContentDetailDialog(const ContentProject& project,
                                 AppState* state,
                                 const QString& targetProfileId = QString(),
                                 QWidget* parent = nullptr);

private:
    ContentProject m_project;
    AppState* m_state = nullptr;
    QString m_targetProfileId;
    QComboBox* m_sourceCombo = nullptr;
};

} // namespace hiko
