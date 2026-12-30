#include "ui/pm/KanbanBoardView.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace codelabe::ui {

KanbanBoardView::KanbanBoardView(QWidget* parent) : QWidget(parent) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(18, 18, 18, 18);
    row->setSpacing(14);

    const std::vector<std::pair<std::string, QString>> defs = {
        {"TODO", QStringLiteral("待办 · TODO")},
        {"IN_PROGRESS", QStringLiteral("开发中 · IN PROGRESS")},
        {"REVIEW", QStringLiteral("评审中 · REVIEW")},
        {"DONE", QStringLiteral("已完成 · DONE")},
    };

    for (const auto& [statusKey, heading] : defs) {
        auto* colFrame = new QFrame(this);
        colFrame->setProperty("kanbanCol", true);

        auto* col = new QVBoxLayout(colFrame);
        col->setContentsMargins(10, 10, 10, 10);
        col->setSpacing(8);

        auto* label = new QLabel(heading, colFrame);
        label->setProperty("sectionTitle", true);

        auto* list = new QListWidget(colFrame);
        list->setDragEnabled(true);
        list->setAcceptDrops(true);
        list->setDropIndicatorShown(true);
        list->setDefaultDropAction(Qt::MoveAction);
        list->setSpacing(6);

        connect(list->model(), &QAbstractItemModel::rowsInserted, this,
                [this, list, statusKey](const QModelIndex&, int first, int last) {
                    for (int r = first; r <= last; ++r) {
                        if (auto* item = list->item(r)) {
                            const int64_t taskId = item->data(Qt::UserRole).toLongLong();
                            if (taskId > 0) {
                                emit taskStatusChanged(taskId, QString::fromStdString(statusKey));
                            }
                        }
                    }
                });

        col->addWidget(label);
        col->addWidget(list, 1);
        row->addWidget(colFrame, 1);
        columns_[statusKey] = list;
    }
}

void KanbanBoardView::setTasks(const std::vector<core::TaskItem>& tasks) {
    for (auto& [_, list] : columns_) {
        list->blockSignals(true);
        list->clear();
        list->blockSignals(false);
    }

    for (const auto& task : tasks) {
        auto it = columns_.find(task.status);
        QListWidget* target = (it != columns_.end()) ? it->second : columns_["TODO"];
        target->blockSignals(true);
        auto* item = new QListWidgetItem(
            QStringLiteral("%1\n[%2]  %3 ~ %4  (%5%)")
                .arg(QString::fromStdString(task.title))
                .arg(QString::fromStdString(task.gitBranch.empty() ? "main" : task.gitBranch))
                .arg(QString::fromStdString(task.startDate))
                .arg(QString::fromStdString(task.dueDate))
                .arg(task.progress),
            target
        );
        item->setData(Qt::UserRole, QVariant::fromValue<qlonglong>(task.id));
        target->blockSignals(false);
    }
}

} // namespace codelabe::ui
