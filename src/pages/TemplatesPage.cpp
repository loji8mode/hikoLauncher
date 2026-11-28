#include "TemplatesPage.h"
#include "../dialogs/CreateInstanceDialog.h"
#include "../dialogs/TemplateEditorDialog.h"
#include "../widgets/Badge.h"
#include "../widgets/IconFactory.h"

#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>

namespace hiko {

TemplatesPage::TemplatesPage(AppState* state, QWidget* parent)
    : QWidget(parent), m_state(state) {
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(20, 18, 20, 16);
    lay->setSpacing(12);

    auto* top = new QHBoxLayout();
    top->setSpacing(8);
    auto* createBtn = new QPushButton("+ Create Template", this);
    createBtn->setObjectName("PrimaryBtn");
    auto* fromInstBtn = new QPushButton("Create From Instance", this);
    fromInstBtn->setObjectName("PinkBtn");
    auto* importBtn = new QPushButton("Import Template", this);

    top->addWidget(createBtn);
    top->addWidget(fromInstBtn);
    top->addWidget(importBtn);
    top->addStretch();
    lay->addLayout(top);

    auto* desc = new QLabel(
        "Templates are reusable collections of mods, resource packs, shaders, data packs, and optional configs. "
        "Applying a template always displays a preview of changes first.",
        this);
    desc->setObjectName("SecondaryText");
    desc->setWordWrap(true);
    lay->addWidget(desc);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    auto* container = new QWidget(scroll);
    m_cardsLay = new QVBoxLayout(container);
    m_cardsLay->setContentsMargins(0, 0, 4, 0);
    m_cardsLay->setSpacing(10);
    m_cardsLay->setAlignment(Qt::AlignTop);
    scroll->setWidget(container);
    lay->addWidget(scroll, 1);

    connect(createBtn, &QPushButton::clicked, this, [this]() {
        TemplateEditorDialog dlg(nullptr, this);
        if (dlg.exec() == QDialog::Accepted) m_state->addTemplate(dlg.resultTemplate());
    });
    connect(fromInstBtn, &QPushButton::clicked, this, [this]() {
        QStringList names;
        for (const auto& t : m_state->targets()) if (t.isInstance) names << t.name;
        bool ok = false;
        const QString chosen = QInputDialog::getItem(this, "Create Template From Instance", "Select source instance:", names, 0, false, &ok);
        if (ok && !chosen.isEmpty()) {
            for (const auto& t : m_state->targets()) {
                if (t.name == chosen) {
                    TemplateItem tpl;
                    tpl.name = t.name + " Template";
                    tpl.description = "Captured from instance '" + t.name + "' (mock).";
                    tpl.iconKey = t.iconKey;
                    tpl.targetMcVersion = t.mcVersion;
                    tpl.loader = t.loader;
                    for (const auto& m : t.mods) tpl.includedMods << (m.name + " " + m.version);
                    for (const auto& rp : t.resourcePacks) tpl.resourcePacks << rp.name;
                    for (const auto& sp : t.shaderPacks) tpl.shaderPacks << sp.name;
                    for (const auto& dp : t.dataPacks) tpl.dataPacks << dp.name;
                    tpl.compatibilitySummary = QString("Compatible with %1 %2").arg(loaderName(t.loader), t.mcVersion);
                    m_state->addTemplate(tpl);
                    break;
                }
            }
        }
    });
    connect(importBtn, &QPushButton::clicked, this, [this]() {
        const QString f = QFileDialog::getOpenFileName(this, "Import Template (Mock)", "", "hikoLauncher Templates (*.hikotpl *.json *.zip)");
        if (!f.isEmpty()) {
            TemplateItem tpl;
            tpl.name = f.section('/', -1).section('.', 0, 0);
            tpl.description = "Imported template archive (mock).";
            tpl.iconKey = "cube";
            tpl.targetMcVersion = "1.21.4";
            tpl.loader = LoaderType::Fabric;
            tpl.compatibilitySummary = "Fabric 1.21.4";
            m_state->addTemplate(tpl);
        }
    });

    connect(m_state, &AppState::templatesChanged, this, &TemplatesPage::rebuildCards);
    rebuildCards();
}

void TemplatesPage::rebuildCards() {
    while (QLayoutItem* it = m_cardsLay->takeAt(0)) {
        if (QWidget* w = it->widget()) w->deleteLater();
        delete it;
    }

    for (const auto& tpl : m_state->templates()) {
        auto* card = new QFrame(this);
        card->setObjectName("Card");
        auto* hl = new QHBoxLayout(card);
        hl->setContentsMargins(14, 12, 14, 12);
        hl->setSpacing(12);

        auto* icon = new QLabel(card);
        icon->setPixmap(IconFactory::instanceEmblem(tpl.iconKey, 44));
        hl->addWidget(icon, 0, Qt::AlignTop);

        auto* mid = new QVBoxLayout();
        mid->setSpacing(4);

        auto* tRow = new QHBoxLayout();
        auto* nameLbl = new QLabel(tpl.name, card);
        nameLbl->setObjectName("SectionTitle");
        tRow->addWidget(nameLbl);
        tRow->addWidget(new Badge(QString("%1 %2").arg(loaderName(tpl.loader), tpl.targetMcVersion), BadgeTone::Pink, card));
        tRow->addWidget(new Badge(tpl.compatibilitySummary, BadgeTone::Green, card));
        tRow->addStretch();
        mid->addLayout(tRow);

        auto* dLbl = new QLabel(tpl.description, card);
        dLbl->setObjectName("SecondaryText");
        dLbl->setWordWrap(true);
        mid->addWidget(dLbl);

        auto* counts = new QLabel(
            QString("Mods: %1  •  Resource Packs: %2  •  Shaders: %3  •  Data Packs: %4  •  Configs: %5  •  Updated: %6")
                .arg(tpl.includedMods.size()).arg(tpl.resourcePacks.size())
                .arg(tpl.shaderPacks.size()).arg(tpl.dataPacks.size())
                .arg(tpl.configFiles.size()).arg(tpl.updatedAt),
            card);
        counts->setObjectName("MutedText");
        mid->addWidget(counts);
        hl->addLayout(mid, 1);

        auto* right = new QVBoxLayout();
        right->setSpacing(6);
        auto* applyBtn = new QPushButton("Apply to Instance...", card);
        applyBtn->setObjectName("PrimaryBtn");
        auto* createInstBtn = new QPushButton("New Instance From Template", card);
        auto* moreBtn = new QPushButton("Edit / More ▾", card);

        TemplateItem tplCopy = tpl;
        connect(applyBtn, &QPushButton::clicked, this, [this, tplCopy]() {
            ApplyTemplatePreviewDialog dlg(tplCopy, m_state, this);
            if (dlg.exec() == QDialog::Accepted) {
                QMessageBox::information(this, "Template Applied (Mock)",
                                         QString("Simulated applying '%1' to %2.").arg(tplCopy.name, dlg.selectedTargetName()));
            }
        });
        connect(createInstBtn, &QPushButton::clicked, this, [this, tplCopy]() {
            CreateInstanceDialog dlg(m_state, tplCopy.id, this);
            dlg.exec();
        });
        connect(moreBtn, &QPushButton::clicked, this, [this, moreBtn, tplCopy]() {
            QMenu menu(this);
            menu.addAction("Edit Template...", [this, tplCopy]() {
                TemplateEditorDialog dlg(&tplCopy, this);
                if (dlg.exec() == QDialog::Accepted) m_state->updateTemplate(dlg.resultTemplate());
            });
            menu.addAction("Rename...", [this, tplCopy]() {
                bool ok = false;
                const QString n = QInputDialog::getText(this, "Rename Template", "New name:", QLineEdit::Normal, tplCopy.name, &ok);
                if (ok && !n.trimmed().isEmpty()) {
                    auto copy = tplCopy; copy.name = n.trimmed();
                    m_state->updateTemplate(copy);
                }
            });
            menu.addAction("Duplicate", [this, tplCopy]() { m_state->duplicateTemplate(tplCopy.id); });
            menu.addAction("Export Template (Mock)...", [this, tplCopy]() {
                QMessageBox::information(this, "Export Template (Mock)", "Would export '" + tplCopy.name + "' to a portable JSON/ZIP template.");
            });
            menu.addSeparator();
            menu.addAction("Delete Template", [this, tplCopy]() { m_state->removeTemplate(tplCopy.id); });
            menu.exec(moreBtn->mapToGlobal(QPoint(0, moreBtn->height())));
        });

        right->addWidget(applyBtn);
        right->addWidget(createInstBtn);
        right->addWidget(moreBtn);
        right->addStretch();
        hl->addLayout(right);

        m_cardsLay->addWidget(card);
    }
}

} // namespace hiko
