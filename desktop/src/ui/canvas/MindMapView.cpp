#include "ui/canvas/MindMapView.h"
#include "ui/canvas/BundledEdgeItem.h"

#include <QCursor>
#include <QGestureEvent>
#include <QKeyEvent>
#include <QNativeGestureEvent>
#include <QPinchGesture>
#include <QWheelEvent>
#include <unordered_set>

namespace codelabe::ui {

MindMapView::MindMapView(QWidget* parent)
    : QGraphicsView(parent),
      scene_(new QGraphicsScene(this)),
      radialMenu_(new RadialMenu(this)) {
    scene_->setItemIndexMethod(QGraphicsScene::BspTreeIndex);
    setScene(scene_);
    setRenderHint(QPainter::Antialiasing, true);
    setDragMode(QGraphicsView::ScrollHandDrag);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);
    setBackgroundBrush(QColor("#F8FAFC"));

    grabGesture(Qt::PinchGesture);

    connect(radialMenu_, &RadialMenu::actionTriggered, this, &MindMapView::radialActionRequested);
}

void MindMapView::syncEdgeEndpoints(const EdgeBinding& binding) {
    if (!binding.edge || !binding.src || !binding.dst) return;
    const QRectF srcRect = binding.src->sceneBoundingRect();
    const QRectF dstRect = binding.dst->sceneBoundingRect();
    const bool leftToRight = srcRect.center().x() <= dstRect.center().x();
    const QPointF p1(leftToRight ? srcRect.right() : srcRect.left(), srcRect.center().y());
    const QPointF p2(leftToRight ? dstRect.left() : dstRect.right(), dstRect.center().y());
    binding.edge->updateEndpoints(p1, p2);
}

void MindMapView::updateEdgesForNode(int64_t canvasNodeId) {
    for (const auto& binding : edgeBindings_) {
        if ((binding.src && binding.src->canvasNodeId() == canvasNodeId) ||
            (binding.dst && binding.dst->canvasNodeId() == canvasNodeId)) {
            syncEdgeEndpoints(binding);
        }
    }
}

void MindMapView::renderGraph(
    const std::vector<core::CanvasNode>& nodes,
    const std::vector<core::Symbol>& symbols,
    const std::vector<core::SymbolEdge>& edges,
    const std::vector<core::NoteAnchor>& anchors,
    const std::vector<core::CanvasLink>& canvasLinks
) {
    // Clear lookup maps before clearing the scene so no dangling pointers remain
    itemByNodeId_.clear();
    edgeBindings_.clear();
    scene_->clear();

    std::unordered_set<int64_t> driftedSymbols;
    for (const auto& a : anchors) {
        if (a.isDrifted && a.symbolId) {
            driftedSymbols.insert(*a.symbolId);
        }
    }

    std::unordered_map<int64_t, const core::Symbol*> symbolById;
    for (const auto& s : symbols) {
        symbolById[s.id] = &s;
    }

    std::unordered_map<int64_t, MindNodeItem*> itemBySymbolId;
    for (const auto& node : nodes) {
        bool drifted = node.targetSymbolId && driftedSymbols.contains(*node.targetSymbolId);
        bool godNode = false;
        if (node.targetSymbolId && symbolById.contains(*node.targetSymbolId)) {
            const auto* s = symbolById[*node.targetSymbolId];
            godNode = (s->inDegree + s->outDegree) >= 5;
        }

        auto* item = new MindNodeItem(node, drifted, godNode);
        item->setSemanticTier(currentTier_);
        scene_->addItem(item);
        itemByNodeId_[node.id] = item;
        if (node.targetSymbolId) {
            itemBySymbolId[*node.targetSymbolId] = item;
        }

        connect(item, &MindNodeItem::nodeSelected, this, &MindMapView::nodeSelected);
        connect(item, &MindNodeItem::nodePositionPreviewChanged, this, &MindMapView::updateEdgesForNode);
        connect(item, &MindNodeItem::nodePositionCommitted, this, &MindMapView::nodePositionCommitted);
    }

    for (const auto& edge : edges) {
        auto srcIt = itemBySymbolId.find(edge.srcSymbolId);
        auto dstIt = itemBySymbolId.find(edge.dstSymbolId);
        if (srcIt == itemBySymbolId.end() || dstIt == itemBySymbolId.end()) continue;

        const bool dashed = (edge.confidence != "EXTRACTED") || (edge.edgeKind == "TEMPORAL_COUPLE");
        const QColor color = (edge.edgeKind == "TEMPORAL_COUPLE") ? QColor("#DC2626") : QColor("#2563EB");

        auto* edgeItem = new BundledEdgeItem(
            QPointF{}, QPointF{}, QString::fromStdString(edge.label), dashed, color
        );
        scene_->addItem(edgeItem);
        EdgeBinding binding{edgeItem, srcIt->second, dstIt->second};
        syncEdgeEndpoints(binding);
        edgeBindings_.push_back(binding);
    }

    for (const auto& link : canvasLinks) {
        auto srcIt = itemByNodeId_.find(link.srcNodeId);
        auto dstIt = itemByNodeId_.find(link.dstNodeId);
        if (srcIt == itemByNodeId_.end() || dstIt == itemByNodeId_.end()) continue;

        const QColor color = link.colorHex.empty()
            ? QColor("#64748B")
            : QColor(QString::fromStdString(link.colorHex));
        auto* edgeItem = new BundledEdgeItem(
            QPointF{}, QPointF{}, QString::fromStdString(link.label), link.isDashed, color
        );
        scene_->addItem(edgeItem);
        EdgeBinding binding{edgeItem, srcIt->second, dstIt->second};
        syncEdgeEndpoints(binding);
        edgeBindings_.push_back(binding);
    }
}

