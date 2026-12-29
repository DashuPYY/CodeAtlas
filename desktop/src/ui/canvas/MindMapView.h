#pragma once

#include "core/Models.h"
#include "ui/canvas/MindNodeItem.h"
#include "ui/canvas/RadialMenu.h"

#include <QGraphicsScene>
#include <QGraphicsView>
#include <unordered_map>
#include <vector>

namespace codelabe::ui {

class BundledEdgeItem;

/**
 * QGraphicsView spatial canvas with BSP tree indexing (no deprecated macOS
 * OpenGL viewport), pinch & macOS trackpad native gesture support, semantic
 * zoom tiering, live-following edges, and 'A' key radial menu.
 */
class MindMapView : public QGraphicsView {
    Q_OBJECT
public:
    explicit MindMapView(QWidget* parent = nullptr);

    void renderGraph(
        const std::vector<core::CanvasNode>& nodes,
        const std::vector<core::Symbol>& symbols,
        const std::vector<core::SymbolEdge>& edges,
        const std::vector<core::NoteAnchor>& anchors,
        const std::vector<core::CanvasLink>& canvasLinks = {}
    );

    void setSemanticTier(core::SemanticZoomTier tier);
    core::SemanticZoomTier semanticTier() const noexcept { return currentTier_; }

signals:
    void nodeSelected(int64_t canvasNodeId);
    void nodePositionCommitted(int64_t canvasNodeId, double x, double y);
    void semanticTierChanged(core::SemanticZoomTier tier);
    void radialActionRequested(const QString& actionId);
    void toggleInspectorRequested();

protected:
    bool event(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    struct EdgeBinding {
        BundledEdgeItem* edge{nullptr};
        MindNodeItem* src{nullptr};
        MindNodeItem* dst{nullptr};
    };

    void updateSemanticTierFromScale(qreal scaleFactor);
    void updateEdgesForNode(int64_t canvasNodeId);
    static void syncEdgeEndpoints(const EdgeBinding& binding);

    QGraphicsScene* scene_{nullptr};
    RadialMenu* radialMenu_{nullptr};
    core::SemanticZoomTier currentTier_{core::SemanticZoomTier::Symbol};
    std::unordered_map<int64_t, MindNodeItem*> itemByNodeId_;
    std::vector<EdgeBinding> edgeBindings_;
};

} // namespace codelabe::ui
