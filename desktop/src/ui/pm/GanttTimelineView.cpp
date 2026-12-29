#include "ui/pm/GanttTimelineView.h"

#include <QDate>
#include <QPainter>
#include <unordered_map>

namespace codelabe::ui {

GanttTimelineView::GanttTimelineView(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(320);
}

std::unordered_set<int64_t> GanttTimelineView::detectConflictSuccessors(
    const std::vector<core::TaskItem>& tasks,
    const std::vector<core::TaskDependency>& dependencies
) {
    std::unordered_map<int64_t, const core::TaskItem*> byId;
    for (const auto& t : tasks) byId[t.id] = &t;

    std::unordered_set<int64_t> conflicts;
    for (const auto& dep : dependencies) {
        auto pIt = byId.find(dep.predecessorId);
        auto sIt = byId.find(dep.successorId);
        if (pIt == byId.end() || sIt == byId.end()) continue;

        const QDate predDue = QDate::fromString(QString::fromStdString(pIt->second->dueDate), Qt::ISODate);
        const QDate succStart = QDate::fromString(QString::fromStdString(sIt->second->startDate), Qt::ISODate);
        if (predDue.isValid() && succStart.isValid() && succStart <= predDue.addDays(dep.lagDays)) {
            conflicts.insert(dep.successorId);
        }
    }
    return conflicts;
}

void GanttTimelineView::setSchedule(
    const std::vector<core::TaskItem>& tasks,
    const std::vector<core::TaskDependency>& dependencies
) {
    tasks_ = tasks;
    dependencies_ = dependencies;
    conflictingTaskIds_ = detectConflictSuccessors(tasks_, dependencies_);
    update();
}

void GanttTimelineView::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), QColor("#FFFFFF"));

    if (tasks_.empty()) {
        p.setPen(QColor("#64748B"));
        p.drawText(rect(), Qt::AlignCenter, "暂无甘特图任务数据");
        return;
    }

    QDate minDate = QDate::currentDate();
    QDate maxDate = minDate.addDays(14);
    bool initialized = false;
    for (const auto& t : tasks_) {
        const QDate s = QDate::fromString(QString::fromStdString(t.startDate), Qt::ISODate);
        const QDate e = QDate::fromString(QString::fromStdString(t.dueDate), Qt::ISODate);
        if (s.isValid() && (!initialized || s < minDate)) minDate = s;
        if (e.isValid() && (!initialized || e > maxDate)) maxDate = e;
        initialized = true;
    }

    const int totalDays = std::max(10, static_cast<int>(minDate.daysTo(maxDate)) + 2);
    const int leftMargin = 280;
    const int rightMargin = 24;
    const int rowHeight = 46;
    const int chartWidth = std::max(160, width() - leftMargin - rightMargin);

    for (std::size_t i = 0; i < tasks_.size(); ++i) {
        const auto& t = tasks_[i];
        const int y = 20 + static_cast<int>(i) * rowHeight;
        const bool conflict = conflictingTaskIds_.contains(t.id);

        if (conflict) {
            p.fillRect(QRect(0, y - 4, width(), rowHeight - 4), QColor("#FEF2F2"));
        }

        // Left task title + branch
        p.setPen(conflict ? QColor("#DC2626") : QColor("#0F172A"));
        p.drawText(QRect(16, y, leftMargin - 28, 20), Qt::AlignVCenter | Qt::AlignLeft,
                   QString::fromStdString(t.title));

        p.setPen(QColor("#64748B"));
        QString sub = QString::fromStdString(t.gitBranch);
        if (!t.gitTag.empty()) sub += " · " + QString::fromStdString(t.gitTag);
        if (conflict) sub += " · 依赖冲突";
        p.drawText(QRect(16, y + 18, leftMargin - 28, 18), Qt::AlignVCenter | Qt::AlignLeft, sub);

        // Timeline bar
        const QDate s = QDate::fromString(QString::fromStdString(t.startDate), Qt::ISODate);
        const QDate e = QDate::fromString(QString::fromStdString(t.dueDate), Qt::ISODate);
        const int startOffset = s.isValid() ? static_cast<int>(minDate.daysTo(s)) : 0;
        const int durDays = (s.isValid() && e.isValid()) ? std::max(1, static_cast<int>(s.daysTo(e)) + 1) : 3;

        const int barX = leftMargin + (startOffset * chartWidth) / totalDays;
        const int barW = std::max(36, (durDays * chartWidth) / totalDays);
        const QRect barRect(barX, y + 6, barW, 24);

        const QColor fill = conflict ? QColor("#DC2626")
                          : (t.status == "DONE" ? QColor("#16A34A") : QColor("#2563EB"));
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(barRect, 6, 6);

        p.setPen(QColor("#FFFFFF"));
        p.drawText(barRect.adjusted(6, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   QString("%1%").arg(t.progress));
    }
}

} // namespace codelabe::ui
