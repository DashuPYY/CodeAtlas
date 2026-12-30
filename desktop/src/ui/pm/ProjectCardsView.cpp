#include "ui/pm/ProjectCardsView.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace codelabe::ui {

ProjectCardsView::ProjectCardsView(QWidget* parent) : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(20, 20, 20, 20);
    outer->setSpacing(12);
    grid_ = new QGridLayout();
    grid_->setSpacing(16);
    outer->addLayout(grid_);
    outer->addStretch(1);
}

void ProjectCardsView::setProjects(
    const std::vector<core::Project>& projects,
    const std::unordered_map<int64_t, int>& driftedCountByProject
) {
    while (QLayoutItem* item = grid_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    int row = 0;
    int col = 0;
    for (const auto& proj : projects) {
        auto* card = new QFrame(this);
        card->setProperty("card", true);

        auto* box = new QVBoxLayout(card);
        box->setContentsMargins(18, 16, 18, 16);
        box->setSpacing(10);

        auto* headerRow = new QHBoxLayout();
        headerRow->setSpacing(8);

        auto* swatch = new QFrame(card);
        swatch->setFixedSize(10, 10);
        const QString accent = proj.colorHex.empty() ? QStringLiteral("#2563EB")
                                                     : QString::fromStdString(proj.colorHex);
        swatch->setStyleSheet(QStringLiteral("background-color: %1; border-radius: 5px;").arg(accent));

        auto* title = new QLabel(QString::fromStdString(proj.name), card);
        QFont f = title->font();
        f.setBold(true);
        f.setPointSize(11);
        title->setFont(f);

        headerRow->addWidget(swatch);
        headerRow->addWidget(title, 1);

        const int drifted = driftedCountByProject.contains(proj.id) ? driftedCountByProject.at(proj.id) : 0;
        auto* meta = new QLabel(
            QStringLiteral("%1 · HEAD %2 · 过期笔记 %3")
                .arg(QString::fromStdString(proj.stage))
                .arg(QString::fromStdString(proj.lastIndexedOid.empty() ? "N/A" : proj.lastIndexedOid))
                .arg(drifted),
            card
        );
        meta->setProperty("muted", true);

        auto* progress = new QProgressBar(card);
        progress->setRange(0, 100);
        progress->setValue(proj.progress);
        progress->setTextVisible(true);

        auto* actionRow = new QHBoxLayout();
        if (drifted > 0) {
            auto* warn = new QLabel(QStringLiteral("⚠ %1 处文档待同步").arg(drifted), card);
            warn->setProperty("driftBanner", true);
            actionRow->addWidget(warn);
        }
        actionRow->addStretch(1);

        auto* openBtn = new QPushButton(QStringLiteral("进入代码导图"), card);
        openBtn->setProperty("primary", true);
        connect(openBtn, &QPushButton::clicked, this, [this, id = proj.id]() {
            emit projectOpened(id);
        });
        actionRow->addWidget(openBtn);

        box->addLayout(headerRow);
        box->addWidget(meta);
        box->addWidget(progress);
        box->addLayout(actionRow);

        grid_->addWidget(card, row, col);
        col = (col + 1) % 2;
        if (col == 0) ++row;
    }
}

} // namespace codelabe::ui
