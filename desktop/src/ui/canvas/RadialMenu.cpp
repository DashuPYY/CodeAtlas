#include "ui/canvas/RadialMenu.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QtMath>

namespace codelabe::ui {

RadialMenu::RadialMenu(QWidget* parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint) {
    setAttribute(Qt::WA_TranslucentBackground);
    setMouseTracking(true);
    setFixedSize(220, 220);

    sectors_ = {
        {QString::fromLatin1(kActionAddSticky), QStringLiteral("新增批注卡")},
        {QString::fromLatin1(kActionConnectLink), QStringLiteral("关联连线")},
        {QString::fromLatin1(kActionCheckDrift), QStringLiteral("漂移巡检")},
        {QString::fromLatin1(kActionToggleInspector), QStringLiteral("切换预览")},
    };
}

void RadialMenu::popupAt(const QPoint& globalCenter) {
    hoveredIndex_ = -1;
    move(globalCenter.x() - width() / 2, globalCenter.y() - height() / 2);
    show();
    raise();
    setFocus();
}

int RadialMenu::sectorIndexAt(const QPoint& localPos) const {
    const QPointF center(width() / 2.0, height() / 2.0);
    const QPointF delta = QPointF(localPos) - center;
    const qreal dist = qHypot(delta.x(), delta.y());
    if (dist < 28.0 || dist > 105.0) return -1;

    qreal angleDeg = qRadiansToDegrees(qAtan2(-delta.y(), delta.x()));
    if (angleDeg < 0) angleDeg += 360.0;
    const int count = static_cast<int>(sectors_.size());
    return static_cast<int>(angleDeg / (360.0 / count)) % count;
}

void RadialMenu::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF outerRect(8, 8, width() - 16, height() - 16);
    const int count = static_cast<int>(sectors_.size());
    const qreal spanDeg = 360.0 / count;

    for (int i = 0; i < count; ++i) {
        const qreal startDeg = i * spanDeg;
        p.setBrush(i == hoveredIndex_ ? QColor("#2563EB") : QColor(255, 255, 255, 240));
        p.setPen(QPen(QColor("#CBD5E1"), 1.2));
        p.drawPie(outerRect, static_cast<int>(startDeg * 16), static_cast<int>(spanDeg * 16));

        const qreal midRad = qDegreesToRadians(startDeg + spanDeg / 2.0);
        const QPointF labelPt(
            width() / 2.0 + qCos(midRad) * 66.0,
            height() / 2.0 - qSin(midRad) * 66.0
        );
        p.setPen(i == hoveredIndex_ ? QColor("#FFFFFF") : QColor("#0F172A"));
        p.drawText(QRectF(labelPt.x() - 42, labelPt.y() - 12, 84, 24), Qt::AlignCenter, sectors_[i].label);
    }

    // Center hub
    p.setBrush(QColor("#0F172A"));
    p.setPen(Qt::NoPen);
    p.drawEllipse(QPointF(width() / 2.0, height() / 2.0), 28, 28);
    p.setPen(QColor("#FFFFFF"));
    p.drawText(QRectF(width() / 2.0 - 28, height() / 2.0 - 12, 56, 24), Qt::AlignCenter, "星盘");
}

void RadialMenu::mouseMoveEvent(QMouseEvent* event) {
    const int idx = sectorIndexAt(event->pos());
    if (idx != hoveredIndex_) {
        hoveredIndex_ = idx;
        update();
    }
}

void RadialMenu::mousePressEvent(QMouseEvent* event) {
    const int idx = sectorIndexAt(event->pos());
    hide();
    if (idx >= 0 && idx < static_cast<int>(sectors_.size())) {
        emit actionTriggered(sectors_[idx].id);
    }
}

void RadialMenu::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape || event->key() == Qt::Key_A) {
        hide();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace codelabe::ui