void MindMapView::setSemanticTier(core::SemanticZoomTier tier) {
    currentTier_ = tier;
    for (auto& [_, item] : itemByNodeId_) {
        item->setSemanticTier(tier);
    }
    for (const auto& binding : edgeBindings_) {
        syncEdgeEndpoints(binding);
    }
    emit semanticTierChanged(tier);
}

void MindMapView::updateSemanticTierFromScale(qreal scaleFactor) {
    core::SemanticZoomTier next = core::SemanticZoomTier::Symbol;
    if (scaleFactor < 0.55) {
        next = core::SemanticZoomTier::Architecture;
    } else if (scaleFactor < 0.88) {
        next = core::SemanticZoomTier::Module;
    }
    if (next != currentTier_) {
        setSemanticTier(next);
    }
}

bool MindMapView::event(QEvent* event) {
    if (event->type() == QEvent::NativeGesture) {
        auto* nge = static_cast<QNativeGestureEvent*>(event);
        if (nge->gestureType() == Qt::ZoomNativeGesture) {
            const qreal factor = 1.0 + nge->value();
            if (factor > 0.2 && factor < 5.0) {
                scale(factor, factor);
                updateSemanticTierFromScale(transform().m11());
            }
            event->accept();
            return true;
        }
    }
    if (event->type() == QEvent::Gesture) {
        auto* gestureEvent = static_cast<QGestureEvent*>(event);
        if (QGesture* pinch = gestureEvent->gesture(Qt::PinchGesture)) {
            auto* pg = static_cast<QPinchGesture*>(pinch);
            if (pg->changeFlags() & QPinchGesture::ScaleFactorChanged) {
                scale(pg->scaleFactor(), pg->scaleFactor());
                updateSemanticTierFromScale(transform().m11());
            }
            return true;
        }
    }
    return QGraphicsView::event(event);
}

void MindMapView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers() & Qt::ControlModifier) {
        const qreal factor = event->angleDelta().y() > 0 ? 1.12 : 0.89;
        scale(factor, factor);
        updateSemanticTierFromScale(transform().m11());
        event->accept();
        return;
    }
    QGraphicsView::wheelEvent(event);
}

void MindMapView::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_A && !event->isAutoRepeat()) {
        radialMenu_->popupAt(QCursor::pos());
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        emit toggleInspectorRequested();
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

} // namespace codelabe::ui
