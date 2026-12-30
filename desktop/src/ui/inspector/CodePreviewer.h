#pragma once

#include "ui/theme/ThemePalette.h"

#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSyntaxHighlighter>
#include <QWidget>

namespace codelabe::ui {

class CppSyntaxHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit CppSyntaxHighlighter(QTextDocument* parent = nullptr);
    void setDarkMode(bool dark);

protected:
    void highlightBlock(const QString& text) override;

private:
    bool darkMode_{false};
};

/**
 * Lightweight read-only source previewer with line locator and one-click
 * external IDE launch.
 */
class CodePreviewer : public QWidget {
    Q_OBJECT
public:
    explicit CodePreviewer(QWidget* parent = nullptr);

    void applyTheme(const ThemePalette& palette);

    void showSourceSnippet(
        const QString& filePath,
        const QString& qualifiedName,
        const QString& sourceCode,
        int startLine,
        int endLine,
        const QString& bodyHash,
        bool isDrifted
    );
    void setTypeHierarchySummary(const QString& summary, bool isError = false);
    void clearTypeHierarchySummary();

signals:
    void syncAnchorRequested();
    void typeHierarchyRequested();

private:
    QLabel* headerLabel_{nullptr};
    QLabel* driftBanner_{nullptr};
    QLabel* hierarchyBanner_{nullptr};
    QPushButton* syncButton_{nullptr};
    QPushButton* hierarchyBtn_{nullptr};
    QPushButton* openExternalBtn_{nullptr};
    QPlainTextEdit* editor_{nullptr};
    CppSyntaxHighlighter* highlighter_{nullptr};
    QString currentFilePath_;
    int currentLine_{1};
};

} // namespace codelabe::ui
