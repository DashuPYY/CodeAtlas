#pragma once

#include "core/Models.h"
#include "ui/theme/ThemePalette.h"

#include <QWidget>
#include <unordered_set>
#include <vector>

namespace codelabe::ui {

/**
 * Custom-painted Gantt timeline linked with Git branches/tags that highlights
 * Finish-to-Start (FS) dependency overlap conflicts in crimson.
 */
class GanttTimelineView : public QWidget {
    Q_OBJECT
public:
    explicit GanttTimelineView(QWidget* parent = nullptr);

    void setSchedule(
        const std::vector<core::TaskItem>& tasks,
        const std::vector<core::TaskDependency>& dependencies
    );
    void applyTheme(const ThemePalette& palette);

    static std::unordered_set<int64_t> detectConflictSuccessors(
        const std::vector<core::TaskItem>& tasks,
        const std::vector<core::TaskDependency>& dependencies
    );

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    std::vector<core::TaskItem> tasks_;
    std::vector<core::TaskDependency> dependencies_;
    std::unordered_set<int64_t> conflictingTaskIds_;
    ThemePalette palette_{ThemePalette::light()};
};

} // namespace codelabe::ui
