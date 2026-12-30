#pragma once

#include "ui/theme/ThemePalette.h"

#include <QColor>
#include <QGraphicsPathItem>
#include <QPointF>
#include <QString>

namespace codelabe::ui {

/**
 * Bundled cubic Bezier edge connecting spatial canvas nodes:
 * - Solid stroke for static AST EXTRACTED calls / inheritance
 * - Dashed stroke for INFERRED business links or TEMPORAL_COUPLE edges
 * - Includes directional arrowhead and theme-aware pill label backdrop
 */
class BundledEdgeItem : public QGraphicsPathItem {
public:
    BundledEdgeItem(
        const QPointF& src,
        const QPointF& dst,
        QString label,
        bool isDashed,
        QColor color = QColor("#2563EB"),
        const ThemePalette& palette = ThemePalette::light(),
        QGraphicsItem* parent = nullptr
    );

    void updateEndpoints(const QPointF& src, const QPointF& dst);
    void setHighlightState(bool highlighted, bool dimmed);
    void applyTheme(const ThemePalette& palette);
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

private:
    QPointF src_;
    QPointF dst_;
    QString label_;
    bool isDashed_{false};
    bool highlighted_{false};
    bool dimmed_{false};
    QColor color_;
    ThemePalette palette_;
};

} // namespace codelabe::ui
