#include "ui/canvas/MindMapView.h"
#include "ui/canvas/BundledEdgeItem.h"

#include <QContextMenuEvent>
#include <QCursor>
#include <QFont>
#include <QGestureEvent>
#include <QGraphicsSceneMouseEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPinchGesture>
#include <QResizeEvent>
#include <QVarLengthArray>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <functional>
#include <queue>
#include <unordered_set>

namespace codelabe::ui {

/**
 * Stacked-card visual representing a folded file or architectural cluster
 * group on the spatial canvas. Double-clicking expands all member nodes.
 */
class CollapsedGroupItem : public QGraphicsItem {
public:
    CollapsedGroupItem(
        QString groupKey,
        QString title,
        int memberCount,
        bool hasDrift,
        bool hasGodNode,
        const ThemePalette& palette,
        std::function<void(const QString&)> onExpand,
        std::function<void(const QString&)> onMoved
    )
        : groupKey_(std::move(groupKey)),
          title_(std::move(title)),
          memberCount_(memberCount),
          hasDrift_(hasDrift),
          hasGodNode_(hasGodNode),
          palette_(palette),
          onExpand_(std::move(onExpand)),
          onMoved_(std::move(onMoved)) {
        setFlag(QGraphicsItem::ItemIsMovable, true);
        setFlag(QGraphicsItem::ItemIsSelectable, true);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
        setAcceptHoverEvents(true);
        setCursor(Qt::PointingHandCursor);
        setZValue(1.5);
    }

    QRectF boundingRect() const override {
        return QRectF(0.0, 0.0, 236.0, 86.0);
    }

    void applyTheme(const ThemePalette& palette) {
        palette_ = palette;
        update();
    }

    const QString& groupKey() const noexcept { return groupKey_; }

    void paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) override {
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRectF card(0.0, 0.0, 224.0, 76.0);
        const QRectF stackBack = card.translated(6.0, 6.0);

        // Stacked back card to visually signify collapsed group
        QColor backFill = palette_.surfaceHover;
        painter->setPen(QPen(palette_.border, 1.2));
        painter->setBrush(backFill);
        painter->drawRoundedRect(stackBack, 12.0, 12.0);

        // Front card
        const QColor accent = hasDrift_
            ? palette_.driftBorder
            : (hasGodNode_ ? palette_.accentViolet : palette_.accentPrimary);
        painter->setPen(QPen(isSelected() || hovered_ ? accent : palette_.border, isSelected() ? 2.0 : 1.3));
        painter->setBrush(palette_.surfaceElevated);
        painter->drawRoundedRect(card, 12.0, 12.0);

        // Left accent ribbon
        QPainterPath ribbon;
        ribbon.addRoundedRect(QRectF(1.0, 10.0, 5.0, card.height() - 20.0), 2.5, 2.5);
        painter->fillPath(ribbon, accent);

        // Group title
        QFont titleFont;
        titleFont.setPointSizeF(9.5);
        titleFont.setBold(true);
        painter->setFont(titleFont);
        painter->setPen(palette_.textPrimary);
        const QString elided = painter->fontMetrics().elidedText(title_, Qt::ElideMiddle, 178);
        painter->drawText(QRectF(16.0, 12.0, 180.0, 22.0), Qt::AlignLeft | Qt::AlignVCenter, elided);

        // Expand "+" pill on top-right
        QRectF plusPill(196.0, 12.0, 18.0, 18.0);
        painter->setPen(Qt::NoPen);
        QColor pillBg = accent;
        pillBg.setAlpha(palette_.isDark ? 55 : 28);
        painter->setBrush(pillBg);
        painter->drawRoundedRect(plusPill, 5.0, 5.0);
        painter->setPen(accent);
        painter->drawText(plusPill, Qt::AlignCenter, QStringLiteral("+"));

        // Subtitle badges
        QFont subFont;
        subFont.setPointSizeF(8.2);
        painter->setFont(subFont);
        painter->setPen(palette_.textMuted);
        QString sub = QStringLiteral("已折叠 %1 个节点 · 双击展开").arg(memberCount_);
        if (hasDrift_) {
            sub += QStringLiteral(" · 含漂移");
        }
        painter->drawText(QRectF(16.0, 40.0, 198.0, 22.0), Qt::AlignLeft | Qt::AlignVCenter, sub);
    }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override {
        if (change == QGraphicsItem::ItemPositionHasChanged && onMoved_) {
            onMoved_(groupKey_);
        }
        return QGraphicsItem::itemChange(change, value);
    }

    void hoverEnterEvent(QGraphicsSceneHoverEvent* event) override {
        hovered_ = true;
        update();
        QGraphicsItem::hoverEnterEvent(event);
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent* event) override {
        hovered_ = false;
        update();
        QGraphicsItem::hoverLeaveEvent(event);
    }

    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override {
        event->accept();
        if (onExpand_) {
            const QString key = groupKey_;
            auto cb = onExpand_;
            cb(key);
        }
    }

private:
    QString groupKey_;
    QString title_;
    int memberCount_{0};
    bool hasDrift_{false};
    bool hasGodNode_{false};
    bool hovered_{false};
    ThemePalette palette_;
    std::function<void(const QString&)> onExpand_;
    std::function<void(const QString&)> onMoved_;
};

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
    setFrameShape(QFrame::NoFrame);
    setBackgroundBrush(palette_.canvasBg);

    grabGesture(Qt::PinchGesture);

    connect(radialMenu_, &RadialMenu::actionTriggered, this, &MindMapView::radialActionRequested);

    setupFindOverlay();
}

