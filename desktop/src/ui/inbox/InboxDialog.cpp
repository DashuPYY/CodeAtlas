#include "ui/inbox/InboxDialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace codelabe::ui {

InboxDialog::InboxDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("CodeLabe 案头排错收集箱");
    resize(720, 480);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 16, 16, 16);
    root->setSpacing(10);

    auto* topRow = new QHBoxLayout();
    typeCombo_ = new QComboBox(this);
    typeCombo_->addItem("ASan 报告", "asan");
    typeCombo_->addItem("崩溃堆栈", "crash");
    typeCombo_->addItem("协议抓包", "protocol");
    typeCombo_->addItem("排错灵感", "note");

    titleInput_ = new QLineEdit(this);
    titleInput_->setPlaceholderText("输入崩溃标题或排错要点...");
    topRow->addWidget(typeCombo_);
    topRow->addWidget(titleInput_, 1);
    root->addLayout(topRow);

    contentInput_ = new QPlainTextEdit(this);
    contentInput_->setPlaceholderText("粘贴堆栈、ASan 报告或排查结论...");
    contentInput_->setMaximumHeight(130);
    root->addWidget(contentInput_);

    auto* actionRow = new QHBoxLayout();
    auto* addBtn = new QPushButton("暂存到案头", this);
    addBtn->setProperty("primary", true);
    auto* pinBtn = new QPushButton("生成复盘卡并钉入导图", this);
    actionRow->addWidget(addBtn);
    actionRow->addWidget(pinBtn);
    actionRow->addStretch(1);
    root->addLayout(actionRow);

    root->addWidget(new QLabel("待整理记录：", this));
    listWidget_ = new QListWidget(this);
    root->addWidget(listWidget_, 1);

    connect(addBtn, &QPushButton::clicked, this, [this]() {
        const QString title = titleInput_->text().trimmed();
        const QString content = contentInput_->toPlainText().trimmed();
        if (title.isEmpty() || content.isEmpty()) return;
        emit itemCaptured(typeCombo_->currentData().toString(), title, content);
        titleInput_->clear();
        contentInput_->clear();
    });

    connect(pinBtn, &QPushButton::clicked, this, [this]() {
        if (auto* cur = listWidget_->currentItem()) {
            const int64_t id = cur->data(Qt::UserRole).toLongLong();
            if (id > 0) emit pinToCanvasRequested(id);
        }
    });
}

void InboxDialog::setItems(const std::vector<core::InboxItem>& items) {
    listWidget_->clear();
    for (const auto& item : items) {
        auto* row = new QListWidgetItem(
            QString("[%1] %2\n%3")
                .arg(QString::fromStdString(item.itemType))
                .arg(QString::fromStdString(item.title))
                .arg(QString::fromStdString(item.content.substr(0, 120))),
            listWidget_
        );
        row->setData(Qt::UserRole, QVariant::fromValue<qlonglong>(item.id));
    }
}

} // namespace codelabe::ui
