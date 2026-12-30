#pragma once

#include <QLabel>
#include <QPushButton>
#include <QTextBrowser>
#include <QTextEdit>
#include <QWidget>

namespace codelabe::ui {

/**
 * Local Markdown vault editor supporting clickable code:// symbol links
 * and clipboard image paste.
 */
class MarkdownEditor : public QWidget {
    Q_OBJECT
public:
    explicit MarkdownEditor(QWidget* parent = nullptr);

    void loadNote(const QString& mdRelPath, const QString& markdownText);
    void setEditMode(bool editing);
    QString currentMarkdown() const;

signals:
    void saveRequested(const QString& mdRelPath, const QString& markdownText);
    void codeAnchorClicked(const QString& qualifiedName);

private:
    void refreshPreview();

    QString currentPath_;
    QLabel* pathLabel_{nullptr};
    QPushButton* toggleModeBtn_{nullptr};
    QPushButton* saveBtn_{nullptr};
    QTextEdit* editor_{nullptr};
    QTextBrowser* preview_{nullptr};
    bool previewMode_{true};
};

} // namespace codelabe::ui
