#pragma once

#include "../core/AppState.h"
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>

namespace hiko {

// §24 Create / Edit Template Dialog
class TemplateEditorDialog : public QDialog {
    Q_OBJECT
public:
    explicit TemplateEditorDialog(const TemplateItem* existing = nullptr, QWidget* parent = nullptr);
    TemplateItem resultTemplate() const { return m_result; }

private:
    TemplateItem m_result;
    QLineEdit* m_nameEdit = nullptr;
    QComboBox* m_iconCombo = nullptr;
    QLineEdit* m_descEdit = nullptr;
    QLineEdit* m_mcVerEdit = nullptr;
    QComboBox* m_loaderCombo = nullptr;
    QPlainTextEdit* m_modsEdit = nullptr;
    QPlainTextEdit* m_rpEdit = nullptr;
    QPlainTextEdit* m_spEdit = nullptr;
    QPlainTextEdit* m_dpEdit = nullptr;
    QPlainTextEdit* m_cfgEdit = nullptr;
};

// §15 Preview changes and compatibility before applying a preset to a profile
class ApplyTemplatePreviewDialog : public QDialog {
    Q_OBJECT
public:
    explicit ApplyTemplatePreviewDialog(const TemplateItem& tpl,
                                        AppState* state,
                                        const QString& defaultProfileId = QString(),
                                        QWidget* parent = nullptr);
    QString selectedTargetName() const;
    QString selectedTargetId() const;

private:
    QComboBox* m_targetCombo = nullptr;
    QLabel* m_compatWarnLbl = nullptr;
};

} // namespace hiko
