#pragma once

#include "../core/Models.h"
#include <QDialog>
#include <QLabel>
#include <QTableWidget>

namespace hiko {

// §30 Automatic Server Mod Analysis Dialog
class ServerModAnalysisDialog : public QDialog {
    Q_OBJECT
public:
    explicit ServerModAnalysisDialog(const QString& sourceInstanceName, QWidget* parent = nullptr);
    int includedModCount() const;

private slots:
    void rebuildTable();
    void updateSummary();

private:
    QString m_sourceInstance;
    QVector<ServerModAnalysisItem> m_items;
    QTableWidget* m_table = nullptr;
    QLabel* m_summaryLbl = nullptr;
};

} // namespace hiko