void MindMapView::setupFindOverlay() {
    findOverlay_ = new QFrame(this);
    findOverlay_->setVisible(false);
    findOverlay_->setFixedHeight(40);
    findOverlay_->setMinimumWidth(340);
    findOverlay_->setMaximumWidth(460);

    auto* row = new QHBoxLayout(findOverlay_);
    row->setContentsMargins(10, 5, 8, 5);
    row->setSpacing(6);

    findInput_ = new QLineEdit(findOverlay_);
    findInput_->setPlaceholderText(QStringLiteral("画布内查找节点 / 文件 / 符号 (Enter 下一项)"));
    findInput_->setClearButtonEnabled(true);
    findInput_->installEventFilter(this);
    connect(findInput_, &QLineEdit::textChanged, this, &MindMapView::runCanvasSearch);
    row->addWidget(findInput_, 1);

    findCountLabel_ = new QLabel(QStringLiteral("0 / 0"), findOverlay_);
    findCountLabel_->setMinimumWidth(42);
    findCountLabel_->setAlignment(Qt::AlignCenter);
    row->addWidget(findCountLabel_);

    findPrevBtn_ = new QPushButton(QStringLiteral("↑"), findOverlay_);
    findPrevBtn_->setFixedSize(26, 26);
    findPrevBtn_->setToolTip(QStringLiteral("上一个命中 (Shift+Enter)"));
    connect(findPrevBtn_, &QPushButton::clicked, this, [this]() { stepCanvasSearch(-1); });
    row->addWidget(findPrevBtn_);

    findNextBtn_ = new QPushButton(QStringLiteral("↓"), findOverlay_);
    findNextBtn_->setFixedSize(26, 26);
    findNextBtn_->setToolTip(QStringLiteral("下一个命中 (Enter)"));
    connect(findNextBtn_, &QPushButton::clicked, this, [this]() { stepCanvasSearch(1); });
    row->addWidget(findNextBtn_);

    findCloseBtn_ = new QPushButton(QStringLiteral("×"), findOverlay_);
    findCloseBtn_->setFixedSize(26, 26);
    findCloseBtn_->setToolTip(QStringLiteral("关闭查找 (Esc)"));
    connect(findCloseBtn_, &QPushButton::clicked, this, &MindMapView::closeCanvasSearch);
    row->addWidget(findCloseBtn_);

    styleFindOverlay();
}

void MindMapView::positionFindOverlay() {
    if (!findOverlay_) return;
    const int w = std::clamp(width() - 48, 340, 460);
    findOverlay_->setFixedWidth(w);
    findOverlay_->move((width() - w) / 2, 14);
}

void MindMapView::styleFindOverlay() {
    if (!findOverlay_) return;
    findOverlay_->setStyleSheet(QStringLiteral(
        "QFrame { background: %1; border: 1px solid %2; border-radius: 10px; }"
        "QLineEdit { background: transparent; border: none; color: %3; font-size: 12px; }"
        "QLabel { color: %4; font-size: 11px; }"
        "QPushButton { background: %5; border: 1px solid %2; border-radius: 6px; color: %3; font-weight: 600; }"
        "QPushButton:hover { border-color: %6; color: %6; }"
    ).arg(
        palette_.surfaceElevated.name(),
        palette_.border.name(),
        palette_.textPrimary.name(),
        palette_.textMuted.name(),
        palette_.surfaceHover.name(),
        palette_.accentPrimary.name()
    ));
}

void MindMapView::openCanvasSearch() {
    if (!findOverlay_ || !findInput_) return;
    positionFindOverlay();
    findOverlay_->setVisible(true);
    findOverlay_->raise();
    findInput_->setFocus();
    findInput_->selectAll();
    if (!findInput_->text().isEmpty()) {
        runCanvasSearch(findInput_->text());
    }
}

void MindMapView::closeCanvasSearch() {
    if (!findOverlay_) return;
    findOverlay_->setVisible(false);
    findMatches_.clear();
    findMatchIndex_ = -1;
    if (findCountLabel_) {
        findCountLabel_->setText(QStringLiteral("0 / 0"));
    }
    setFocus();
}

void MindMapView::runCanvasSearch(const QString& query) {
    findMatches_.clear();
    findMatchIndex_ = -1;

    const QString needle = query.trimmed().toLower();
    if (needle.isEmpty()) {
        if (findCountLabel_) findCountLabel_->setText(QStringLiteral("0 / 0"));
        return;
    }

    for (const auto& [nodeId, meta] : nodeMetaById_) {
        if (meta.titleLower.contains(needle) ||
            meta.qnameLower.contains(needle) ||
            meta.fileLower.contains(needle) ||
            meta.noteLower.contains(needle)) {
            findMatches_.push_back(nodeId);
        }
    }
    std::sort(findMatches_.begin(), findMatches_.end());

    if (findMatches_.empty()) {
        if (findCountLabel_) findCountLabel_->setText(QStringLiteral("0 / 0"));
        return;
    }

    findMatchIndex_ = 0;
    if (findCountLabel_) {
        findCountLabel_->setText(QStringLiteral("1 / %1").arg(findMatches_.size()));
    }
    focusNode(findMatches_[0]);
}

