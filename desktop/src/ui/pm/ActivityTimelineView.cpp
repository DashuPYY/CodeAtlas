#include "ui/pm/ActivityTimelineView.h"

#include <QDate>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QPlainTextEdit>
#include <QSet>
#include <QTimeZone>
#include <QVBoxLayout>
#include <algorithm>
#include <map>
#include <unordered_map>

namespace codelabe::ui {

namespace {

QString epochToDateString(int64_t epochSec) {
    if (epochSec <= 0) {
        return QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    }
    return QDateTime::fromSecsSinceEpoch(epochSec, QTimeZone::systemTimeZone())
        .date()
        .toString(QStringLiteral("yyyy-MM-dd"));
}

} // namespace

ActivityTimelineView::ActivityTimelineView(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(8);

    auto* titleLbl = new QLabel(QStringLiteral("项目动态时间线"), this);
    titleLbl->setProperty("sectionTitle", true);
    bar->addWidget(titleLbl);

    windowCombo_ = new QComboBox(this);
    windowCombo_->addItem(QStringLiteral("近 7 天"), 7);
    windowCombo_->addItem(QStringLiteral("近 14 天"), 14);
    windowCombo_->addItem(QStringLiteral("近 30 天"), 30);
    windowCombo_->addItem(QStringLiteral("近 90 天"), 90);
    windowCombo_->setCurrentIndex(2);
    connect(windowCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        emit windowChanged(selectedDaysWindow());
    });
    bar->addWidget(windowCombo_);

    filterCombo_ = new QComboBox(this);
    filterCombo_->addItem(QStringLiteral("全部动态"), QStringLiteral("all"));
    filterCombo_->addItem(QStringLiteral("Git 提交"), QStringLiteral("git"));
    filterCombo_->addItem(QStringLiteral("知识库更新"), QStringLiteral("note"));
    filterCombo_->addItem(QStringLiteral("文档漂移"), QStringLiteral("drift"));
    connect(filterCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
        rebuildTree();
    });
    bar->addWidget(filterCombo_);

    searchEdit_ = new QLineEdit(this);
    searchEdit_->setPlaceholderText(QStringLiteral("筛选提交说明 / 文件 / 文档..."));
    searchEdit_->setClearButtonEnabled(true);
    connect(searchEdit_, &QLineEdit::textChanged, this, [this](const QString&) {
        rebuildTree();
    });
    bar->addWidget(searchEdit_, 1);

    refreshBtn_ = new QPushButton(QStringLiteral("刷新"), this);
    connect(refreshBtn_, &QPushButton::clicked, this, &ActivityTimelineView::refreshRequested);
    bar->addWidget(refreshBtn_);

    exportBtn_ = new QPushButton(QStringLiteral("导出周报 / 迭代小结"), this);
    exportBtn_->setProperty("primary", true);
    connect(exportBtn_, &QPushButton::clicked, this, &ActivityTimelineView::onExportClicked);
    bar->addWidget(exportBtn_);

    root->addLayout(bar);

    statsLabel_ = new QLabel(QStringLiteral("暂无项目动态数据"), this);
    statsLabel_->setProperty("muted", true);
    root->addWidget(statsLabel_);

    tree_ = new QTreeWidget(this);
    tree_->setHeaderLabels({QStringLiteral("日期 / 动态条目"), QStringLiteral("类型"), QStringLiteral("详情与涉及文件")});
    tree_->setColumnWidth(0, 380);
    tree_->setColumnWidth(1, 100);
    tree_->setAlternatingRowColors(true);
    tree_->setIndentation(18);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        if (!item) return;
        const QString notePath = item->data(0, Qt::UserRole).toString();
        if (!notePath.isEmpty()) {
            emit noteActivated(notePath);
        }
    });
    root->addWidget(tree_, 1);
}

int ActivityTimelineView::selectedDaysWindow() const {
    return windowCombo_ ? windowCombo_->currentData().toInt() : 30;
}

void ActivityTimelineView::applyTheme(const ThemePalette& palette) {
    palette_ = palette;
    rebuildTree();
}

