#include "ui/inspector/CodePreviewer.h"

#include <QDesktopServices>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QRegularExpression>
#include <QStyle>
#include <QTextBlock>
#include <QTextCursor>
#include <QUrl>
#include <QVBoxLayout>

namespace codelabe::ui {

CppSyntaxHighlighter::CppSyntaxHighlighter(QTextDocument* parent)
    : QSyntaxHighlighter(parent) {}

void CppSyntaxHighlighter::setDarkMode(bool dark) {
    darkMode_ = dark;
    rehighlight();
}

void CppSyntaxHighlighter::highlightBlock(const QString& text) {
    QTextCharFormat kwFmt;
    kwFmt.setForeground(darkMode_ ? QColor("#60A5FA") : QColor("#2563EB"));
    kwFmt.setFontWeight(QFont::DemiBold);

    static const QRegularExpression kKeywords(
        R"(\b(namespace|class|struct|const|constexpr|auto|return|if|else|for|while|void|int|int64_t|bool|override|virtual|public|private|protected|explicit|nullptr|using|template|typename)\b)"
    );
    auto it = kKeywords.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        setFormat(m.capturedStart(), m.capturedLength(), kwFmt);
    }

    QTextCharFormat strFmt;
    strFmt.setForeground(darkMode_ ? QColor("#34D399") : QColor("#047857"));
    static const QRegularExpression kString(R"("(?:\\.|[^"\\])*")");
    auto sit = kString.globalMatch(text);
    while (sit.hasNext()) {
        const auto m = sit.next();
        setFormat(m.capturedStart(), m.capturedLength(), strFmt);
    }

    QTextCharFormat commentFmt;
    commentFmt.setForeground(darkMode_ ? QColor("#8B949E") : QColor("#64748B"));
    static const QRegularExpression kLineComment(R"(//[^\n]*)");
    const auto cm = kLineComment.match(text);
    if (cm.hasMatch()) {
        setFormat(cm.capturedStart(), cm.capturedLength(), commentFmt);
    }
}

CodePreviewer::CodePreviewer(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);

    auto* topRow = new QHBoxLayout();
    headerLabel_ = new QLabel(QStringLiteral("未选中代码符号"), this);
    headerLabel_->setWordWrap(true);
    headerLabel_->setProperty("muted", true);
    hierarchyBtn_ = new QPushButton(QStringLiteral("clangd 继承链"), this);
    hierarchyBtn_->setToolTip(QStringLiteral("按需拉起本地 clangd LSP 解析基类与派生类继承关系"));
    openExternalBtn_ = new QPushButton(QStringLiteral("外部 IDE 打开"), this);
    topRow->addWidget(headerLabel_, 1);
    topRow->addWidget(hierarchyBtn_);
    topRow->addWidget(openExternalBtn_);
    layout->addLayout(topRow);

    auto* driftRow = new QHBoxLayout();
    driftBanner_ = new QLabel(QStringLiteral("⚠ 检测到文档过期（Doc-Drift）：函数体 body_hash 已变化"), this);
    driftBanner_->setProperty("driftBanner", true);
    syncButton_ = new QPushButton(QStringLiteral("同步文档锚点"), this);
    syncButton_->setProperty("warning", true);
    driftRow->addWidget(driftBanner_, 1);
    driftRow->addWidget(syncButton_);
    driftBanner_->hide();
    syncButton_->hide();
    layout->addLayout(driftRow);

    hierarchyBanner_ = new QLabel(this);
    hierarchyBanner_->setWordWrap(true);
    hierarchyBanner_->setProperty("muted", true);
    hierarchyBanner_->hide();
    layout->addWidget(hierarchyBanner_);

    editor_ = new QPlainTextEdit(this);
    editor_->setReadOnly(true);
    editor_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    highlighter_ = new CppSyntaxHighlighter(editor_->document());
    layout->addWidget(editor_, 1);

    connect(syncButton_, &QPushButton::clicked, this, &CodePreviewer::syncAnchorRequested);
    connect(hierarchyBtn_, &QPushButton::clicked, this, &CodePreviewer::typeHierarchyRequested);
    connect(openExternalBtn_, &QPushButton::clicked, this, [this]() {
        if (!currentFilePath_.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(currentFilePath_));
        }
    });
}

void CodePreviewer::applyTheme(const ThemePalette& palette) {
    if (highlighter_) {
        highlighter_->setDarkMode(palette.isDark);
    }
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
    clearTypeHierarchySummary();

    editor_->setPlainText(sourceCode);
    QTextBlock block = editor_->document()->findBlockByLineNumber(std::max(0, startLine - 1));
    if (block.isValid()) {
        QTextCursor cursor(block);
        editor_->setTextCursor(cursor);
        editor_->centerCursor();
    }
}

void CodePreviewer::setTypeHierarchySummary(const QString& summary, bool isError) {
    if (!hierarchyBanner_) return;
    hierarchyBanner_->setProperty("driftBanner", isError);
    hierarchyBanner_->setText(summary);
    hierarchyBanner_->setVisible(!summary.isEmpty());
    hierarchyBanner_->style()->unpolish(hierarchyBanner_);
    hierarchyBanner_->style()->polish(hierarchyBanner_);
}

void CodePreviewer::clearTypeHierarchySummary() {
    if (!hierarchyBanner_) return;
    hierarchyBanner_->clear();
    hierarchyBanner_->hide();
}

} // namespace codelabe::ui