void MindMapView::stepCanvasSearch(int delta) {
    if (findMatches_.empty()) return;
    const int n = static_cast<int>(findMatches_.size());
    findMatchIndex_ = (findMatchIndex_ + delta + n) % n;
    if (findCountLabel_) {
        findCountLabel_->setText(QStringLiteral("%1 / %2").arg(findMatchIndex_ + 1).arg(n));
    }
    focusNode(findMatches_[static_cast<std::size_t>(findMatchIndex_)]);
}

QGraphicsItem* MindMapView::visualEndpointForNode(int64_t canvasNodeId) const {
    if (auto gIt = collapsedGroupKeyByNodeId_.find(canvasNodeId); gIt != collapsedGroupKeyByNodeId_.end()) {
        if (auto recIt = collapsedGroups_.find(gIt->second); recIt != collapsedGroups_.end() && recIt->second.item) {
            return recIt->second.item;
        }
    }
    if (auto it = itemByNodeId_.find(canvasNodeId); it != itemByNodeId_.end()) {
        return it->second;
    }
    return nullptr;
}

void MindMapView::syncEdgeEndpoints(const EdgeBinding& binding) {
    if (!binding.edge || !binding.src || !binding.dst) return;
    QGraphicsItem* srcVisual = visualEndpointForNode(binding.src->canvasNodeId());
    QGraphicsItem* dstVisual = visualEndpointForNode(binding.dst->canvasNodeId());
    if (!srcVisual || !dstVisual || srcVisual == dstVisual) {
        binding.edge->setVisible(false);
        return;
    }
    binding.edge->setVisible(true);
    const QRectF srcRect = srcVisual->sceneBoundingRect();
    const QRectF dstRect = dstVisual->sceneBoundingRect();
    const bool leftToRight = srcRect.center().x() <= dstRect.center().x();
    const QPointF p1(leftToRight ? srcRect.right() : srcRect.left(), srcRect.center().y());
    const QPointF p2(leftToRight ? dstRect.left() : dstRect.right(), dstRect.center().y());
    binding.edge->updateEndpoints(p1, p2);
}

void MindMapView::syncAllEdges() {
    for (const auto& binding : edgeBindings_) {
        syncEdgeEndpoints(binding);
    }
}

void MindMapView::updateEdgesForNode(int64_t canvasNodeId) {
    for (const auto& binding : edgeBindings_) {
        if ((binding.src && binding.src->canvasNodeId() == canvasNodeId) ||
            (binding.dst && binding.dst->canvasNodeId() == canvasNodeId)) {
            syncEdgeEndpoints(binding);
        }
    }
    if (docScopeFrame_ &&
        std::find(activeDocNodeIds_.begin(), activeDocNodeIds_.end(), canvasNodeId) != activeDocNodeIds_.end()) {
        rebuildDocScopeGeometry();
    }
}

void MindMapView::updateEdgesForGroup(const QString& groupKey) {
    auto it = collapsedGroups_.find(groupKey.toStdString());
    if (it == collapsedGroups_.end()) return;
    std::unordered_set<int64_t> members(it->second.memberNodeIds.begin(), it->second.memberNodeIds.end());
    for (const auto& binding : edgeBindings_) {
        if ((binding.src && members.contains(binding.src->canvasNodeId())) ||
            (binding.dst && members.contains(binding.dst->canvasNodeId()))) {
            syncEdgeEndpoints(binding);
        }
    }
}

void MindMapView::collapseGroup(
    const QString& groupKey,
    const QString& title,
    const std::vector<int64_t>& memberIds
) {
    const std::string keyStr = groupKey.toStdString();
    if (collapsedGroups_.contains(keyStr) || memberIds.size() < 2) {
        return;
    }

    std::vector<int64_t> validMembers;
    double sumX = 0.0;
    double sumY = 0.0;
    bool hasDrift = false;
    bool hasGod = false;
    for (int64_t id : memberIds) {
        if (collapsedGroupKeyByNodeId_.contains(id)) continue;
        auto it = itemByNodeId_.find(id);
        if (it == itemByNodeId_.end() || !it->second) continue;
        validMembers.push_back(id);
        sumX += it->second->pos().x();
        sumY += it->second->pos().y();
        if (auto mIt = nodeMetaById_.find(id); mIt != nodeMetaById_.end()) {
            hasDrift = hasDrift || mIt->second.isDrifted;
            hasGod = hasGod || mIt->second.isGodNode;
        }
    }
    if (validMembers.size() < 2) return;

    const QPointF centerPos(
        sumX / static_cast<double>(validMembers.size()),
        sumY / static_cast<double>(validMembers.size())
    );

    auto* groupItem = new CollapsedGroupItem(
        groupKey,
        title,
        static_cast<int>(validMembers.size()),
        hasDrift,
        hasGod,
        palette_,
        [this](const QString& key) { expandGroup(key); },
        [this](const QString& key) { updateEdgesForGroup(key); }
    );
    groupItem->setPos(centerPos);
    scene_->addItem(groupItem);

    for (int64_t id : validMembers) {
        if (auto it = itemByNodeId_.find(id); it != itemByNodeId_.end() && it->second) {
            it->second->setVisible(false);
        }
        collapsedGroupKeyByNodeId_[id] = keyStr;
    }

    collapsedGroups_.emplace(
        keyStr,
        CollapsedGroupRecord{groupKey, title, groupItem, std::move(validMembers), centerPos}
    );
    syncAllEdges();
}

