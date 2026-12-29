#include "ui/pm/KanbanBoardView.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace codelabe::ui {

KanbanBoardView::KanbanBoardView(QWidget* parent) : QWidget(parent) {
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(16, 16, 16, 16);
    row->setSpacing(12);

    const std::vector<std::pair<std::string, QString>> defs = {
        {"TODO", "待办 (TODO)"},
        {"IN_PROGRESS", "开发中 (IN_PROGRESS)"},
        {"REVIEW", "评审中 (REVIEW)"},
        {"DONE", "已完成 (DONE)"},
    };

    for (const auto& [statusKey, heading] : defs) {
        auto* col = new QVBoxLayout();
        auto* label = new QLabel(heading, this);
        QFont f = label->font();
        f.setBold(true);
        label->setFont(f);

        auto* list = new QListWidget(this);
        list->setDragEnabled(true);
        list->setAcceptDrops(true);
        list->setDropIndicatorShown(true);
        list->setDefaultDropAction(Qt::MoveAction);

        connect(list->model(), &QAbstractItemModel::rowsInserted, this, [this, list, statusKey](const QModelIndex&, int first, int last) {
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
        row->addLayout(col, 1);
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
            QString("%1\n[%2]  %3 ~ %4")
                .arg(QString::fromStdString(task.title))
                .arg(QString::fromStdString(task.gitBranch))
                .arg(QString::fromStdString(task.startDate))
                .arg(QString::fromStdString(task.dueDate)),
            target
        );
        item->setData(Qt::UserRole, QVariant::fromValue<qlonglong>(task.id));
        target->blockSignals(false);
    }
}

} // namespace codelabe::ui
