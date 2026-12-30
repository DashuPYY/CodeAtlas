#pragma once

#include "core/Models.h"
#include "engine/GitTracker.h"
#include "ui/theme/ThemePalette.h"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QString>
#include <QTreeWidget>
#include <QWidget>
#include <vector>

namespace codelabe::ui {

/**
 * Date-grouped project activity timeline aggregating Git commits, source
 * changes, knowledge-base note updates, and Doc-Drift alerts, with one-click
 * Markdown export to doc/开发记录/.
 */
class ActivityTimelineView : public QWidget {
    Q_OBJECT
public:
    explicit ActivityTimelineView(QWidget* parent = nullptr);

    void setTimelineData(
        const QString& projectName,
        const std::vector<engine::ActivityCommit>& commits,
        const std::vector<core::Note>& notes,
        const std::vector<core::NoteAnchor>& anchors,
        const std::vector<core::SourceFile>& files
    );
    void applyTheme(const ThemePalette& palette);
    int selectedDaysWindow() const;

signals:
    void windowChanged(int daysWindow);
    void refreshRequested();
    void noteActivated(const QString& mdRelPath);
    void exportSummaryRequested(const QString& mdRelPath, const QString& markdownContent);

private:
    struct TimelineEntry {
        QString dateStr;
        QString category; // "git" | "note" | "drift"
        QString title;
        QString detail;
        QString relatedNotePath;
        QStringList touchedFiles;
    };

    void rebuildTree();
    void onExportClicked();
    QString buildExportMarkdown(const QString& customRemark) const;

    QString projectName_;
    std::vector<engine::ActivityCommit> commits_;
    std::vector<core::Note> notes_;
    std::vector<core::NoteAnchor> anchors_;
    std::vector<core::SourceFile> files_;
    std::vector<TimelineEntry> allEntries_;

    QComboBox* windowCombo_{nullptr};
    QComboBox* filterCombo_{nullptr};
    QLineEdit* searchEdit_{nullptr};
    QPushButton* refreshBtn_{nullptr};
    QPushButton* exportBtn_{nullptr};
    QLabel* statsLabel_{nullptr};
    QTreeWidget* tree_{nullptr};
    ThemePalette palette_{ThemePalette::light()};
};

} // namespace codelabe::ui
