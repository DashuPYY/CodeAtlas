#include "ui/inspector/CodePreviewer.h"

#include <QDesktopServices>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QUrl>
#include <QVBoxLayout>

namespace codelabe::ui {

CppSyntaxHighlighter::CppSyntaxHighlighter(QTextDocument* parent)
    : QSyntaxHighlighter(parent) {}

void CppSyntaxHighlighter::highlightBlock(const QString& text) {
    QTextCharFormat kwFmt;
    kwFmt.setForeground(QColor("#2563EB"));
    kwFmt.setFontWeight(QFont::DemiBold);

    static const QRegularExpression kKeywords(
        R"(\b(namespace|class|struct|const|auto|return|if|else|for|while|void|int|int64_t|bool|override|virtual|public|private|protected|explicit|nullptr)\b)"
    );
    auto it = kKeywords.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        setFormat(m.capturedStart(), m.capturedLength(), kwFmt);
    }

    QTextCharFormat commentFmt;
    commentFmt.setForeground(QColor("#64748B"));
    static const QRegularExpression kLineComment(R"(//[^\n]*)");
    const auto cm = kLineComment.match(text);
    if (cm.hasMatch()) {
        setFormat(cm.capturedStart(), cm.capturedLength(), commentFmt);
    }
}

CodePreviewer::CodePreviewer(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(8);

    auto* topRow = new QHBoxLayout();
    headerLabel_ = new QLabel("未选中代码符号", this);
    headerLabel_->setWordWrap(true);
    openExternalBtn_ = new QPushButton("外部 IDE 打开", this);
    topRow->addWidget(headerLabel_, 1);
    topRow->addWidget(openExternalBtn_);
    layout->addLayout(topRow);

    auto* driftRow = new QHBoxLayout();
    driftBanner_ = new QLabel("检测到文档过期（Doc-Drift）：函数体 body_hash 已变化", this);
    driftBanner_->setStyleSheet("color: #B45309; font-weight: 600;");
    syncButton_ = new QPushButton("同步文档锚点", this);
    driftRow->addWidget(driftBanner_, 1);
    driftRow->addWidget(syncButton_);
    driftBanner_->hide();
    syncButton_->hide();
    layout->addLayout(driftRow);

    editor_ = new QPlainTextEdit(this);
    editor_->setReadOnly(true);
    editor_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    new CppSyntaxHighlighter(editor_->document());
    layout->addWidget(editor_, 1);

    connect(syncButton_, &QPushButton::clicked, this, &CodePreviewer::syncAnchorRequested);
    connect(openExternalBtn_, &QPushButton::clicked, this, [this]() {
        if (!currentFilePath_.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(currentFilePath_));
        }
    });
}

void CodePreviewer::showSourceSnippet(
    const QString& filePath,
    const QString& qualifiedName,
    const QString& sourceCode,
    int startLine,
    int endLine,
    const QString& bodyHash,
    bool isDrifted
) {
    currentFilePath_ = filePath;
    currentLine_ = startLine;
    headerLabel_->setText(QString("%1  |  %2 (L%3-L%4)  |  #%5")
                              .arg(qualifiedName, filePath)
                              .arg(startLine)
                              .arg(endLine)
                              .arg(bodyHash));
    driftBanner_->setVisible(isDrifted);
    syncButton_->setVisible(isDrifted);

    editor_->setPlainText(sourceCode);
    QTextBlock block = editor_->document()->findBlockByLineNumber(std::max(0, startLine - 1));
    if (block.isValid()) {
        QTextCursor cursor(block);
        editor_->setTextCursor(cursor);
        editor_->centerCursor();
    }
}

} // namespace codelabe::ui
