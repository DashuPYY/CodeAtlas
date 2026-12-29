#pragma once

#include "core/Models.h"

#include <QGraphicsObject>
#include <QRectF>

namespace codelabe::ui {

/**
 * Custom-painted rounded spatial mind map node item supporting:
 * - Semantic zoom detail level (Architecture / Module / Symbol)
 * - Amber Doc-Drift warning badge
 * - Expand/collapse members and drag-persisted coordinates
 */
class MindNodeItem : public QGraphicsObject {
    Q_OBJECT
public:
    MindNodeItem(
        core::CanvasNode nodeData,
        bool isDrifted = false,
        bool isGodNode = false,
        QGraphicsItem* parent = nullptr
    );

    QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

    void setSemanticTier(core::SemanticZoomTier tier);
    void setDrifted(bool drifted);
    void setCollapsed(bool collapsed);

    int64_t canvasNodeId() const noexcept { return node_.id; }
    const core::CanvasNode& nodeData() const noexcept { return node_; }

signals:
    void nodeSelected(int64_t canvasNodeId);
    void nodePositionPreviewChanged(int64_t canvasNodeId);
    void nodePositionCommitted(int64_t canvasNodeId, double x, double y);

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override;
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override;

private:
    core::CanvasNode node_;
    core::SemanticZoomTier tier_{core::SemanticZoomTier::Symbol};
    bool isDrifted_{false};
    bool isGodNode_{false};
    QPointF dragStartPos_;
};

} // namespace codelabe::ui
