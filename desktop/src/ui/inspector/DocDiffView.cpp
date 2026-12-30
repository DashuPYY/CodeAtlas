#include "ui/inspector/DocDiffView.h"

#include <QFont>
#include <QHBoxLayout>
#include <QStringList>
#include <QTextCharFormat>
#include <QVBoxLayout>
#include <algorithm>

namespace codelabe::ui {

DiffSyntaxHighlighter::DiffSyntaxHighlighter(QTextDocument* parent)
    : QSyntaxHighlighter(parent) {}

void DiffSyntaxHighlighter::setDarkMode(bool dark) {
    darkMode_ = dark;
    rehighlight();
}

void DiffSyntaxHighlighter::highlightBlock(const QString& text) {
    if (text.isEmpty()) return;

    QTextCharFormat fmt;
    if (text.startsWith(QStringLiteral("===")) ||
        text.startsWith(QStringLiteral("diff --git")) ||
        text.startsWith(QStringLiteral("+++ ")) ||
        text.startsWith(QStringLiteral("--- "))) {
        fmt.setForeground(darkMode_ ? QColor("#93C5FD") : QColor("#1D4ED8"));
        fmt.setFontWeight(QFont::Bold);
        setFormat(0, static_cast<int>(text.size()), fmt);
        return;
    }

    if (text.startsWith(QStringLiteral("@@"))) {
        fmt.setForeground(darkMode_ ? QColor("#38BDF8") : QColor("#0284C7"));
        fmt.setBackground(darkMode_ ? QColor("#102235") : QColor("#EFF6FF"));
        fmt.setFontWeight(QFont::Bold);
        setFormat(0, static_cast<int>(text.size()), fmt);
        return;
    }

    if (text.startsWith(QLatin1Char('+'))) {
        fmt.setForeground(darkMode_ ? QColor("#4ADE80") : QColor("#15803D"));
        fmt.setBackground(darkMode_ ? QColor("#0F2A1D") : QColor("#ECFDF5"));
        setFormat(0, static_cast<int>(text.size()), fmt);
        return;
    }

    if (text.startsWith(QLatin1Char('-'))) {
        fmt.setForeground(darkMode_ ? QColor("#F87171") : QColor("#B91C1C"));
        fmt.setBackground(darkMode_ ? QColor("#2D1418") : QColor("#FEF2F2"));
        setFormat(0, static_cast<int>(text.size()), fmt);
        return;
    }
}

DocDiffView::DocDiffView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 8, 10, 10);
    root->setSpacing(6);

    auto* headerRow = new QHBoxLayout();
    titleLabel_ = new QLabel(QStringLiteral("关联代码变更 Diff"), this);
    titleLabel_->setProperty("sectionTitle", true);
    headerRow->addWidget(titleLabel_, 1);

    refreshBtn_ = new QPushButton(QStringLiteral("刷新 Diff"), this);
    connect(refreshBtn_, &QPushButton::clicked, this, &DocDiffView::refreshRequested);
    headerRow->addWidget(refreshBtn_);
    root->addLayout(headerRow);

    summaryLabel_ = new QLabel(QStringLiteral("点击左侧知识库中的任意 .md 文档，自动定位关联代码并查看 Git Diff。"), this);
    summaryLabel_->setWordWrap(true);
    summaryLabel_->setProperty("muted", true);
    root->addWidget(summaryLabel_);

    metaLabel_ = new QLabel(this);
    metaLabel_->setWordWrap(true);
    metaLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    metaLabel_->setVisible(false);
    root->addWidget(metaLabel_);

    diffEdit_ = new QPlainTextEdit(this);
    diffEdit_->setReadOnly(true);
    diffEdit_->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono(QStringLiteral("JetBrains Mono"));
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSize(9);
    diffEdit_->setFont(mono);
    diffEdit_->setPlaceholderText(QStringLiteral("此处将展示当前文档关联源码文件的 Unified Git Diff..."));

    highlighter_ = new DiffSyntaxHighlighter(diffEdit_->document());
    root->addWidget(diffEdit_, 1);
}

void DocDiffView::applyTheme(const ThemePalette& palette) {
    palette_ = palette;
    if (highlighter_) {
        highlighter_->setDarkMode(palette.isDark);
    }
    metaLabel_->setStyleSheet(QStringLiteral(
        "QLabel { background: %1; border: 1px solid %2; border-radius: 6px; padding: 6px 8px; color: %3; font-size: 11px; }"
    ).arg(palette.surfaceHover.name(), palette.border.name(), palette.textSecondary.name()));
}

void DocDiffView::setLoading(const QString& docRelPath) {
    titleLabel_->setText(QStringLiteral("关联代码变更 Diff · %1").arg(docRelPath));
    summaryLabel_->setText(QStringLiteral("正在通过 libgit2 计算文档关联源码的 Git 变更与提交记录..."));
    metaLabel_->setVisible(false);
    diffEdit_->clear();
}

void DocDiffView::setDiffReport(
    const QString& docRelPath,
    const std::vector<std::string>& boundFiles,
    const engine::DocDiffReport& report
) {
    titleLabel_->setText(QStringLiteral("关联代码变更 Diff · %1").arg(docRelPath));
    summaryLabel_->setText(QString::fromStdString(report.summary));

    QStringList metaLines;
    if (!boundFiles.empty()) {
        QStringList fileNames;
        const std::size_t previewCount = std::min<std::size_t>(boundFiles.size(), 6);
        for (std::size_t i = 0; i < previewCount; ++i) {
            fileNames << QString::fromStdString(boundFiles[i]);
        }
        QString filesLine = QStringLiteral("绑定源码 (%1): %2")
            .arg(boundFiles.size())
            .arg(fileNames.join(QStringLiteral(", ")));
        if (boundFiles.size() > previewCount) {
            filesLine += QStringLiteral(" 等");
        }
        metaLines << filesLine;
    }

    if (!report.recentCommits.empty()) {
        metaLines << QStringLiteral("近期相关提交:");
        for (const auto& commitLine : report.recentCommits) {
            metaLines << QStringLiteral("  • %1").arg(QString::fromStdString(commitLine));
        }
    }

    if (metaLines.isEmpty()) {
        metaLabel_->setVisible(false);
    } else {
        metaLabel_->setText(metaLines.join(QLatin1Char('\n')));
        metaLabel_->setVisible(true);
    }

    if (report.fileDiffs.empty()) {
        diffEdit_->setPlainText(QString::fromStdString(report.summary));
        return;
    }

    QString combined;
    for (const auto& fd : report.fileDiffs) {
        if (!combined.isEmpty()) {
            combined.append(QLatin1Char('\n'));
        }
        combined.append(QStringLiteral("=== %1 [%2] (+%3 / -%4) ===\n")
            .arg(QString::fromStdString(fd.relPath))
            .arg(QString::fromStdString(fd.status))
            .arg(fd.additions)
            .arg(fd.deletions));
        combined.append(QString::fromStdString(fd.unifiedPatch));
        if (!combined.endsWith(QLatin1Char('\n'))) {
            combined.append(QLatin1Char('\n'));
        }
    }
    diffEdit_->setPlainText(combined);
}

void DocDiffView::clearView() {
    titleLabel_->setText(QStringLiteral("关联代码变更 Diff"));
    summaryLabel_->setText(QStringLiteral("点击左侧知识库中的任意 .md 文档，自动定位关联代码并查看 Git Diff。"));
    metaLabel_->setVisible(false);
    diffEdit_->clear();
}

} // namespace codelabe::ui
