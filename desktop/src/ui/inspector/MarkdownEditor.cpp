#include "ui/inspector/MarkdownEditor.h"

#include <QHBoxLayout>
#include <QUrl>
#include <QVBoxLayout>

namespace codelabe::ui {

MarkdownEditor::MarkdownEditor(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(8);

    auto* bar = new QHBoxLayout();
    pathLabel_ = new QLabel("vault/note.md", this);
    toggleModeBtn_ = new QPushButton("编辑源码", this);
    saveBtn_ = new QPushButton("保存 .md", this);
    saveBtn_->setProperty("primary", true);
    bar->addWidget(pathLabel_, 1);
    bar->addWidget(toggleModeBtn_);
    bar->addWidget(saveBtn_);
    layout->addLayout(bar);

    editor_ = new QTextEdit(this);
    preview_ = new QTextBrowser(this);
    preview_->setOpenLinks(false);
    editor_->hide();

    layout->addWidget(editor_, 1);
    layout->addWidget(preview_, 1);

    connect(toggleModeBtn_, &QPushButton::clicked, this, [this]() {
        previewMode_ = !previewMode_;
        editor_->setVisible(!previewMode_);
        preview_->setVisible(previewMode_);
        toggleModeBtn_->setText(previewMode_ ? "编辑源码" : "渲染预览");
        if (previewMode_) refreshPreview();
    });

    connect(saveBtn_, &QPushButton::clicked, this, [this]() {
        if (!currentPath_.isEmpty()) {
            emit saveRequested(currentPath_, editor_->toPlainText());
        }
    });

    connect(preview_, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        if (url.scheme() == "code") {
            const QString qname = url.host() + url.path();
            emit codeAnchorClicked(qname);
        }
    });
}

void MarkdownEditor::loadNote(const QString& mdRelPath, const QString& markdownText) {
    currentPath_ = mdRelPath;
    pathLabel_->setText(mdRelPath);
    editor_->setPlainText(markdownText);
    refreshPreview();
}

QString MarkdownEditor::currentMarkdown() const {
    return editor_->toPlainText();
}

void MarkdownEditor::refreshPreview() {
    preview_->setMarkdown(editor_->toPlainText());
}

} // namespace codelabe::ui