void MindMapView::expandGroup(const QString& groupKey) {
    const std::string keyStr = groupKey.toStdString();
    auto it = collapsedGroups_.find(keyStr);
    if (it == collapsedGroups_.end()) return;

    const QPointF delta = it->second.item
        ? (it->second.item->pos() - it->second.anchorOrigin)
        : QPointF(0.0, 0.0);

    for (int64_t id : it->second.memberNodeIds) {
        collapsedGroupKeyByNodeId_.erase(id);
        if (auto nIt = itemByNodeId_.find(id); nIt != itemByNodeId_.end() && nIt->second) {
            if (!delta.isNull()) {
                nIt->second->setPos(nIt->second->pos() + delta);
            }
            nIt->second->setVisible(true);
        }
    }

    if (it->second.item) {
        scene_->removeItem(it->second.item);
        delete it->second.item;
    }
    collapsedGroups_.erase(it);
    syncAllEdges();
    if (docScopeFrame_) {
        rebuildDocScopeGeometry();
    }
}

void MindMapView::ensureNodeVisible(int64_t canvasNodeId) {
    if (auto it = collapsedGroupKeyByNodeId_.find(canvasNodeId); it != collapsedGroupKeyByNodeId_.end()) {
        const QString key = QString::fromStdString(it->second);
        expandGroup(key);
    }
}

void MindMapView::collapseAllByFile() {
    expandAllGroups();
    std::unordered_map<int64_t, std::vector<int64_t>> byFile;
    std::unordered_map<int64_t, QString> labelByFile;
    for (const auto& [nodeId, meta] : nodeMetaById_) {
        if (meta.fileId > 0) {
            byFile[meta.fileId].push_back(nodeId);
            labelByFile[meta.fileId] = meta.fileLabel.isEmpty()
                ? QStringLiteral("文件 #%1").arg(meta.fileId)
                : meta.fileLabel;
        }
    }
    for (const auto& [fileId, members] : byFile) {
        if (members.size() >= 2) {
            collapseGroup(QStringLiteral("file:%1").arg(fileId), labelByFile[fileId], members);
        }
    }
}

void MindMapView::collapseAllByCluster() {
    expandAllGroups();
    std::unordered_map<int, std::vector<int64_t>> byCluster;
    for (const auto& [nodeId, meta] : nodeMetaById_) {
        if (meta.clusterId > 0) {
            byCluster[meta.clusterId].push_back(nodeId);
        }
    }
    for (const auto& [clusterId, members] : byCluster) {
        if (members.size() >= 2) {
            collapseGroup(
                QStringLiteral("cluster:%1").arg(clusterId),
                QStringLiteral("架构集群 #%1").arg(clusterId),
                members
            );
        }
    }
}

void MindMapView::expandAllGroups() {
    std::vector<QString> keys;
    keys.reserve(collapsedGroups_.size());
    for (const auto& [_, rec] : collapsedGroups_) {
        keys.push_back(rec.groupKey);
    }
    for (const QString& key : keys) {
        expandGroup(key);
    }
}

