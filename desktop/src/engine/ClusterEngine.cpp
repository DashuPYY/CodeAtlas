#include "engine/ClusterEngine.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <unordered_map>
#include <unordered_set>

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

std::unordered_map<int64_t, LayoutPoint> ClusterEngine::computeAutoLayout(
    const std::vector<core::CanvasNode>& nodes,
    const std::vector<core::Symbol>& symbols,
    const std::vector<core::SymbolEdge>& edges,
    const LayoutOptions& options
) const {
    std::unordered_map<int64_t, LayoutPoint> positions;
    if (nodes.empty()) return positions;

    std::unordered_map<int64_t, const core::Symbol*> symById;
    for (const auto& s : symbols) {
        symById[s.id] = &s;
    }

    std::unordered_map<int64_t, int64_t> nodeIdBySymbolId;
    std::map<int, std::vector<const core::CanvasNode*>> nodesByCluster;
    std::vector<const core::CanvasNode*> reviewNodes;

    for (const auto& n : nodes) {
        if (n.targetSymbolId.has_value()) {
            nodeIdBySymbolId[*n.targetSymbolId] = n.id;
            int cid = 0;
            if (auto it = symById.find(*n.targetSymbolId); it != symById.end()) {
                cid = it->second->clusterId;
            }
            nodesByCluster[cid].push_back(&n);
        } else {
            reviewNodes.push_back(&n);
        }
    }

    // Build structural directed adjacency (CALLS + INHERITS) between canvas node IDs
    std::unordered_map<int64_t, std::vector<int64_t>> outAdj;
    std::unordered_map<int64_t, std::vector<int64_t>> inAdj;
    for (const auto& e : edges) {
        if (e.edgeKind == "TEMPORAL_COUPLE") continue;
        auto sIt = nodeIdBySymbolId.find(e.srcSymbolId);
        auto dIt = nodeIdBySymbolId.find(e.dstSymbolId);
        if (sIt == nodeIdBySymbolId.end() || dIt == nodeIdBySymbolId.end()) continue;
        if (sIt->second == dIt->second) continue;
        outAdj[sIt->second].push_back(dIt->second);
        inAdj[dIt->second].push_back(sIt->second);
    }

    auto degreeScore = [&](const core::CanvasNode* n) -> int {
        if (n->targetSymbolId.has_value()) {
            if (auto it = symById.find(*n->targetSymbolId); it != symById.end()) {
                return it->second->inDegree + it->second->outDegree;
            }
        }
        return 0;
    };

    struct ClusterBox {
        int clusterId{0};
        double width{0.0};
        double height{0.0};
        std::vector<std::pair<int64_t, LayoutPoint>> localCoords;
    };

    const double colStep = options.nodeWidth + options.horizontalGap;
    const double rowStep = options.nodeHeight + options.verticalGap;

    std::vector<ClusterBox> boxes;
    boxes.reserve(nodesByCluster.size() + (reviewNodes.empty() ? 0 : 1));

    for (auto& [cid, clusterNodes] : nodesByCluster) {
        std::unordered_set<int64_t> memberSet;
        std::unordered_map<int64_t, const core::CanvasNode*> nodeById;
        for (const auto* n : clusterNodes) {
            memberSet.insert(n->id);
            nodeById[n->id] = n;
        }

        // Compute intra-cluster in-degree and assign topological column rank
        std::unordered_map<int64_t, int> inDeg;
        std::unordered_map<int64_t, int> outDeg;
        for (const auto* n : clusterNodes) {
            inDeg[n->id] = 0;
            outDeg[n->id] = 0;
        }
        for (const auto* n : clusterNodes) {
            if (auto it = outAdj.find(n->id); it != outAdj.end()) {
                for (int64_t dst : it->second) {
                    if (memberSet.contains(dst)) {
                        inDeg[dst] += 1;
                        outDeg[n->id] += 1;
                    }
                }
            }
        }

        std::unordered_map<int64_t, int> rank;
        std::unordered_set<int64_t> visited;
        std::queue<int64_t> ready;

        auto pushRoots = [&]() {
            std::vector<const core::CanvasNode*> roots;
            for (const auto* n : clusterNodes) {
                if (!visited.contains(n->id) && inDeg[n->id] == 0) {
                    roots.push_back(n);
                }
            }
            std::sort(roots.begin(), roots.end(), [&](const core::CanvasNode* a, const core::CanvasNode* b) {
                const int da = degreeScore(a);
                const int db = degreeScore(b);
                if (da != db) return da > db;
                if (a->title != b->title) return a->title < b->title;
                return a->id < b->id;
            });
            for (const auto* r : roots) {
                visited.insert(r->id);
                rank[r->id] = 0;
                ready.push(r->id);
            }
        };

        pushRoots();
        while (visited.size() < clusterNodes.size()) {
            if (ready.empty()) {
                // Break cycles deterministically by picking unvisited node with smallest inDeg / largest outDeg
                const core::CanvasNode* seed = nullptr;
                for (const auto* n : clusterNodes) {
                    if (visited.contains(n->id)) continue;
                    if (!seed ||
                        inDeg[n->id] < inDeg[seed->id] ||
                        (inDeg[n->id] == inDeg[seed->id] && outDeg[n->id] > outDeg[seed->id]) ||
                        (inDeg[n->id] == inDeg[seed->id] && outDeg[n->id] == outDeg[seed->id] && n->id < seed->id)) {
                        seed = n;
                    }
                }
                if (!seed) break;
                visited.insert(seed->id);
                if (!rank.contains(seed->id)) rank[seed->id] = 0;
                ready.push(seed->id);
            }

            while (!ready.empty()) {
                const int64_t u = ready.front();
                ready.pop();
                if (auto it = outAdj.find(u); it != outAdj.end()) {
                    for (int64_t v : it->second) {
                        if (!memberSet.contains(v)) continue;
                        if (!visited.contains(v)) {
                            rank[v] = std::max(rank[v], rank[u] + 1);
                            inDeg[v] = std::max(0, inDeg[v] - 1);
                            if (inDeg[v] == 0) {
                                visited.insert(v);
                                ready.push(v);
                            }
                        }
                    }
                }
            }
        }

        // Group into columns; cap isolated cluster width cleanly if everything has rank 0
        int maxRank = 0;
        for (const auto& [_, r] : rank) {
            maxRank = std::max(maxRank, r);
        }

        std::vector<std::vector<const core::CanvasNode*>> columns(static_cast<std::size_t>(maxRank + 1));
        for (const auto* n : clusterNodes) {
            const int r = rank.contains(n->id) ? rank[n->id] : 0;
            columns[static_cast<std::size_t>(r)].push_back(n);
        }

        // If all nodes in a cluster are disconnected (single column with > 4 items), fold into a tidy sub-grid
        if (columns.size() == 1 && columns[0].size() > 4) {
            auto all = std::move(columns[0]);
            std::sort(all.begin(), all.end(), [&](const core::CanvasNode* a, const core::CanvasNode* b) {
                const int da = degreeScore(a);
                const int db = degreeScore(b);
                if (da != db) return da > db;
                if (a->title != b->title) return a->title < b->title;
                return a->id < b->id;
            });
            const std::size_t gridCols = std::max<std::size_t>(
                2, std::min<std::size_t>(4, static_cast<std::size_t>(std::ceil(std::sqrt(static_cast<double>(all.size())))))
            );
            columns.assign(gridCols, {});
            for (std::size_t i = 0; i < all.size(); ++i) {
                columns[i % gridCols].push_back(all[i]);
            }
        } else {
            // Barycenter ordering across layers to reduce edge crossings
            std::unordered_map<int64_t, double> rowOrder;
            for (std::size_t col = 0; col < columns.size(); ++col) {
                auto& colNodes = columns[col];
                if (col == 0) {
                    std::sort(colNodes.begin(), colNodes.end(), [&](const core::CanvasNode* a, const core::CanvasNode* b) {
                        const int da = degreeScore(a);
                        const int db = degreeScore(b);
                        if (da != db) return da > db;
                        if (a->title != b->title) return a->title < b->title;
                        return a->id < b->id;
                    });
                } else {
                    std::sort(colNodes.begin(), colNodes.end(), [&](const core::CanvasNode* a, const core::CanvasNode* b) {
                        auto barycenter = [&](const core::CanvasNode* n) -> double {
                            double sum = 0.0;
                            int count = 0;
                            if (auto it = inAdj.find(n->id); it != inAdj.end()) {
                                for (int64_t pred : it->second) {
                                    if (auto rIt = rowOrder.find(pred); rIt != rowOrder.end()) {
                                        sum += rIt->second;
                                        ++count;
                                    }
                                }
                            }
                            return count > 0 ? (sum / static_cast<double>(count)) : 1e6;
                        };
                        const double ba = barycenter(a);
                        const double bb = barycenter(b);
                        if (std::abs(ba - bb) > 1e-6) return ba < bb;
                        const int da = degreeScore(a);
                        const int db = degreeScore(b);
                        if (da != db) return da > db;
                        return a->title < b->title;
                    });
                }
                for (std::size_t row = 0; row < colNodes.size(); ++row) {
                    rowOrder[colNodes[row]->id] = static_cast<double>(row);
                }
            }
        }

        std::size_t maxRows = 0;
        for (const auto& colNodes : columns) {
            maxRows = std::max(maxRows, colNodes.size());
        }

        ClusterBox box;
        box.clusterId = cid;
        box.width = columns.empty() ? 0.0 : (static_cast<double>(columns.size() - 1) * colStep + options.nodeWidth);
        box.height = (maxRows == 0) ? 0.0 : (static_cast<double>(maxRows - 1) * rowStep + options.nodeHeight);

        for (std::size_t col = 0; col < columns.size(); ++col) {
            const auto& colNodes = columns[col];
            const double colHeight = colNodes.empty()
                ? 0.0
                : (static_cast<double>(colNodes.size() - 1) * rowStep + options.nodeHeight);
            const double yOffset = (box.height - colHeight) * 0.5;
            for (std::size_t row = 0; row < colNodes.size(); ++row) {
                box.localCoords.emplace_back(
                    colNodes[row]->id,
                    LayoutPoint{
                        static_cast<double>(col) * colStep,
                        yOffset + static_cast<double>(row) * rowStep
                    }
                );
            }
        }
        boxes.push_back(std::move(box));
    }

    // Sort larger, richer architecture clusters first for clean visual balance
    std::sort(boxes.begin(), boxes.end(), [](const ClusterBox& a, const ClusterBox& b) {
        if (a.localCoords.size() != b.localCoords.size()) {
            return a.localCoords.size() > b.localCoords.size();
        }
        return a.clusterId < b.clusterId;
    });

    // Pack cluster boxes into non-overlapping horizontal shelves
    double cursorX = 40.0;
    double cursorY = 40.0;
    double shelfHeight = 0.0;
    for (const auto& box : boxes) {
        if (cursorX > 40.0 && cursorX + box.width > options.maxRowWidth) {
            cursorX = 40.0;
            cursorY += shelfHeight + options.clusterGap;
            shelfHeight = 0.0;
        }
        for (const auto& [nodeId, localPt] : box.localCoords) {
            positions[nodeId] = LayoutPoint{cursorX + localPt.x, cursorY + localPt.y};
        }
        cursorX += box.width + options.clusterGap;
        shelfHeight = std::max(shelfHeight, box.height);
    }

    // Place non-symbol review cards / notes neatly along a dedicated bottom strip
    if (!reviewNodes.empty()) {
        std::sort(reviewNodes.begin(), reviewNodes.end(), [](const core::CanvasNode* a, const core::CanvasNode* b) {
            return a->id < b->id;
        });
        const double reviewY = (shelfHeight > 0.0) ? (cursorY + shelfHeight + options.clusterGap) : 40.0;
        double rx = 40.0;
        double ry = reviewY;
        for (const auto* n : reviewNodes) {
            if (rx > 40.0 && rx + options.nodeWidth > options.maxRowWidth) {
                rx = 40.0;
                ry += rowStep;
            }
            positions[n->id] = LayoutPoint{rx, ry};
            rx += colStep;
        }
    }

    return positions;
}

} // namespace codelabe::engine
