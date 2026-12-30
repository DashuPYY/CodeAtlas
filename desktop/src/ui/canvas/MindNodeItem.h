#pragma once

#include "core/Models.h"
#include "ui/theme/ThemePalette.h"

#include <QGraphicsObject>
#include <QRectF>

namespace codelabe::ui {

enum class HighlightRole {
    Normal,
    Dimmed,
    Selected,
    Upstream,
    Downstream,
    Temporal
};

/**
 * Custom-painted rounded spatial mind map node item supporting:
 * - Semantic zoom detail level (Architecture / Module / Symbol)
 * - Full Light/Dark ThemePalette cohesion with elevation shadow & hover highlight
 * - Left category accent bar & rounded status badges (God Node / Doc-Drift / Impact)
 * - Expand/collapse members and mouse-release persisted coordinates
 */
class MindNodeItem : public QGraphicsObject {
    Q_OBJECT
public:
    MindNodeItem(
        core::CanvasNode nodeData,
        bool isDrifted = false,
        bool isGodNode = false,
        const ThemePalette& palette = ThemePalette::light(),
        QGraphicsItem* parent = nullptr
    );

    QRectF boundingRect() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

    void setSemanticTier(core::SemanticZoomTier tier);
    void setDrifted(bool drifted);
    void setCollapsed(bool collapsed);
    void setHighlightRole(HighlightRole role);
    void applyTheme(const ThemePalette& palette);

    int64_t canvasNodeId() const noexcept { return node_.id; }
    const core::CanvasNode& nodeData() const noexcept { return node_; }

signals:
    void nodeSelected(int64_t canvasNodeId);
    void nodePositionPreviewChanged(int64_t canvasNodeId);
    void nodePositionCommitted(int64_t canvasNodeId, double x, double y);

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override;
    void hoverEnterEvent(QGraphicsSceneHoverEvent* event) override;
    void hoverLeaveEvent(QGraphicsSceneHoverEvent* event) override;
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override;

private:
    core::CanvasNode node_;
    core::SemanticZoomTier tier_{core::SemanticZoomTier::Symbol};
    HighlightRole highlightRole_{HighlightRole::Normal};
    bool isDrifted_{false};
    bool isGodNode_{false};
    bool hovered_{false};
    ThemePalette palette_;
    QPointF dragStartPos_;
};

} // namespace codelabe::ui