void MindMapView::renderGraph(
    const std::vector<core::CanvasNode>& nodes,
    const std::vector<core::Symbol>& symbols,
    const std::vector<core::SymbolEdge>& edges,
    const std::vector<core::NoteAnchor>& anchors,
    const std::vector<core::CanvasLink>& canvasLinks,
    const std::vector<core::SourceFile>& files
) {
    // Clear lookup maps and overlay pointers before clearing the scene so no dangling pointers remain
    itemByNodeId_.clear();
    nodeMetaById_.clear();
    edgeBindings_.clear();
    collapsedGroups_.clear();
    collapsedGroupKeyByNodeId_.clear();
    highlightedFocusNodeId_ = 0;
    docScopeFrame_ = nullptr;
    docScopeLabel_ = nullptr;
    activeDocNodeIds_.clear();
    activeDocTitle_.clear();
    activeDocHasDrift_ = false;
    findMatches_.clear();
    findMatchIndex_ = -1;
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

    std::unordered_map<int64_t, std::string> fileRelById;
    for (const auto& f : files) {
        fileRelById[f.id] = f.relPath;
    }

    std::unordered_map<int64_t, MindNodeItem*> itemBySymbolId;
    for (const auto& node : nodes) {
        const core::Symbol* sym = (node.targetSymbolId && symbolById.contains(*node.targetSymbolId))
            ? symbolById[*node.targetSymbolId]
            : nullptr;
        const bool drifted = node.targetSymbolId && driftedSymbols.contains(*node.targetSymbolId);
        const bool godNode = sym != nullptr && (sym->inDegree + sym->outDegree) >= 5;

        auto* item = new MindNodeItem(node, drifted, godNode, palette_);
        item->setSemanticTier(currentTier_);
        scene_->addItem(item);
        itemByNodeId_[node.id] = item;
        if (node.targetSymbolId) {
            itemBySymbolId[*node.targetSymbolId] = item;
        }

        NodeSearchMeta meta;
        meta.titleLower = QString::fromStdString(node.title).toLower();
        meta.noteLower = QString::fromStdString(node.stickyNote).toLower();
        meta.isDrifted = drifted;
        meta.isGodNode = godNode;
        if (sym) {
            meta.qnameLower = QString::fromStdString(sym->qualifiedName).toLower();
            meta.fileId = sym->fileId;
            meta.clusterId = sym->clusterId;
        } else if (node.targetFileId) {
            meta.fileId = *node.targetFileId;
        }
        if (meta.fileId > 0 && fileRelById.contains(meta.fileId)) {
            const std::string& rel = fileRelById[meta.fileId];
            meta.fileLower = QString::fromStdString(rel).toLower();
            meta.fileLabel = QString::fromStdString(std::filesystem::path(rel).filename().string());
        }
        nodeMetaById_[node.id] = std::move(meta);

        connect(item, &MindNodeItem::nodeSelected, this, &MindMapView::nodeSelected);
        connect(item, &MindNodeItem::nodePositionPreviewChanged, this, &MindMapView::updateEdgesForNode);
        connect(item, &MindNodeItem::nodePositionCommitted, this, &MindMapView::nodePositionCommitted);
    }

    for (const auto& edge : edges) {
        auto srcIt = itemBySymbolId.find(edge.srcSymbolId);
        auto dstIt = itemBySymbolId.find(edge.dstSymbolId);
        if (srcIt == itemBySymbolId.end() || dstIt == itemBySymbolId.end()) continue;

        const bool isInherits = (edge.edgeKind == "INHERITS");
        const bool isTemporal = (edge.edgeKind == "TEMPORAL_COUPLE");
        const bool dashed = !isInherits && ((edge.confidence != "EXTRACTED" && edge.confidence != "LSP_CLANGD") || isTemporal);
        const QColor color = isTemporal
            ? palette_.edgeTemporal
            : (isInherits ? palette_.edgeInherits : (dashed ? palette_.edgeInferred : palette_.edgeStatic));

        auto* edgeItem = new BundledEdgeItem(
            QPointF{}, QPointF{}, QString::fromStdString(edge.label), dashed, color, palette_
        );
        scene_->addItem(edgeItem);
        EdgeBinding binding{edgeItem, srcIt->second, dstIt->second, edge.edgeKind};
        syncEdgeEndpoints(binding);
        edgeBindings_.push_back(binding);
    }

    for (const auto& link : canvasLinks) {
        auto srcIt = itemByNodeId_.find(link.srcNodeId);
        auto dstIt = itemByNodeId_.find(link.dstNodeId);
        if (srcIt == itemByNodeId_.end() || dstIt == itemByNodeId_.end()) continue;

        const QColor color = link.colorHex.empty()
            ? palette_.edgeInferred
            : QColor(QString::fromStdString(link.colorHex));
        auto* edgeItem = new BundledEdgeItem(
            QPointF{}, QPointF{}, QString::fromStdString(link.label), link.isDashed, color, palette_
        );
        scene_->addItem(edgeItem);
        EdgeBinding binding{edgeItem, srcIt->second, dstIt->second, "MANUAL"};
        syncEdgeEndpoints(binding);
        edgeBindings_.push_back(binding);
    }

    if (findOverlay_ && findOverlay_->isVisible() && findInput_) {
        runCanvasSearch(findInput_->text());
    }
}

