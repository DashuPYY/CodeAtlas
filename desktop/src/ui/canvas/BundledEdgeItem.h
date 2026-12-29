#pragma once

#include <QColor>
#include <QGraphicsPathItem>
#include <QPointF>
#include <QString>

namespace codelabe::ui {

/**
 * Bundled cubic Bezier edge connecting spatial canvas nodes:
 * - Solid stroke for static AST EXTRACTED calls / inheritance
 * - Dashed stroke for INFERRED business links or TEMPORAL_COUPLE edges
 */
class BundledEdgeItem : public QGraphicsPathItem {
public:
    BundledEdgeItem(
        const QPointF& src,
        const QPointF& dst,
        QString label,
        bool isDashed,
        QColor color = QColor("#2563EB"),
        QGraphicsItem* parent = nullptr
    );

    void updateEndpoints(const QPointF& src, const QPointF& dst);
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

private:
    QPointF src_;
    QPointF dst_;
    QString label_;
    bool isDashed_{false};
    QColor color_;
};

} // namespace codelabe::ui
