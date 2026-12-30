#pragma once

#include "core/Models.h"

#include <unordered_map>
#include <vector>

namespace codelabe::engine {

struct LayoutPoint {
    double x{0.0};
    double y{0.0};
};

struct LayoutOptions {
    double nodeWidth{244.0};
    double nodeHeight{104.0};
    double horizontalGap{96.0};
    double verticalGap{48.0};
    double clusterGap{110.0};
    double maxRowWidth{1800.0};
};

class ClusterEngine {
public:
    /**
     * Runs fast modularity-driven community detection (Leiden-inspired local
     * moving) and computes in/out degree centrality to identify God Nodes.
     */
    std::vector<core::ClusterSummary> computeClustersAndGodNodes(
        std::vector<core::Symbol>& symbols,
        const std::vector<core::SymbolEdge>& edges,
        int godNodeThreshold = 5
    ) const;

    /**
     * Computes deterministic, non-overlapping cluster-layered coordinates for
     * spatial canvas nodes (topological column rank + barycenter crossing
     * reduction inside each cluster, packed onto tidy 2D bands).
     */
    std::unordered_map<int64_t, LayoutPoint> computeAutoLayout(
        const std::vector<core::CanvasNode>& nodes,
        const std::vector<core::Symbol>& symbols,
        const std::vector<core::SymbolEdge>& edges,
        const LayoutOptions& options = {}
    ) const;
};

} // namespace codelabe::engine
