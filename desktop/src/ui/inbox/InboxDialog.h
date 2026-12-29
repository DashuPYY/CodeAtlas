#pragma once

#include "core/Models.h"

#include <QComboBox>
#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <vector>

namespace codelabe::ui {

/**
 * Quick-capture troubleshooting Inbox ("案头") for staging crash stack traces,
 * ASan reports, and protocol notes, then pinning them onto the mind map canvas.
 */
class InboxDialog : public QDialog {
    Q_OBJECT
public:
    explicit InboxDialog(QWidget* parent = nullptr);

    void setItems(const std::vector<core::InboxItem>& items);

signals:
    void itemCaptured(const QString& itemType, const QString& title, const QString& content);
    void pinToCanvasRequested(int64_t inboxItemId);

private:
    QComboBox* typeCombo_{nullptr};
    QLineEdit* titleInput_{nullptr};
    QPlainTextEdit* contentInput_{nullptr};
    QListWidget* listWidget_{nullptr};
};

} // namespace codelabe::ui
