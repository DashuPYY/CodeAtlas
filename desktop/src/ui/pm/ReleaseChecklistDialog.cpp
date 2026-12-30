#include "ui/pm/ReleaseChecklistDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QVBoxLayout>

namespace codelabe::ui {

ReleaseChecklistDialog::ReleaseChecklistDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("发布 / 交接前自动巡检清单"));
    resize(780, 520);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    headerBanner_ = new QLabel(QStringLiteral("正在准备巡检报告..."), this);
    headerBanner_->setWordWrap(true);
    QFont hf = headerBanner_->font();
    hf.setBold(true);
    headerBanner_->setFont(hf);
    root->addWidget(headerBanner_);

    tree_ = new QTreeWidget(this);
    tree_->setHeaderLabels({QStringLiteral("级别"), QStringLiteral("检查项"), QStringLiteral("说明（双击定位）")});
    tree_->setColumnWidth(0, 88);
    tree_->setColumnWidth(1, 280);
    tree_->setAlternatingRowColors(true);
    tree_->setRootIsDecorated(false);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        if (!item) return;
        const QString notePath = item->data(0, Qt::UserRole).toString();
        const QString qname = item->data(0, Qt::UserRole + 1).toString();
        const QString category = item->data(0, Qt::UserRole + 2).toString();
        if (!notePath.isEmpty()) {
            emit openNoteRequested(notePath);
            accept();
        } else if (!qname.isEmpty()) {
            emit focusSymbolRequested(qname);
            accept();
        } else if (category == QStringLiteral("milestone")) {
            emit openGanttRequested();
            accept();
        }
    });
    root->addWidget(tree_, 1);

    auto* btnRow = new QHBoxLayout();
    rerunBtn_ = new QPushButton(QStringLiteral("重新巡检"), this);
    connect(rerunBtn_, &QPushButton::clicked, this, &ReleaseChecklistDialog::rerunRequested);
    btnRow->addWidget(rerunBtn_);

    exportBtn_ = new QPushButton(QStringLiteral("导出 / 追加到 交接.md"), this);
    exportBtn_->setProperty("primary", true);
    connect(exportBtn_, &QPushButton::clicked, this, &ReleaseChecklistDialog::onExportClicked);
    btnRow->addWidget(exportBtn_);

    btnRow->addStretch(1);

    auto* closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);
}

void ReleaseChecklistDialog::applyTheme(const ThemePalette& palette) {
    palette_ = palette;
    setReport(currentReport_);
}

void ReleaseChecklistDialog::setReport(const engine::ChecklistReport& report) {
    currentReport_ = report;
    if (!tree_ || !headerBanner_) return;

    const QColor scoreColor = report.errorCount > 0
        ? palette_.ganttConflictBar
        : (report.warningCount > 0 ? palette_.driftBorder : palette_.ganttDoneBar);

    headerBanner_->setText(
        QStringLiteral("项目：%1  |  健康度：%2 / 100  |  阻断 %3 · 警告 %4 · 通过 %5  （%6）")
            .arg(QString::fromStdString(report.projectName))
            .arg(report.healthScore)
            .arg(report.errorCount)
            .arg(report.warningCount)
            .arg(report.passCount)
            .arg(QString::fromStdString(report.checkedAtDate))
    );
    headerBanner_->setStyleSheet(QStringLiteral(
        "QLabel { background: %1; border: 1px solid %2; border-radius: 8px; padding: 10px 12px; color: %3; }"
    ).arg(palette_.surfaceHover.name(), scoreColor.name(), palette_.textPrimary.name()));

    tree_->clear();
    for (const auto& f : report.findings) {
        QString badge = QStringLiteral("通过");
        QColor color = palette_.ganttDoneBar;
        if (f.severity == engine::ChecklistSeverity::Warning) {
            badge = QStringLiteral("警告");
            color = palette_.driftBorder;
        } else if (f.severity == engine::ChecklistSeverity::Error) {
            badge = QStringLiteral("阻断");
            color = palette_.ganttConflictBar;
        }

        auto* row = new QTreeWidgetItem(
            tree_,
            {badge, QString::fromStdString(f.title), QString::fromStdString(f.detail)}
        );
        row->setForeground(0, color);
        QFont f0 = row->font(0);
        f0.setBold(true);
        row->setFont(0, f0);
        row->setData(0, Qt::UserRole, QString::fromStdString(f.targetNotePath));
        row->setData(0, Qt::UserRole + 1, QString::fromStdString(f.targetSymbolQname));
        row->setData(0, Qt::UserRole + 2, QString::fromStdString(f.category));
    }
}

void ReleaseChecklistDialog::onExportClicked() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("导出巡检报告到知识库"));
    dlg.resize(440, 160);

    auto* layout = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* pathEdit = new QLineEdit(QStringLiteral("交接.md"), &dlg);
    form->addRow(QStringLiteral("目标文档:"), pathEdit);

    auto* appendCheck = new QCheckBox(QStringLiteral("若文档已存在，追加到末尾（不覆盖原内容）"), &dlg);
    appendCheck->setChecked(true);
    form->addRow(QString(), appendCheck);

    layout->addLayout(form);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("写入知识库"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) return;

    const QString relPath = pathEdit->text().trimmed();
    if (relPath.isEmpty()) return;

    const QString md = QString::fromStdString(
        engine::ReleaseChecklistEngine::renderMarkdownReport(currentReport_)
    );
    emit exportHandoverRequested(relPath, md, appendCheck->isChecked());
}

} // namespace codelabe::ui