ImpactSummary MindMapView::highlightImpactChain(int64_t canvasNodeId, int maxHops) {
    clearDocScope();
    ensureNodeVisible(canvasNodeId);
    ImpactSummary summary;
    if (!itemByNodeId_.contains(canvasNodeId)) {
        clearImpactHighlight();
        return summary;
    }

    highlightedFocusNodeId_ = canvasNodeId;

    std::unordered_map<int64_t, std::vector<int64_t>> outStruct;
    std::unordered_map<int64_t, std::vector<int64_t>> inStruct;
    std::unordered_set<int64_t> temporalNeighbors;

    for (const auto& b : edgeBindings_) {
        if (!b.src || !b.dst) continue;
        const int64_t u = b.src->canvasNodeId();
        const int64_t v = b.dst->canvasNodeId();
        if (b.edgeKind == "TEMPORAL_COUPLE") {
            if (u == canvasNodeId && v != canvasNodeId) temporalNeighbors.insert(v);
            if (v == canvasNodeId && u != canvasNodeId) temporalNeighbors.insert(u);
        } else {
            outStruct[u].push_back(v);
            inStruct[v].push_back(u);
        }
    }

    std::unordered_set<int64_t> upstreamNodes;
    {
        std::queue<std::pair<int64_t, int>> q;
        q.push({canvasNodeId, 0});
        while (!q.empty()) {
            const auto [cur, depth] = q.front();
            q.pop();
            if (depth >= maxHops) continue;
            if (auto it = inStruct.find(cur); it != inStruct.end()) {
                for (int64_t prev : it->second) {
                    if (prev != canvasNodeId && upstreamNodes.insert(prev).second) {
                        q.push({prev, depth + 1});
                    }
                }
            }
        }
    }

    std::unordered_set<int64_t> downstreamNodes;
    {
        std::queue<std::pair<int64_t, int>> q;
        q.push({canvasNodeId, 0});
        while (!q.empty()) {
            const auto [cur, depth] = q.front();
            q.pop();
            if (depth >= maxHops) continue;
            if (auto it = outStruct.find(cur); it != outStruct.end()) {
                for (int64_t next : it->second) {
                    if (next != canvasNodeId && downstreamNodes.insert(next).second) {
                        q.push({next, depth + 1});
                    }
                }
            }
        }
    }

    summary.upstreamCount = static_cast<int>(upstreamNodes.size());
    summary.downstreamCount = static_cast<int>(downstreamNodes.size());
    summary.temporalCount = static_cast<int>(temporalNeighbors.size());

    for (auto& [nodeId, item] : itemByNodeId_) {
        if (nodeId == canvasNodeId) {
            item->setHighlightRole(HighlightRole::Selected);
        } else if (temporalNeighbors.contains(nodeId) &&
                   !upstreamNodes.contains(nodeId) &&
                   !downstreamNodes.contains(nodeId)) {
            item->setHighlightRole(HighlightRole::Temporal);
        } else if (upstreamNodes.contains(nodeId)) {
            item->setHighlightRole(HighlightRole::Upstream);
        } else if (downstreamNodes.contains(nodeId)) {
            item->setHighlightRole(HighlightRole::Downstream);
        } else {
            item->setHighlightRole(HighlightRole::Dimmed);
        }
    }

    for (const auto& b : edgeBindings_) {
        if (!b.edge || !b.src || !b.dst) continue;
        const int64_t u = b.src->canvasNodeId();
        const int64_t v = b.dst->canvasNodeId();

        bool edgeActive = false;
        if (b.edgeKind == "TEMPORAL_COUPLE") {
            edgeActive = (u == canvasNodeId || v == canvasNodeId);
        } else {
            const bool inUpPath = (u == canvasNodeId || upstreamNodes.contains(u)) &&
                                  (v == canvasNodeId || upstreamNodes.contains(v)) &&
                                  (u != canvasNodeId);
            const bool inDownPath = (u == canvasNodeId || downstreamNodes.contains(u)) &&
                                    (v == canvasNodeId || downstreamNodes.contains(v)) &&
                                    (v != canvasNodeId);
            edgeActive = inUpPath || inDownPath;
        }
        b.edge->setHighlightState(edgeActive, !edgeActive);
    }

    return summary;
}

void MindMapView::clearDocScope() {
    if (docScopeFrame_) {
        scene_->removeItem(docScopeFrame_);
        delete docScopeFrame_;
        docScopeFrame_ = nullptr;
    }
    if (docScopeLabel_) {
        scene_->removeItem(docScopeLabel_);
        delete docScopeLabel_;
        docScopeLabel_ = nullptr;
    }
    activeDocNodeIds_.clear();
    activeDocTitle_.clear();
    activeDocHasDrift_ = false;
}

void MindMapView::rebuildDocScopeGeometry() {
    if (!docScopeFrame_ || !docScopeLabel_ || activeDocNodeIds_.empty()) return;

    QRectF unionRect;
    bool hasRect = false;
    for (int64_t nodeId : activeDocNodeIds_) {
        auto it = itemByNodeId_.find(nodeId);
        if (it == itemByNodeId_.end() || !it->second || !it->second->isVisible()) continue;
        const QRectF r = it->second->sceneBoundingRect();
        if (!hasRect) {
            unionRect = r;
            hasRect = true;
        } else {
            unionRect = unionRect.united(r);
        }
    }
    if (!hasRect) return;

    const QRectF scopeRect = unionRect.adjusted(-34.0, -48.0, 34.0, 34.0);
    QPainterPath path;
    path.addRoundedRect(scopeRect, 16.0, 16.0);
    docScopeFrame_->setPath(path);
    docScopeLabel_->setPos(scopeRect.left() + 14.0, scopeRect.top() + 10.0);
}

void MindMapView::styleDocScopeItems() {
    if (!docScopeFrame_ || !docScopeLabel_) return;

    const QColor borderColor = activeDocHasDrift_ ? palette_.driftBorder : palette_.accentPrimary;
    QColor fillColor = borderColor;
    fillColor.setAlpha(palette_.isDark ? 30 : 20);

    QPen pen(borderColor, 2.0, Qt::DashLine, Qt::RoundCap, Qt::RoundJoin);
    pen.setDashPattern({6.0, 4.0});
    docScopeFrame_->setPen(pen);
    docScopeFrame_->setBrush(fillColor);
    docScopeLabel_->setBrush(borderColor);
}

