#include "ui/pm/GanttTimelineView.h"

#include <QDate>
#include <QPainter>
#include <algorithm>
#include <unordered_map>

namespace codelabe::ui {

GanttTimelineView::GanttTimelineView(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(340);
}

void GanttTimelineView::applyTheme(const ThemePalette& palette) {
    palette_ = palette;
    update();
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
    p.fillRect(rect(), palette_.surface);

    if (tasks_.empty()) {
        p.setPen(palette_.textMuted);
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("暂无甘特图任务数据"));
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
    const int leftMargin = 296;
    const int rightMargin = 24;
    const int headerHeight = 36;
    const int rowHeight = 52;
    const int chartWidth = std::max(160, width() - leftMargin - rightMargin);

    // Calendar ruler header
    p.fillRect(QRect(0, 0, width(), headerHeight), palette_.ganttRowAlt);
    p.setPen(palette_.ganttGridLine);
    p.drawLine(0, headerHeight, width(), headerHeight);
    p.drawLine(leftMargin, 0, leftMargin, height());

    QFont headerFont = p.font();
    headerFont.setPointSize(8);
    headerFont.setBold(true);
    p.setFont(headerFont);
    p.setPen(palette_.textMuted);
    p.drawText(QRect(16, 0, leftMargin - 24, headerHeight), Qt::AlignVCenter | Qt::AlignLeft,
               QStringLiteral("任务 / Git 分支与里程碑"));

    const int tickStep = std::max(1, totalDays / 8);
    for (int d = 0; d <= totalDays; d += tickStep) {
        const int x = leftMargin + (d * chartWidth) / totalDays;
        p.setPen(palette_.ganttGridLine);
        p.drawLine(x, headerHeight, x, height());
        p.setPen(palette_.textMuted);
        p.drawText(QRect(x + 4, 0, 72, headerHeight), Qt::AlignVCenter | Qt::AlignLeft,
                   minDate.addDays(d).toString(QStringLiteral("MM-dd")));
    }

    for (std::size_t i = 0; i < tasks_.size(); ++i) {
        const auto& t = tasks_[i];
        const int y = headerHeight + static_cast<int>(i) * rowHeight;
        const bool conflict = conflictingTaskIds_.contains(t.id);

        if (conflict) {
            p.fillRect(QRect(0, y, width(), rowHeight), palette_.ganttConflictRow);
        } else if (i % 2 == 1) {
            p.fillRect(QRect(0, y, width(), rowHeight), palette_.ganttRowAlt);
        }

        p.setPen(palette_.ganttGridLine);
        p.drawLine(0, y + rowHeight, width(), y + rowHeight);

        // Left task title + branch
        QFont titleFont = p.font();
        titleFont.setBold(true);
        titleFont.setPointSize(9);
        p.setFont(titleFont);
        p.setPen(conflict ? palette_.ganttConflictBar : palette_.textPrimary);
        p.drawText(QRect(16, y + 6, leftMargin - 28, 20), Qt::AlignVCenter | Qt::AlignLeft,
                   QString::fromStdString(t.title));

        QFont subFont = p.font();
        subFont.setBold(false);
        subFont.setPointSize(8);
        p.setFont(subFont);
        p.setPen(conflict ? palette_.ganttConflictBar : palette_.textMuted);
        QString sub = QString::fromStdString(t.gitBranch);
        if (!t.gitTag.empty()) sub += QStringLiteral(" · ") + QString::fromStdString(t.gitTag);
        if (conflict) sub += QStringLiteral(" · FS 依赖冲突");
        p.drawText(QRect(16, y + 26, leftMargin - 28, 18), Qt::AlignVCenter | Qt::AlignLeft, sub);

        // Timeline bar with translucent track + solid progress fill
        const QDate s = QDate::fromString(QString::fromStdString(t.startDate), Qt::ISODate);
        const QDate e = QDate::fromString(QString::fromStdString(t.dueDate), Qt::ISODate);
        const int startOffset = s.isValid() ? static_cast<int>(minDate.daysTo(s)) : 0;
        const int durDays = (s.isValid() && e.isValid()) ? std::max(1, static_cast<int>(s.daysTo(e)) + 1) : 3;

        const int barX = leftMargin + (startOffset * chartWidth) / totalDays;
        const int barW = std::max(44, (durDays * chartWidth) / totalDays);
        const QRect barRect(barX, y + 13, barW, 26);

        const QColor fill = conflict ? palette_.ganttConflictBar
                          : (t.status == "DONE" ? palette_.ganttDoneBar : palette_.accentPrimary);
        QColor track = fill;
        track.setAlpha(palette_.isDark ? 95 : 70);

        p.setPen(Qt::NoPen);
        p.setBrush(track);
        p.drawRoundedRect(barRect, 6, 6);

        const int progW = std::max(6, (barW * std::clamp(t.progress, 0, 100)) / 100);
        p.setBrush(fill);
        p.drawRoundedRect(QRect(barRect.x(), barRect.y(), progW, barRect.height()), 6, 6);

        p.setPen(QColor("#FFFFFF"));
        p.drawText(barRect.adjusted(8, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   QStringLiteral("%1%").arg(t.progress));
    }
}

} // namespace codelabe::ui