void ActivityTimelineView::setTimelineData(
    const QString& projectName,
    const std::vector<engine::ActivityCommit>& commits,
    const std::vector<core::Note>& notes,
    const std::vector<core::NoteAnchor>& anchors,
    const std::vector<core::SourceFile>& files
) {
    projectName_ = projectName;
    commits_ = commits;
    notes_ = notes;
    anchors_ = anchors;
    files_ = files;

    allEntries_.clear();

    std::unordered_map<int64_t, QString> notePathById;
    for (const auto& n : notes_) {
        const QString rel = QString::fromStdString(n.mdRelPath);
        notePathById[n.id] = rel;

        TimelineEntry e;
        e.dateStr = epochToDateString(n.updatedAt);
        e.category = QStringLiteral("note");
        e.title = QString::fromStdString(n.title.empty() ? n.mdRelPath : n.title);
        e.detail = QStringLiteral("知识库文档 · %1（双击定位画布范围）").arg(rel);
        e.relatedNotePath = rel;
        allEntries_.push_back(std::move(e));
    }

    for (const auto& c : commits_) {
        TimelineEntry e;
        e.dateStr = QString::fromStdString(c.dateStr);
        e.category = QStringLiteral("git");
        e.title = QStringLiteral("[%1] %2")
            .arg(QString::fromStdString(c.shortOid))
            .arg(QString::fromStdString(c.summary));
        QStringList fileList;
        for (const auto& f : c.changedFiles) {
            fileList << QString::fromStdString(f);
        }
        e.touchedFiles = fileList;
        QString previewFiles = fileList.mid(0, 3).join(QStringLiteral(", "));
        if (fileList.size() > 3) {
            previewFiles += QStringLiteral(" 等 %1 文件").arg(fileList.size());
        }
        e.detail = QStringLiteral("%1 · +%2/-%3 · %4")
            .arg(QString::fromStdString(c.author.empty() ? "Git" : c.author))
            .arg(c.additions)
            .arg(c.deletions)
            .arg(previewFiles);
        allEntries_.push_back(std::move(e));
    }

    const QString todayStr = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    for (const auto& a : anchors_) {
        if (!a.isDrifted) continue;
        TimelineEntry e;
        e.dateStr = todayStr;
        e.category = QStringLiteral("drift");
        e.title = QStringLiteral("漂移预警: %1").arg(QString::fromStdString(a.anchoredQname));
        e.detail = QString::fromStdString(a.driftSummary.empty() ? "代码 AST 哈希已偏离文档锚定值" : a.driftSummary);
        if (auto it = notePathById.find(a.noteId); it != notePathById.end()) {
            e.relatedNotePath = it->second;
            e.detail += QStringLiteral(" · 文档: %1").arg(it->second);
        }
        allEntries_.push_back(std::move(e));
    }

    rebuildTree();
}

void ActivityTimelineView::rebuildTree() {
    if (!tree_) return;
    tree_->clear();

    const QString catFilter = filterCombo_ ? filterCombo_->currentData().toString() : QStringLiteral("all");
    const QString needle = searchEdit_ ? searchEdit_->text().trimmed().toLower() : QString{};

    // Group descending by date string (std::greater<QString>)
    std::map<QString, std::vector<const TimelineEntry*>, std::greater<QString>> byDate;
    int shownGit = 0;
    int shownNotes = 0;
    int shownDrift = 0;

    for (const auto& e : allEntries_) {
        if (catFilter != QStringLiteral("all") && e.category != catFilter) continue;
        if (!needle.isEmpty() &&
            !e.title.toLower().contains(needle) &&
            !e.detail.toLower().contains(needle) &&
            !e.dateStr.contains(needle)) {
            continue;
        }
        byDate[e.dateStr].push_back(&e);
        if (e.category == QStringLiteral("git")) ++shownGit;
        else if (e.category == QStringLiteral("note")) ++shownNotes;
        else if (e.category == QStringLiteral("drift")) ++shownDrift;
    }

    statsLabel_->setText(
        QStringLiteral("当前时间窗（近 %1 天）：%2 天有动态 · %3 次 Git 提交 · %4 篇知识库文档 · %5 处文档漂移")
            .arg(selectedDaysWindow())
            .arg(byDate.size())
            .arg(shownGit)
            .arg(shownNotes)
            .arg(shownDrift)
    );

    if (byDate.empty()) {
        auto* empty = new QTreeWidgetItem(
            tree_,
            {QStringLiteral("暂无符合筛选条件的动态记录（扫描真实 Git 仓库后会自动聚合提交历史）"), QString{}, QString{}}
        );
        empty->setFlags(Qt::NoItemFlags);
        return;
    }

    for (const auto& [dateStr, items] : byDate) {
        int dGit = 0;
        int dNote = 0;
        int dDrift = 0;
        for (const auto* e : items) {
            if (e->category == QStringLiteral("git")) ++dGit;
            else if (e->category == QStringLiteral("note")) ++dNote;
            else if (e->category == QStringLiteral("drift")) ++dDrift;
        }

        QString summary = QStringLiteral("%1 (%2 条)").arg(dateStr).arg(items.size());
        QString breakdown = QStringLiteral("提交 %1 · 文档 %2 · 漂移 %3").arg(dGit).arg(dNote).arg(dDrift);
        auto* dayItem = new QTreeWidgetItem(tree_, {summary, QStringLiteral("日期汇总"), breakdown});
        QFont bold = dayItem->font(0);
        bold.setBold(true);
        dayItem->setFont(0, bold);
        dayItem->setForeground(0, palette_.accentPrimary);

        for (const auto* e : items) {
            QString typeLabel = QStringLiteral("Git 提交");
            QColor badgeColor = palette_.accentPrimary;
            if (e->category == QStringLiteral("note")) {
                typeLabel = QStringLiteral("知识库");
                badgeColor = palette_.edgeInherits;
            } else if (e->category == QStringLiteral("drift")) {
                typeLabel = QStringLiteral("漂移预警");
                badgeColor = palette_.driftBorder;
            }
            auto* row = new QTreeWidgetItem(dayItem, {e->title, typeLabel, e->detail});
            row->setForeground(1, badgeColor);
            if (!e->relatedNotePath.isEmpty()) {
                row->setData(0, Qt::UserRole, e->relatedNotePath);
            }
        }
    }

    tree_->expandAll();
}

