#pragma once

#include "../core/AppState.h"
#include <QComboBox>
#include <QDialog>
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

// §24 Preview changes before applying a template to an instance
class ApplyTemplatePreviewDialog : public QDialog {
    Q_OBJECT
public:
    explicit ApplyTemplatePreviewDialog(const TemplateItem& tpl, AppState* state, QWidget* parent = nullptr);
    QString selectedTargetName() const;

private:
    QComboBox* m_targetCombo = nullptr;
};

} // namespace hiko
