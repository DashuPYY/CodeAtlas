#pragma once

#include "core/Models.h"

#include <vector>

namespace codelabe::engine {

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
};

} // namespace codelabe::engine
