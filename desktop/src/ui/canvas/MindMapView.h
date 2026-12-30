#pragma once

#include "core/Models.h"
#include "engine/ClusterEngine.h"
#include "ui/canvas/MindNodeItem.h"
#include "ui/canvas/RadialMenu.h"

#include <QFrame>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QGraphicsView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QString>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace codelabe::ui {

class BundledEdgeItem;
class CollapsedGroupItem;

struct ImpactSummary {
    int upstreamCount{0};
    int downstreamCount{0};
    int temporalCount{0};
};

/**
 * QGraphicsView spatial canvas with BSP tree indexing (no deprecated macOS
 * OpenGL viewport), pinch & macOS trackpad native gesture support, semantic
 * zoom tiering, live-following edges, upstream/downstream impact-chain
 * highlighting, doc-scope enclosure framing, cluster/file node folding,
 * Ctrl+F floating in-canvas locator, auto-layout positioning, and 'A' key
 * radial menu.
 */
class MindMapView : public QGraphicsView {
    Q_OBJECT
public:
    explicit MindMapView(QWidget* parent = nullptr);

    void renderGraph(
        const std::vector<core::CanvasNode>& nodes,
        const std::vector<core::Symbol>& symbols,
        const std::vector<core::SymbolEdge>& edges,
        const std::vector<core::NoteAnchor>& anchors,
        const std::vector<core::CanvasLink>& canvasLinks = {},
        const std::vector<core::SourceFile>& files = {}
    );

    void setSemanticTier(core::SemanticZoomTier tier);
    core::SemanticZoomTier semanticTier() const noexcept { return currentTier_; }
    void applyTheme(const ThemePalette& palette);

    ImpactSummary highlightImpactChain(int64_t canvasNodeId, int maxHops = 2);
    void highlightDocScope(
        const QString& docTitle,
        const std::vector<int64_t>& scopedCanvasNodeIds,
        const std::vector<int64_t>& driftedCanvasNodeIds = {}
    );
    void clearDocScope();
    void clearImpactHighlight();
    void focusNode(int64_t canvasNodeId);
    void fitGraphInView();
    void applyLayoutPositions(const std::unordered_map<int64_t, engine::LayoutPoint>& positions);

    // Folding / Grouping
    void collapseAllByFile();
    void collapseAllByCluster();
    void expandAllGroups();
    int collapsedGroupCount() const noexcept { return static_cast<int>(collapsedGroups_.size()); }

    // Floating Ctrl+F search bar
    void openCanvasSearch();
    void closeCanvasSearch();

signals:
    void nodeSelected(int64_t canvasNodeId);
    void nodePositionCommitted(int64_t canvasNodeId, double x, double y);
    void semanticTierChanged(core::SemanticZoomTier tier);
    void radialActionRequested(const QString& actionId);
    void toggleInspectorRequested();

protected:
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void drawBackground(QPainter* painter, const QRectF& rect) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct EdgeBinding {
        BundledEdgeItem* edge{nullptr};
        MindNodeItem* src{nullptr};
        MindNodeItem* dst{nullptr};
        std::string edgeKind;
    };

    struct NodeSearchMeta {
        QString titleLower;
        QString qnameLower;
        QString fileLower;
        QString noteLower;
        QString fileLabel;
        int64_t fileId{0};
        int clusterId{0};
        bool isDrifted{false};
        bool isGodNode{false};
    };

    struct CollapsedGroupRecord {
        QString groupKey;
        QString title;
        CollapsedGroupItem* item{nullptr};
        std::vector<int64_t> memberNodeIds;
        QPointF anchorOrigin;
    };

    void setupFindOverlay();
    void positionFindOverlay();
    void styleFindOverlay();
    void runCanvasSearch(const QString& query);
    void stepCanvasSearch(int delta);

    void collapseGroup(const QString& groupKey, const QString& title, const std::vector<int64_t>& memberIds);
    void expandGroup(const QString& groupKey);
    void ensureNodeVisible(int64_t canvasNodeId);
    QGraphicsItem* visualEndpointForNode(int64_t canvasNodeId) const;

    void updateSemanticTierFromScale(qreal scaleFactor);
    void updateEdgesForNode(int64_t canvasNodeId);
    void updateEdgesForGroup(const QString& groupKey);
    void syncAllEdges();
    void syncEdgeEndpoints(const EdgeBinding& binding);
    void rebuildDocScopeGeometry();
    void styleDocScopeItems();

    QGraphicsScene* scene_{nullptr};
    RadialMenu* radialMenu_{nullptr};
    core::SemanticZoomTier currentTier_{core::SemanticZoomTier::Symbol};
    ThemePalette palette_{ThemePalette::light()};
    int64_t highlightedFocusNodeId_{0};

    // Doc-scope dashed enclosure overlay
    QGraphicsPathItem* docScopeFrame_{nullptr};
    QGraphicsSimpleTextItem* docScopeLabel_{nullptr};
    QString activeDocTitle_;
    bool activeDocHasDrift_{false};
    std::vector<int64_t> activeDocNodeIds_;

    // Floating Ctrl+F search overlay
    QFrame* findOverlay_{nullptr};
    QLineEdit* findInput_{nullptr};
    QLabel* findCountLabel_{nullptr};
    QPushButton* findPrevBtn_{nullptr};
    QPushButton* findNextBtn_{nullptr};
    QPushButton* findCloseBtn_{nullptr};
    std::vector<int64_t> findMatches_;
    int findMatchIndex_{-1};

    std::unordered_map<int64_t, MindNodeItem*> itemByNodeId_;
    std::unordered_map<int64_t, NodeSearchMeta> nodeMetaById_;
    std::vector<EdgeBinding> edgeBindings_;

    // Collapsed groups state
    std::unordered_map<std::string, CollapsedGroupRecord> collapsedGroups_;
    std::unordered_map<int64_t, std::string> collapsedGroupKeyByNodeId_;
};

} // namespace codelabe::ui
