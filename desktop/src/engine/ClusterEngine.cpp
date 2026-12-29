#include "engine/ClusterEngine.h"

#include <algorithm>
#include <unordered_map>

namespace codelabe::engine {

std::vector<core::ClusterSummary> ClusterEngine::computeClustersAndGodNodes(
    std::vector<core::Symbol>& symbols,
    const std::vector<core::SymbolEdge>& edges,
    int godNodeThreshold
) const {
    std::unordered_map<int64_t, std::size_t> indexById;
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        indexById[symbols[i].id] = i;
        symbols[i].inDegree = 0;
        symbols[i].outDegree = 0;
        symbols[i].clusterId = static_cast<int>(i) + 1;
    }

    std::unordered_map<int64_t, std::vector<std::pair<int64_t, double>>> adjacency;
    for (const auto& e : edges) {
        auto srcIt = indexById.find(e.srcSymbolId);
        auto dstIt = indexById.find(e.dstSymbolId);
        if (srcIt == indexById.end() || dstIt == indexById.end()) continue;

        symbols[srcIt->second].outDegree += 1;
        symbols[dstIt->second].inDegree += 1;
        adjacency[e.srcSymbolId].emplace_back(e.dstSymbolId, e.weight);
        adjacency[e.dstSymbolId].emplace_back(e.srcSymbolId, e.weight);
    }

    // Fast local community refinement iterations
    for (int iter = 0; iter < 8; ++iter) {
        bool changed = false;
        for (auto& sym : symbols) {
            auto adjIt = adjacency.find(sym.id);
            if (adjIt == adjacency.end() || adjIt->second.empty()) continue;

            std::unordered_map<int, double> communityWeights;
            for (const auto& [neighborId, weight] : adjIt->second) {
                const int neighborCluster = symbols[indexById[neighborId]].clusterId;
                communityWeights[neighborCluster] += weight;
            }

            int bestCluster = sym.clusterId;
            double bestWeight = -1.0;
            for (const auto& [cid, totalW] : communityWeights) {
                if (totalW > bestWeight || (totalW == bestWeight && cid < bestCluster)) {
                    bestWeight = totalW;
                    bestCluster = cid;
                }
            }
            if (bestCluster != sym.clusterId) {
                sym.clusterId = bestCluster;
                changed = true;
            }
        }
        if (!changed) break;
    }

    // Normalize cluster IDs to 1..K and build ClusterSummary list
    std::unordered_map<int, int> compactId;
    int nextCluster = 1;
    std::unordered_map<int, core::ClusterSummary> grouped;

    for (auto& sym : symbols) {
        if (!compactId.contains(sym.clusterId)) {
            compactId[sym.clusterId] = nextCluster++;
        }
        sym.clusterId = compactId[sym.clusterId];

        auto& summary = grouped[sym.clusterId];
        summary.clusterId = sym.clusterId;
        if (summary.label.empty()) {
            const auto pos = sym.qualifiedName.find("::");
            summary.label = (pos != std::string::npos)
                ? sym.qualifiedName.substr(0, pos)
                : ("Cluster " + std::to_string(sym.clusterId));
        }
        summary.symbolIds.push_back(sym.id);
        if (sym.inDegree + sym.outDegree >= godNodeThreshold) {
            summary.godNodeIds.push_back(sym.id);
        }
    }

    std::vector<core::ClusterSummary> result;
    result.reserve(grouped.size());
    for (auto& [_, summary] : grouped) {
        result.push_back(std::move(summary));
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.clusterId < b.clusterId;
    });
    return result;
}

} // namespace codelabe::engine
