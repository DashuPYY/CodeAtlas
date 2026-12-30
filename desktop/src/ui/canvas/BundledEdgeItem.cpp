#include "ui/canvas/BundledEdgeItem.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QtMath>

namespace codelabe::ui {

BundledEdgeItem::BundledEdgeItem(
    const QPointF& src,
    const QPointF& dst,
    QString label,
    bool isDashed,
    QColor color,
    const ThemePalette& palette,
    QGraphicsItem* parent
)
    : QGraphicsPathItem(parent),
      src_(src),
      dst_(dst),
      label_(std::move(label)),
      isDashed_(isDashed),
      color_(std::move(color)),
      palette_(palette) {
    setZValue(-1.0);
    updateEndpoints(src_, dst_);
}

void BundledEdgeItem::updateEndpoints(const QPointF& src, const QPointF& dst) {
    src_ = src;
    dst_ = dst;
    const qreal dx = std::max(44.0, qAbs(dst_.x() - src_.x()) * 0.45);
    const QPointF c1(src_.x() + (dst_.x() >= src_.x() ? dx : -dx), src_.y());
    const QPointF c2(dst_.x() - (dst_.x() >= src_.x() ? dx : -dx), dst_.y());

    QPainterPath bezier(src_);
    bezier.cubicTo(c1, c2, dst_);
    setPath(bezier);
}

void BundledEdgeItem::setHighlightState(bool highlighted, bool dimmed) {
    highlighted_ = highlighted;
    dimmed_ = dimmed;
    setOpacity(dimmed_ ? 0.14 : (highlighted_ ? 1.0 : 0.9));
    setZValue(highlighted_ ? 0.5 : (dimmed_ ? -2.0 : -1.0));
    update();
}

void BundledEdgeItem::applyTheme(const ThemePalette& palette) {
    palette_ = palette;
    update();
}

void BundledEdgeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* /*option*/, QWidget* /*widget*/) {
    painter->setRenderHint(QPainter::Antialiasing, true);

    const qreal strokeWidth = highlighted_ ? 2.6 : (dimmed_ ? 1.2 : 1.8);
    QPen pen(color_, strokeWidth, isDashed_ ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    if (isDashed_) {
        pen.setDashPattern({5.0, 4.0});
    }
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(path());

    // Draw directional arrowhead at destination endpoint
    if (path().length() > 16.0) {
        const qreal angleDeg = path().angleAtPercent(1.0);
        const qreal angleRad = qDegreesToRadians(-angleDeg);
        constexpr qreal arrowLen = 8.5;
        constexpr qreal spread = 0.42;

        const QPointF p1 = dst_ - QPointF(qCos(angleRad - spread) * arrowLen,
                                          qSin(angleRad - spread) * arrowLen);
        const QPointF p2 = dst_ - QPointF(qCos(angleRad + spread) * arrowLen,
                                          qSin(angleRad + spread) * arrowLen);
        QPolygonF arrow;
        arrow << dst_ << p1 << p2;
        painter->setPen(Qt::NoPen);
        painter->setBrush(color_);
        painter->drawPolygon(arrow);
    }

    if (!label_.isEmpty()) {
        const QPointF mid = path().pointAtPercent(0.5);
        QFont f = painter->font();
        f.setPointSize(8);
        f.setWeight(QFont::Medium);
        painter->setFont(f);

        const QFontMetrics fm(f);
        const qreal w = fm.horizontalAdvance(label_) + 14.0;
        const qreal h = 18.0;
        const QRectF pill(mid.x() - w / 2.0, mid.y() - h / 2.0, w, h);

        painter->setPen(QPen(palette_.border, 1.0));
        painter->setBrush(palette_.edgeLabelBg);
        painter->drawRoundedRect(pill, 6.0, 6.0);

        painter->setPen(palette_.textSecondary);
        painter->drawText(pill, Qt::AlignCenter, label_);
    }
}

} // namespace codelabe::ui
