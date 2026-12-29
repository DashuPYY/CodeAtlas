#include "mcp/UndoCommands.h"

#include <QString>

namespace codelabe::mcp {

UpsertReviewCardCommand::UpsertReviewCardCommand(
    storage::GraphDao& dao,
    core::CanvasNode node,
    std::function<void()> refreshCanvasCallback,
    QUndoCommand* parent
)
    : QUndoCommand(QString("MCP 写入复盘卡: %1").arg(QString::fromStdString(node.title)), parent),
      dao_(dao),
      node_(std::move(node)),
      refreshCanvas_(std::move(refreshCanvasCallback)) {}

void UpsertReviewCardCommand::redo() {
    createdId_ = dao_.upsertCanvasNode(node_);
    node_.id = createdId_;
    if (refreshCanvas_) refreshCanvas_();
}

void UpsertReviewCardCommand::undo() {
    if (createdId_ > 0) {
        dao_.deleteCanvasNode(createdId_);
    }
    if (refreshCanvas_) refreshCanvas_();
}

} // namespace codelabe::mcp