QString ActivityTimelineView::buildExportMarkdown(const QString& customRemark) const {
    const QString today = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    const int days = selectedDaysWindow();

    QSet<QString> boundFilesSet;
    for (const auto& c : commits_) {
        for (const auto& f : c.changedFiles) {
            boundFilesSet.insert(QString::fromStdString(f));
        }
    }
    QStringList topFiles(boundFilesSet.begin(), boundFilesSet.end());
    topFiles.sort();
    if (topFiles.size() > 12) {
        topFiles = topFiles.mid(0, 12);
    }

    QString md;
    if (!topFiles.isEmpty()) {
        md += QStringLiteral("---\nbind_files:\n");
        for (const QString& f : topFiles) {
            md += QStringLiteral("  - %1\n").arg(f);
        }
        md += QStringLiteral("---\n\n");
    }

    md += QStringLiteral("# %1 迭代动态小结（%2 · 近 %3 天）\n\n")
              .arg(projectName_.isEmpty() ? QStringLiteral("项目") : projectName_, today)
              .arg(days);

    if (!customRemark.trimmed().isEmpty()) {
        md += QStringLiteral("## 人工小结与重点说明\n\n%1\n\n").arg(customRemark.trimmed());
    }

    md += QStringLiteral("## 一、Git 提交动态（共 %1 次）\n\n").arg(commits_.size());
    if (commits_.empty()) {
        md += QStringLiteral("- 本时间窗内暂无 Git 提交记录。\n\n");
    } else {
        QString lastDate;
        for (const auto& c : commits_) {
            const QString d = QString::fromStdString(c.dateStr);
            if (d != lastDate) {
                md += QStringLiteral("### %1\n").arg(d);
                lastDate = d;
            }
            QStringList backtickFiles;
            const std::size_t preview = std::min<std::size_t>(c.changedFiles.size(), 4);
            for (std::size_t i = 0; i < preview; ++i) {
                backtickFiles << QStringLiteral("`%1`").arg(QString::fromStdString(c.changedFiles[i]));
            }
            md += QStringLiteral("- `%1` **%2** (+%3/-%4)")
                      .arg(QString::fromStdString(c.shortOid))
                      .arg(QString::fromStdString(c.summary))
                      .arg(c.additions)
                      .arg(c.deletions);
            if (!backtickFiles.isEmpty()) {
                md += QStringLiteral(" — %1").arg(backtickFiles.join(QStringLiteral(", ")));
            }
            md += QLatin1Char('\n');
        }
        md += QLatin1Char('\n');
    }

    md += QStringLiteral("## 二、知识库文档与漂移状态\n\n");
    int driftCount = 0;
    for (const auto& a : anchors_) {
        if (a.isDrifted) {
            ++driftCount;
            md += QStringLiteral("- [漂移待同步] `%1`：%2\n")
                      .arg(QString::fromStdString(a.anchoredQname))
                      .arg(QString::fromStdString(a.driftSummary));
        }
    }
    if (driftCount == 0) {
        md += QStringLiteral("- 当前所有已锚定知识库文档均与源码 AST 保持同步。\n");
    }
    md += QLatin1Char('\n');

    return md;
}

void ActivityTimelineView::onExportClicked() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("导出周报 / 迭代小结到知识库"));
    dlg.resize(500, 280);

    auto* layout = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    const QString today = QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd"));
    auto* pathEdit = new QLineEdit(QStringLiteral("开发记录/%1-迭代小结.md").arg(today), &dlg);
    form->addRow(QStringLiteral("目标路径:"), pathEdit);

    auto* remarkEdit = new QPlainTextEdit(&dlg);
    remarkEdit->setPlaceholderText(QStringLiteral("可选：补充本期重点结论、风险阻塞或下周计划..."));
    remarkEdit->setMaximumHeight(120);
    form->addRow(QStringLiteral("小结备注:"), remarkEdit);

    layout->addLayout(form);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("写入知识库并同步锚点"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) return;

    const QString relPath = pathEdit->text().trimmed();
    if (relPath.isEmpty()) return;

    emit exportSummaryRequested(relPath, buildExportMarkdown(remarkEdit->toPlainText()));
}

} // namespace codelabe::ui
