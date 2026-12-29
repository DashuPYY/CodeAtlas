#include "ui/pm/ProjectCardsView.h"

#include <QFrame>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

namespace codelabe::ui {

ProjectCardsView::ProjectCardsView(QWidget* parent) : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 16, 16, 16);
    grid_ = new QGridLayout();
    grid_->setSpacing(14);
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
        card->setFrameShape(QFrame::StyledPanel);
        card->setStyleSheet("QFrame { background: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 10px; }");

        auto* box = new QVBoxLayout(card);
        box->setContentsMargins(16, 14, 16, 14);
        box->setSpacing(8);

        auto* title = new QLabel(QString::fromStdString(proj.name), card);
        QFont f = title->font();
        f.setBold(true);
        f.setPointSize(11);
        title->setFont(f);

        const int drifted = driftedCountByProject.contains(proj.id) ? driftedCountByProject.at(proj.id) : 0;
        auto* meta = new QLabel(
            QString("%1 · HEAD %2 · 过期笔记 %3")
                .arg(QString::fromStdString(proj.stage))
                .arg(QString::fromStdString(proj.lastIndexedOid.empty() ? "N/A" : proj.lastIndexedOid))
                .arg(drifted),
            card
        );
        meta->setStyleSheet("color: #64748B;");

        auto* progress = new QProgressBar(card);
        progress->setRange(0, 100);
        progress->setValue(proj.progress);
        progress->setTextVisible(true);

        auto* openBtn = new QPushButton("进入代码导图", card);
        openBtn->setProperty("primary", true);
        connect(openBtn, &QPushButton::clicked, this, [this, id = proj.id]() {
            emit projectOpened(id);
        });

        box->addWidget(title);
        box->addWidget(meta);
        box->addWidget(progress);
        box->addWidget(openBtn);

        grid_->addWidget(card, row, col);
        col = (col + 1) % 2;
        if (col == 0) ++row;
    }
}

} // namespace codelabe::ui
