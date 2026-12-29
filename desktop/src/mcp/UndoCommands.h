#pragma once

#include "core/Models.h"
#include "storage/GraphDao.h"

#include <QUndoCommand>
#include <functional>

namespace codelabe::mcp {

/**
 * Reversible QUndoCommand wrapping AI/MCP review card creation on the spatial
 * canvas so every automated write can be undone with Ctrl+Z.
 */
class UpsertReviewCardCommand : public QUndoCommand {
public:
    UpsertReviewCardCommand(
        storage::GraphDao& dao,
        core::CanvasNode node,
        std::function<void()> refreshCanvasCallback,
        QUndoCommand* parent = nullptr
    );

    void redo() override;
    void undo() override;

    int64_t createdNodeId() const noexcept { return createdId_; }

private:
    storage::GraphDao& dao_;
    core::CanvasNode node_;
    int64_t createdId_{0};
    std::function<void()> refreshCanvas_;
};

} // namespace codelabe::mcp
