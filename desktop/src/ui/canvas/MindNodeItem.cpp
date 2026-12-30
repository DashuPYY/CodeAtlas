#include "ui/canvas/MindNodeItem.h"

#include <QFontMetrics>
#include <QGraphicsSceneHoverEvent>
#include <QGraphicsSceneMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOptionGraphicsItem>

namespace codelabe::ui {

MindNodeItem::MindNodeItem(
    core::CanvasNode nodeData,
    bool isDrifted,
    bool isGodNode,
    const ThemePalette& palette,
    QGraphicsItem* parent
)
    : QGraphicsObject(parent),
      node_(std::move(nodeData)),
      isDrifted_(isDrifted),
      isGodNode_(isGodNode),
      palette_(palette) {
    setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
    setAcceptHoverEvents(true);
    setCursor(Qt::OpenHandCursor);
    setPos(node_.posX, node_.posY);
}

QRectF MindNodeItem::boundingRect() const {
    const qreal height = (tier_ == core::SemanticZoomTier::Symbol && !node_.isCollapsed) ? 108.0 : 72.0;
    return QRectF(-4.0, -4.0, 252.0, height + 10.0);
}

void MindNodeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* /*widget*/) {
    painter->setRenderHint(QPainter::Antialiasing, true);

    const qreal cardH = (tier_ == core::SemanticZoomTier::Symbol && !node_.isCollapsed) ? 104.0 : 68.0;
    const QRectF cardRect(0.0, 0.0, 244.0, cardH);
    const bool selected = (option->state & QStyle::State_Selected) != 0 ||
                          (highlightRole_ == HighlightRole::Selected);

    // Soft elevation drop shadow
    painter->setPen(Qt::NoPen);
    painter->setBrush(palette_.shadow);
    painter->drawRoundedRect(cardRect.translated(0.0, 3.0), 11.0, 11.0);

    // Impact-chain halo & semantic border color
    QColor borderColor = palette_.border;
    qreal borderWidth = 1.0;
    if (selected) {
        borderColor = palette_.accentPrimary;
        borderWidth = 2.2;
        QColor halo = palette_.accentPrimary;
        halo.setAlpha(palette_.isDark ? 60 : 36);
        painter->setPen(QPen(halo, 5.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(cardRect.adjusted(-1.5, -1.5, 1.5, 1.5), 11.5, 11.5);
    } else if (highlightRole_ == HighlightRole::Upstream) {
        borderColor = palette_.isDark ? QColor("#38BDF8") : QColor("#0284C7");
        borderWidth = 2.0;
    } else if (highlightRole_ == HighlightRole::Downstream) {
        borderColor = palette_.accentViolet;
        borderWidth = 2.0;
    } else if (highlightRole_ == HighlightRole::Temporal) {
        borderColor = palette_.edgeTemporal;
        borderWidth = 2.0;
    } else if (isDrifted_) {
        borderColor = palette_.driftBorder;
        borderWidth = 1.5;
    } else if (hovered_) {
        borderColor = palette_.borderHover;
        borderWidth = 1.5;
    }

    painter->setBrush(hovered_ && !selected ? palette_.surfaceHover : palette_.surface);
    painter->setPen(QPen(borderColor, borderWidth));
    painter->drawRoundedRect(cardRect, 10.0, 10.0);

    // Left category accent stripe clipped to rounded card
    QColor stripeColor = isDrifted_ ? palette_.driftBorder
                       : (node_.nodeType == "review_card" ? palette_.accentViolet
                          : (!node_.colorHex.empty() ? QColor(QString::fromStdString(node_.colorHex))
                             : palette_.accentPrimary));
    painter->save();
    QPainterPath clipPath;
    clipPath.addRoundedRect(cardRect.adjusted(0.5, 0.5, -0.5, -0.5), 9.5, 9.5);
    painter->setClipPath(clipPath);
    painter->setPen(Qt::NoPen);
    painter->setBrush(stripeColor);
    painter->drawRect(QRectF(0.0, 0.0, 4.5, cardH));
    painter->restore();

    // Title (elided cleanly)
    QFont titleFont = painter->font();
    titleFont.setBold(true);
    titleFont.setPointSize(10);
    painter->setFont(titleFont);
    painter->setPen(palette_.textPrimary);
    const QRectF titleRect = cardRect.adjusted(14, 10, -12, -cardH + 32);
    const QFontMetrics titleFm(titleFont);
    const QString elidedTitle = titleFm.elidedText(
        QString::fromStdString(node_.title), Qt::ElideRight, static_cast<int>(titleRect.width())
    );
    painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, elidedTitle);

    // Metadata + crisp inline status badges
    QFont badgeFont = painter->font();
    badgeFont.setBold(true);
    badgeFont.setPointSize(8);
    painter->setFont(badgeFont);
    const QFontMetrics badgeFm(badgeFont);

    qreal cursorX = 14.0;
    const qreal badgeY = 36.0;
    const qreal badgeH = 19.0;

    auto drawChip = [&](const QString& text, const QColor& bg, const QColor& fg) {
        const qreal w = badgeFm.horizontalAdvance(text) + 12.0;
        if (cursorX + w > cardRect.right() - 10.0) return;
        const QRectF chipRect(cursorX, badgeY, w, badgeH);
        painter->setPen(Qt::NoPen);
        painter->setBrush(bg);
        painter->drawRoundedRect(chipRect, 5.0, 5.0);
        painter->setPen(fg);
        painter->drawText(chipRect, Qt::AlignCenter, text);
        cursorX += w + 6.0;
    };

    const QString typeLabel = (node_.nodeType == "review_card")
        ? QStringLiteral("审阅卡")
        : (node_.nodeType == "cluster" ? QStringLiteral("子系统") : QStringLiteral("符号"));
    drawChip(typeLabel, palette_.isDark ? QColor("#212836") : QColor("#F1F5F9"), palette_.textSecondary);

    if (isGodNode_) {
        drawChip(QStringLiteral("枢纽类"), palette_.godNodeBg, palette_.godNodeFg);
    }
    if (isDrifted_) {
        drawChip(QStringLiteral("文档过期"), palette_.driftBadgeBg, palette_.driftBadgeFg);
    }
    if (highlightRole_ == HighlightRole::Upstream) {
        drawChip(
            QStringLiteral("上游"),
            palette_.isDark ? QColor("#0C4A6E") : QColor("#E0F2FE"),
            palette_.isDark ? QColor("#7DD3FC") : QColor("#0369A1")
        );
    } else if (highlightRole_ == HighlightRole::Downstream) {
        drawChip(
            QStringLiteral("下游"),
            palette_.isDark ? QColor("#2E1065") : QColor("#F3E8FF"),
            palette_.isDark ? QColor("#C4B5FD") : QColor("#6D28D9")
        );
    } else if (highlightRole_ == HighlightRole::Temporal) {
        drawChip(
            QStringLiteral("共变"),
            palette_.isDark ? QColor("#450A0A") : QColor("#FEE2E2"),
            palette_.isDark ? QColor("#FCA5A5") : QColor("#B91C1C")
        );
    }

    // Optional sticky note / detail snippet in expanded Symbol tier
    if (tier_ == core::SemanticZoomTier::Symbol && !node_.isCollapsed) {
        QFont bodyFont = painter->font();
        bodyFont.setBold(false);
        bodyFont.setPointSize(8);
        painter->setFont(bodyFont);
        painter->setPen(palette_.textMuted);
        const QString snippet = !node_.stickyNote.empty()
            ? QString::fromStdString(node_.stickyNote)
            : QStringLiteral("双击折叠 · 按 Space 预览源码与笔记");
        painter->drawText(cardRect.adjusted(14, 62, -12, -8), Qt::TextWordWrap, snippet);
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

void MindNodeItem::setHighlightRole(HighlightRole role) {
    if (highlightRole_ == role) return;
    highlightRole_ = role;
    setOpacity(role == HighlightRole::Dimmed ? 0.25 : 1.0);
    setZValue(role == HighlightRole::Selected ? 2.0 : (role == HighlightRole::Dimmed ? 0.0 : 1.0));
    update();
}

void MindNodeItem::applyTheme(const ThemePalette& palette) {
    palette_ = palette;
    update();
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

void MindNodeItem::hoverEnterEvent(QGraphicsSceneHoverEvent* event) {
    hovered_ = true;
    update();
    QGraphicsObject::hoverEnterEvent(event);
}

void MindNodeItem::hoverLeaveEvent(QGraphicsSceneHoverEvent* event) {
    hovered_ = false;
    update();
    QGraphicsObject::hoverLeaveEvent(event);
}

void MindNodeItem::mousePressEvent(QGraphicsSceneMouseEvent* event) {
    dragStartPos_ = pos();
    setCursor(Qt::ClosedHandCursor);
    emit nodeSelected(node_.id);
    QGraphicsObject::mousePressEvent(event);
}

void MindNodeItem::mouseReleaseEvent(QGraphicsSceneMouseEvent* event) {
    setCursor(Qt::OpenHandCursor);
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
