#pragma once

#include "engine/ReleaseChecklistEngine.h"
#include "ui/theme/ThemePalette.h"

#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QTreeWidget>

namespace codelabe::ui {

/**
 * Interactive pre-release & handover audit checklist dialog displaying
 * Doc-Drift, missed temporal-coupling co-changes, milestone blockers,
 * and unarchived crash clues, with one-click export to 交接.md.
 */
class ReleaseChecklistDialog : public QDialog {
    Q_OBJECT
public:
    explicit ReleaseChecklistDialog(QWidget* parent = nullptr);

    void setReport(const engine::ChecklistReport& report);
    void applyTheme(const ThemePalette& palette);

signals:
    void rerunRequested();
    void openNoteRequested(const QString& mdRelPath);
    void focusSymbolRequested(const QString& qualifiedName);
    void openGanttRequested();
    void exportHandoverRequested(const QString& mdRelPath, const QString& markdownContent, bool appendMode);

private:
    void onExportClicked();

    engine::ChecklistReport currentReport_;
    ThemePalette palette_{ThemePalette::light()};
    QLabel* headerBanner_{nullptr};
    QTreeWidget* tree_{nullptr};
    QPushButton* rerunBtn_{nullptr};
    QPushButton* exportBtn_{nullptr};
};

} // namespace codelabe::ui
