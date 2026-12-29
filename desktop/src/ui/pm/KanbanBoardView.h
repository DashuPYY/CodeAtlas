#pragma once

#include "core/Models.h"

#include <QListWidget>
#include <QWidget>
#include <unordered_map>
#include <vector>

namespace codelabe::ui {

class KanbanBoardView : public QWidget {
    Q_OBJECT
public:
    explicit KanbanBoardView(QWidget* parent = nullptr);

    void setTasks(const std::vector<core::TaskItem>& tasks);

signals:
    void taskStatusChanged(int64_t taskId, const QString& newStatus);

private:
    std::unordered_map<std::string, QListWidget*> columns_;
};

} // namespace codelabe::ui
