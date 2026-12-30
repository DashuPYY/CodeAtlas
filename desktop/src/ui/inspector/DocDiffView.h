#pragma once

#include "engine/GitTracker.h"
#include "ui/theme/ThemePalette.h"

#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSyntaxHighlighter>
#include <QWidget>
#include <string>
#include <vector>

namespace codelabe::ui {

class DiffSyntaxHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit DiffSyntaxHighlighter(QTextDocument* parent = nullptr);
    void setDarkMode(bool dark);

protected:
    void highlightBlock(const QString& text) override;

private:
    bool darkMode_{false};
};

/**
 * Right-inspector pane displaying bound source files, recent Git commit
 * history, and syntax-highlighted unified Git diffs for the currently
 * selected Markdown knowledge-base note.
 */
class DocDiffView : public QWidget {
    Q_OBJECT
public:
    explicit DocDiffView(QWidget* parent = nullptr);

    void applyTheme(const ThemePalette& palette);
    void setLoading(const QString& docRelPath);
    void setDiffReport(
        const QString& docRelPath,
        const std::vector<std::string>& boundFiles,
        const engine::DocDiffReport& report
    );
    void clearView();

signals:
    void refreshRequested();

private:
    QLabel* titleLabel_{nullptr};
    QLabel* summaryLabel_{nullptr};
    QLabel* metaLabel_{nullptr};
    QPushButton* refreshBtn_{nullptr};
    QPlainTextEdit* diffEdit_{nullptr};
    DiffSyntaxHighlighter* highlighter_{nullptr};
    ThemePalette palette_{ThemePalette::light()};
};

} // namespace codelabe::ui