void MindMapView::highlightDocScope(
    const QString& docTitle,
    const std::vector<int64_t>& scopedCanvasNodeIds,
    const std::vector<int64_t>& driftedCanvasNodeIds
) {
    clearDocScope();
    highlightedFocusNodeId_ = 0;

    std::unordered_set<int64_t> scopedSet;
    for (int64_t id : scopedCanvasNodeIds) {
        if (itemByNodeId_.contains(id)) {
            ensureNodeVisible(id);
            scopedSet.insert(id);
        }
    }

    if (scopedSet.empty()) {
        clearImpactHighlight();
        return;
    }

    activeDocNodeIds_.assign(scopedSet.begin(), scopedSet.end());
    activeDocTitle_ = docTitle;
    activeDocHasDrift_ = !driftedCanvasNodeIds.empty();

    for (auto& [nodeId, item] : itemByNodeId_) {
        if (scopedSet.contains(nodeId)) {
            item->setHighlightRole(HighlightRole::Selected);
        } else {
            item->setHighlightRole(HighlightRole::Dimmed);
        }
    }

    for (const auto& b : edgeBindings_) {
        if (!b.edge || !b.src || !b.dst) continue;
        const bool srcIn = scopedSet.contains(b.src->canvasNodeId());
        const bool dstIn = scopedSet.contains(b.dst->canvasNodeId());
        if (srcIn && dstIn) {
            b.edge->setHighlightState(true, false);
        } else if (srcIn || dstIn) {
            b.edge->setHighlightState(false, false);
        } else {
            b.edge->setHighlightState(false, true);
        }
    }

    docScopeFrame_ = new QGraphicsPathItem();
    docScopeFrame_->setZValue(-1.5);
    scene_->addItem(docScopeFrame_);

    const QString labelText = QStringLiteral("文档范围 · %1 (%2 节点)%3")
        .arg(docTitle)
        .arg(scopedSet.size())
        .arg(activeDocHasDrift_ ? QStringLiteral(" · 含漂移") : QString{});

    docScopeLabel_ = new QGraphicsSimpleTextItem(labelText);
    QFont labelFont;
    labelFont.setPointSizeF(9.5);
    labelFont.setBold(true);
    docScopeLabel_->setFont(labelFont);
    docScopeLabel_->setZValue(-1.4);
    scene_->addItem(docScopeLabel_);

    styleDocScopeItems();
    rebuildDocScopeGeometry();

    const QRectF fitBounds = docScopeFrame_->boundingRect().adjusted(-90.0, -90.0, 90.0, 90.0);
    if (fitBounds.isValid() && !fitBounds.isEmpty()) {
        fitInView(fitBounds, Qt::KeepAspectRatio);
        if (transform().m11() > 1.05) {
            const qreal clamp = 1.05 / transform().m11();
            scale(clamp, clamp);
        }
        updateSemanticTierFromScale(transform().m11());
    }
}

void MindMapView::clearImpactHighlight() {
    highlightedFocusNodeId_ = 0;
    clearDocScope();
    for (auto& [_, item] : itemByNodeId_) {
        item->setHighlightRole(HighlightRole::Normal);
    }
    for (const auto& b : edgeBindings_) {
        if (b.edge) {
            b.edge->setHighlightState(false, false);
        }
    }
}

void MindMapView::focusNode(int64_t canvasNodeId) {
    ensureNodeVisible(canvasNodeId);
    auto it = itemByNodeId_.find(canvasNodeId);
    if (it == itemByNodeId_.end() || !it->second) return;
    scene_->clearSelection();
    it->second->setSelected(true);
    centerOn(it->second);
}

void MindMapView::fitGraphInView() {
    if (itemByNodeId_.empty()) return;
    const QRectF bounds = scene_->itemsBoundingRect().adjusted(-64.0, -64.0, 64.0, 64.0);
    if (!bounds.isValid() || bounds.isEmpty()) return;
    fitInView(bounds, Qt::KeepAspectRatio);
    if (transform().m11() > 1.1) {
        const qreal clamp = 1.1 / transform().m11();
        scale(clamp, clamp);
    }
    updateSemanticTierFromScale(transform().m11());
}

void MindMapView::applyLayoutPositions(const std::unordered_map<int64_t, engine::LayoutPoint>& positions) {
    expandAllGroups();
    for (const auto& [nodeId, pt] : positions) {
        auto it = itemByNodeId_.find(nodeId);
        if (it != itemByNodeId_.end() && it->second) {
            it->second->setPos(pt.x, pt.y);
        }
    }
    syncAllEdges();
    fitGraphInView();
}

void MindMapView::applyTheme(const ThemePalette& palette) {
    palette_ = palette;
    setBackgroundBrush(palette_.canvasBg);
    for (auto& [_, item] : itemByNodeId_) {
        item->applyTheme(palette_);
    }
    for (auto& [_, rec] : collapsedGroups_) {
        if (rec.item) {
            rec.item->applyTheme(palette_);
        }
    }
    for (const auto& binding : edgeBindings_) {
        if (binding.edge) {
            binding.edge->applyTheme(palette_);
        }
    }
    if (radialMenu_) {
        radialMenu_->applyTheme(palette_);
    }
    styleDocScopeItems();
    styleFindOverlay();
    viewport()->update();
}

