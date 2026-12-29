#pragma once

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

protected:
    void highlightBlock(const QString& text) override;
};

/**
 * Lightweight read-only source previewer with line locator and one-click
 * external IDE launch.
 */
class CodePreviewer : public QWidget {
    Q_OBJECT
public:
    explicit CodePreviewer(QWidget* parent = nullptr);

    void showSourceSnippet(
        const QString& filePath,
        const QString& qualifiedName,
        const QString& sourceCode,
        int startLine,
        int endLine,
        const QString& bodyHash,
        bool isDrifted
    );

signals:
    void syncAnchorRequested();

private:
    QLabel* headerLabel_{nullptr};
    QLabel* driftBanner_{nullptr};
    QPushButton* syncButton_{nullptr};
    QPushButton* openExternalBtn_{nullptr};
    QPlainTextEdit* editor_{nullptr};
    QString currentFilePath_;
    int currentLine_{1};
};

} // namespace codelabe::ui
