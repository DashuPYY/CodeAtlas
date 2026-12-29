#include "ui/canvas/MindNodeItem.h"

#include <QGraphicsSceneMouseEvent>
#include <QPainter>
#include <QStyleOptionGraphicsItem>

namespace codelabe::ui {

MindNodeItem::MindNodeItem(
    core::CanvasNode nodeData,
    bool isDrifted,
    bool isGodNode,
    QGraphicsItem* parent
)
    : QGraphicsObject(parent),
      node_(std::move(nodeData)),
      isDrifted_(isDrifted),
      isGodNode_(isGodNode) {
    setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
    setPos(node_.posX, node_.posY);
}

QRectF MindNodeItem::boundingRect() const {
    const qreal height = (tier_ == core::SemanticZoomTier::Symbol && !node_.isCollapsed) ? 104.0 : 68.0;
    return QRectF(0.0, 0.0, 236.0, height);
}

void MindNodeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* /*widget*/) {
    painter->setRenderHint(QPainter::Antialiasing, true);
    const QRectF rect = boundingRect().adjusted(1, 1, -1, -1);

    const bool selected = (option->state & QStyle::State_Selected) != 0;
    QColor borderColor = selected ? QColor("#2563EB")
                       : isDrifted_ ? QColor("#D97706")
                       : QColor("#CBD5E1");

    painter->setBrush(QColor("#FFFFFF"));
    painter->setPen(QPen(borderColor, selected ? 2.0 : 1.2));
    painter->drawRoundedRect(rect, 10.0, 10.0);

    // Title
    QFont titleFont = painter->font();
    titleFont.setBold(true);
    titleFont.setPointSize(10);
    painter->setFont(titleFont);
    painter->setPen(QColor("#0F172A"));
    painter->drawText(rect.adjusted(12, 10, -12, -30), Qt::AlignLeft | Qt::AlignTop,
                      QString::fromStdString(node_.title));

    // Metadata line: God Node / Drift status
    QFont metaFont = painter->font();
    metaFont.setBold(false);
    metaFont.setPointSize(8);
    painter->setFont(metaFont);

    QStringList meta;
    meta << QString::fromStdString(node_.nodeType);
    if (isGodNode_) meta << "枢纽类";
    if (isDrifted_) meta << "文档过期";

    painter->setPen(isDrifted_ ? QColor("#B45309") : QColor("#64748B"));
    painter->drawText(rect.adjusted(12, 34, -12, -10), Qt::AlignLeft | Qt::AlignTop, meta.join(" · "));

    // Sticky note or preview snippet when expanded in Symbol tier
    if (tier_ == core::SemanticZoomTier::Symbol && !node_.isCollapsed && !node_.stickyNote.empty()) {
        painter->setPen(QColor("#475569"));
        painter->drawText(rect.adjusted(12, 56, -12, -8), Qt::TextWordWrap,
                          QString::fromStdString(node_.stickyNote));
    }
}

void MindNodeItem::setSemanticTier(core::SemanticZoomTier tier) {
    if (tier_ == tier) return;
    prepareGeometryChange();
    tier_ = tier;
    update();
}

void MindNodeItem::setDrifted(bool drifted) {
    isDrifted_ = drifted;
    update();
}

void MindNodeItem::setCollapsed(bool collapsed) {
    prepareGeometryChange();
    node_.isCollapsed = collapsed;
    update();
    emit nodePositionPreviewChanged(node_.id);
}

QVariant MindNodeItem::itemChange(GraphicsItemChange change, const QVariant& value) {
    if (change == ItemPositionHasChanged) {
        const QPointF p = value.toPointF();
        node_.posX = p.x();
        node_.posY = p.y();
        emit nodePositionPreviewChanged(node_.id);
    }
    return QGraphicsObject::itemChange(change, value);
}

void MindNodeItem::mousePressEvent(QGraphicsSceneMouseEvent* event) {
    dragStartPos_ = pos();
    emit nodeSelected(node_.id);
    QGraphicsObject::mousePressEvent(event);
}

void MindNodeItem::mouseReleaseEvent(QGraphicsSceneMouseEvent* event) {
    QGraphicsObject::mouseReleaseEvent(event);
    const QPointF endPos = pos();
    if (endPos != dragStartPos_) {
        node_.posX = endPos.x();
        node_.posY = endPos.y();
        emit nodePositionCommitted(node_.id, endPos.x(), endPos.y());
    }
}

void MindNodeItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) {
    setCollapsed(!node_.isCollapsed);
    QGraphicsObject::mouseDoubleClickEvent(event);
}

} // namespace codelabe::ui
