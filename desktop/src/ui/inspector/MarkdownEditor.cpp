#include "ui/inspector/MarkdownEditor.h"

#include <QHBoxLayout>
#include <QRegularExpression>
#include <QUrl>
#include <QVBoxLayout>

namespace codelabe::ui {

namespace {

QString linkifyCodeAnchors(const QString& rawMarkdown) {
    // Convert bare code://ns::Class::Method anchors into RFC-3986 safe
    // triple-slash links [code://...](code:///...) so QUrl never misparses "::" as host:port.
    static const QRegularExpression kBareCodeLink(
        QStringLiteral(R"((?<!\()code://([A-Za-z0-9_:.<>/-]+))")
    );
    QString out = rawMarkdown;
    out.replace(kBareCodeLink, QStringLiteral("[code://\\1](code:///\\1)"));
    return out;
}

QString extractQnameFromCodeUrl(const QUrl& url) {
    const QString raw = url.toString(QUrl::None);
    QString qname;
    if (raw.startsWith(QStringLiteral("code:///"))) {
        qname = raw.mid(8);
    } else if (raw.startsWith(QStringLiteral("code://"))) {
        qname = raw.mid(7);
    } else {
        qname = url.path();
        if (qname.startsWith('/')) qname.remove(0, 1);
    }
    while (!qname.isEmpty() &&
           (qname.endsWith('.') || qname.endsWith(',') || qname.endsWith(';') || qname.endsWith(':'))) {
        qname.chop(1);
    }
    return QUrl::fromPercentEncoding(qname.toUtf8());
}

} // namespace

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
        setEditMode(previewMode_);
    });

    connect(saveBtn_, &QPushButton::clicked, this, [this]() {
        if (!currentPath_.isEmpty()) {
            emit saveRequested(currentPath_, editor_->toPlainText());
        }
    });

    connect(preview_, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        if (url.scheme() == QStringLiteral("code")) {
            const QString qname = extractQnameFromCodeUrl(url);
            if (!qname.isEmpty()) {
                emit codeAnchorClicked(qname);
            }
        }
    });
}

void MarkdownEditor::loadNote(const QString& mdRelPath, const QString& markdownText) {
    currentPath_ = mdRelPath;
    pathLabel_->setText(mdRelPath);
    editor_->setPlainText(markdownText);
    refreshPreview();
}

void MarkdownEditor::setEditMode(bool editing) {
    previewMode_ = !editing;
    editor_->setVisible(editing);
    preview_->setVisible(!editing);
    toggleModeBtn_->setText(previewMode_ ? QStringLiteral("编辑源码") : QStringLiteral("渲染预览"));
    if (previewMode_) {
        refreshPreview();
    } else {
        editor_->setFocus();
    }
}

QString MarkdownEditor::currentMarkdown() const {
    return editor_->toPlainText();
}

void MarkdownEditor::refreshPreview() {
    preview_->setMarkdown(linkifyCodeAnchors(editor_->toPlainText()));
}

} // namespace codelabe::ui
