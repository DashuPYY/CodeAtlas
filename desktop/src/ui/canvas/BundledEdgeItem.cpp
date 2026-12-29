#include "ui/canvas/BundledEdgeItem.h"

#include <QPainter>
#include <QPainterPath>

namespace codelabe::ui {

BundledEdgeItem::BundledEdgeItem(
    const QPointF& src,
    const QPointF& dst,
    QString label,
    bool isDashed,
    QColor color,
    QGraphicsItem* parent
)
    : QGraphicsPathItem(parent),
      src_(src),
      dst_(dst),
      label_(std::move(label)),
      isDashed_(isDashed),
      color_(std::move(color)) {
    setZValue(-1.0);
    updateEndpoints(src_, dst_);
}

void BundledEdgeItem::updateEndpoints(const QPointF& src, const QPointF& dst) {
    src_ = src;
    dst_ = dst;
    const qreal dx = qAbs(dst_.x() - src_.x()) * 0.45;
    const QPointF c1(src_.x() + (dst_.x() >= src_.x() ? dx : -dx), src_.y());
    const QPointF c2(dst_.x() - (dst_.x() >= src_.x() ? dx : -dx), dst_.y());

    QPainterPath bezier(src_);
    bezier.cubicTo(c1, c2, dst_);
    setPath(bezier);
}

void BundledEdgeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* /*option*/, QWidget* /*widget*/) {
    painter->setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color_, 1.8);
    if (isDashed_) {
        pen.setStyle(Qt::DashLine);
    }
    painter->setPen(pen);
    painter->drawPath(path());

    if (!label_.isEmpty()) {
        const QPointF mid = path().pointAtPercent(0.5);
        QFont f = painter->font();
        f.setPointSize(8);
        painter->setFont(f);
        painter->setPen(QColor("#475569"));
        painter->drawText(QRectF(mid.x() - 70, mid.y() - 16, 140, 16), Qt::AlignCenter, label_);
    }
}

} // namespace codelabe::ui