void MindMapView::drawBackground(QPainter* painter, const QRectF& rect) {
    painter->fillRect(rect, palette_.canvasBg);

    const qreal scaleVal = transform().m11();
    if (scaleVal < 0.35) return;

    constexpr int gridStep = 24;
    const qreal left = std::floor(rect.left() / gridStep) * gridStep;
    const qreal top = std::floor(rect.top() / gridStep) * gridStep;

    QVarLengthArray<QPointF, 512> points;
    for (qreal x = left; x < rect.right(); x += gridStep) {
        for (qreal y = top; y < rect.bottom(); y += gridStep) {
            points.append(QPointF(x, y));
        }
    }

    painter->setPen(QPen(palette_.canvasDot, 1.4, Qt::SolidLine, Qt::RoundCap));
    painter->drawPoints(points.data(), points.size());
}

void MindMapView::setSemanticTier(core::SemanticZoomTier tier) {
    currentTier_ = tier;
    for (auto& [_, item] : itemByNodeId_) {
        item->setSemanticTier(tier);
    }
    syncAllEdges();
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

bool MindMapView::eventFilter(QObject* watched, QEvent* event) {
    if (watched == findInput_ && event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Escape) {
            closeCanvasSearch();
            return true;
        }
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            stepCanvasSearch((ke->modifiers() & Qt::ShiftModifier) ? -1 : 1);
            return true;
        }
    }
    return QGraphicsView::eventFilter(watched, event);
}

void MindMapView::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    QGraphicsItem* clicked = itemAt(event->pos());

    if (auto* groupItem = dynamic_cast<CollapsedGroupItem*>(clicked)) {
        const QString key = groupItem->groupKey();
        menu.addAction(QStringLiteral("展开此折叠组"), this, [this, key]() {
            expandGroup(key);
        });
        menu.addSeparator();
    } else if (auto* nodeItem = dynamic_cast<MindNodeItem*>(clicked)) {
        const int64_t nodeId = nodeItem->canvasNodeId();
        if (auto mIt = nodeMetaById_.find(nodeId); mIt != nodeMetaById_.end()) {
            const auto& meta = mIt->second;
            if (meta.fileId > 0) {
                std::vector<int64_t> sameFile;
                for (const auto& [id, m] : nodeMetaById_) {
                    if (m.fileId == meta.fileId) sameFile.push_back(id);
                }
                if (sameFile.size() >= 2) {
                    const QString lbl = meta.fileLabel.isEmpty()
                        ? QStringLiteral("文件 #%1").arg(meta.fileId)
                        : meta.fileLabel;
                    menu.addAction(
                        QStringLiteral("折叠同文件节点 (%1 · %2 个)").arg(lbl).arg(sameFile.size()),
                        this,
                        [this, fid = meta.fileId, lbl, sameFile]() {
                            collapseGroup(QStringLiteral("file:%1").arg(fid), lbl, sameFile);
                        }
                    );
                }
            }
            if (meta.clusterId > 0) {
                std::vector<int64_t> sameCluster;
                for (const auto& [id, m] : nodeMetaById_) {
                    if (m.clusterId == meta.clusterId) sameCluster.push_back(id);
                }
                if (sameCluster.size() >= 2) {
                    menu.addAction(
                        QStringLiteral("折叠同集群节点 (集群 #%1 · %2 个)").arg(meta.clusterId).arg(sameCluster.size()),
                        this,
                        [this, cid = meta.clusterId, sameCluster]() {
                            collapseGroup(
                                QStringLiteral("cluster:%1").arg(cid),
                                QStringLiteral("架构集群 #%1").arg(cid),
                                sameCluster
                            );
                        }
                    );
                }
            }
            menu.addSeparator();
        }
    }

    menu.addAction(QStringLiteral("按文件全部折叠"), this, &MindMapView::collapseAllByFile);
    menu.addAction(QStringLiteral("按架构集群全部折叠"), this, &MindMapView::collapseAllByCluster);
    if (!collapsedGroups_.empty()) {
        menu.addAction(
            QStringLiteral("全部展开 (%1 组)").arg(collapsedGroups_.size()),
            this,
            &MindMapView::expandAllGroups
        );
    }
    menu.addSeparator();
    menu.addAction(QStringLiteral("画布内查找节点 (Ctrl+F)"), this, &MindMapView::openCanvasSearch);
    menu.addAction(QStringLiteral("自适应全图视角"), this, &MindMapView::fitGraphInView);

    menu.exec(event->globalPos());
}

void MindMapView::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && !itemAt(event->pos()) &&
        (highlightedFocusNodeId_ != 0 || docScopeFrame_ != nullptr)) {
        clearImpactHighlight();
    }
    QGraphicsView::mousePressEvent(event);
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
    if ((event->modifiers() & Qt::ControlModifier) && event->key() == Qt::Key_F) {
        openCanvasSearch();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        if (findOverlay_ && findOverlay_->isVisible()) {
            closeCanvasSearch();
            event->accept();
            return;
        }
        if (highlightedFocusNodeId_ != 0 || docScopeFrame_ != nullptr) {
            clearImpactHighlight();
            event->accept();
            return;
        }
    }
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

void MindMapView::resizeEvent(QResizeEvent* event) {
    QGraphicsView::resizeEvent(event);
    positionFindOverlay();
}

} // namespace codelabe::ui
