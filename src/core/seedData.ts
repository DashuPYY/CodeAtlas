import { computeBodyHash } from './graphEngine';
import type { WorkspaceState } from './models';

const TREE_SITTER_CPP = `#include "engine/TreeSitterParser.h"
#include <tree_sitter/api.h>

extern "C" const TSLanguage* tree_sitter_cpp();

namespace codelabe::engine {

ParseResult TreeSitterParser::parseFile(const std::filesystem::path& absPath,
                                        std::string_view source) {
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_cpp());

    TSTree* tree = ts_parser_parse_string(
        parser, nullptr, source.data(), static_cast<uint32_t>(source.size()));
    TSNode root = ts_tree_root_node(tree);

    ParseResult result;
    extractSymbolsRecursive(root, source, "", result.symbols);
    extractCallEdges(root, source, result.edges);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
    return result;
}

std::string TreeSitterParser::computeNormalizedBodyHash(std::string_view body) {
    // Strip comments and whitespace so line-number shifts never break anchors
    std::string cleaned = stripCommentsAndSpaces(body);
    return fnv1aHex(cleaned);
}

} // namespace codelabe::engine`;

const GIT_TRACKER_CPP = `#include "engine/GitTracker.h"
#include <git2.h>

namespace codelabe::engine {

DriftReport GitTracker::checkDrift(const Project& project,
                                   const std::vector<NoteAnchor>& anchors,
                                   const GraphDao& dao) {
    git_repository* repo = nullptr;
    git_repository_open(&repo, project.repoRootPath.c_str());

    std::string headOid = resolveHeadOid(repo);
    auto changedFiles = diffTreeToHead(repo, project.lastIndexedOid, headOid);

    DriftReport report{headOid, {}};
    for (const auto& anchor : anchors) {
        auto latestSymbol = dao.findSymbolByQname(project.id, anchor.anchoredQname);
        if (!latestSymbol) continue;

        // Compare semantic body_hash with ignore-whitespace policy
        if (latestSymbol->bodyHash != anchor.anchoredBodyHash) {
            report.driftedAnchors.push_back({
                anchor.id,
                latestSymbol->qualifiedName,
                "函数体新增 diffTreeToHead 增量过滤分支与 rename 检测"
            });
        }
    }

    git_repository_free(repo);
    return report;
}

} // namespace codelabe::engine`;

const CLUSTER_ENGINE_CPP = `#include "engine/ClusterEngine.h"
#include <algorithm>

namespace codelabe::engine {

std::vector<ClusterSummary> ClusterEngine::runLeiden(
    const std::vector<SymbolItem>& symbols,
    const std::vector<SymbolEdge>& edges) {
    auto partition = initializeSingletonPartition(symbols);
    for (int iter = 0; iter < 8; ++iter) {
        double gain = moveNodesFastLocal(partition, edges, 1.0);
        if (gain < 1e-4) break;
    }
    return summarizeAndRankGodNodes(partition, symbols, edges);
}

} // namespace codelabe::engine`;

const GRAPH_DAO_CPP = `#include "storage/GraphDao.h"
#include <SQLiteCpp/Transaction.h>

namespace codelabe::storage {

void GraphDao::upsertFileGraph(int64_t projectId,
                               const SourceFile& file,
                               const std::vector<SymbolItem>& symbols,
                               const std::vector<SymbolEdge>& edges) {
    SQLite::Transaction tx(db_.raw());
    int64_t fileId = upsertSourceFile(projectId, file);
    replaceSymbolsForFile(fileId, symbols);
    upsertSymbolEdges(projectId, edges);
    rebuildFtsIndexForFile(projectId, fileId, symbols);
    tx.commit();
}

} // namespace codelabe::storage`;

const VAULT_MANAGER_CPP = `#include "storage/VaultManager.h"
#include <regex>

namespace codelabe::storage {

std::vector<std::string> VaultManager::extractCodeAnchors(
    std::string_view markdownBody) const {
    static const std::regex kPattern(R"(code://([A-Za-z0-9_:.<>/-]+))");
    std::vector<std::string> anchors;
    for (auto it = std::cregex_iterator(markdownBody.begin(), markdownBody.end(), kPattern);
         it != std::cregex_iterator(); ++it) {
        anchors.emplace_back((*it)[1].str());
    }
    return anchors;
}

} // namespace codelabe::storage`;

const MCP_SERVER_CPP = `#include "mcp/McpServer.h"
#include "mcp/UndoCommands.h"

namespace codelabe::mcp {

RpcResponse McpServer::handleJsonRpc(const RpcRequest& req) {
    if (permission_ == Permission::Off) {
        return RpcResponse::forbidden("MCP server is disabled");
    }
    if (req.method == "upsert_review_card") {
        if (permission_ != Permission::ReadWrite) {
            return RpcResponse::forbidden("ReadOnly mode blocks canvas writes");
        }
        auto cmd = std::make_unique<UpsertReviewCardCommand>(canvas_, req.params);
        undoStack_->push(cmd.release());
        return RpcResponse::ok({{"undoable", true}});
    }
    return dispatchReadOnlyTool(req);
}

} // namespace codelabe::mcp`;

const MINDMAP_VIEW_CPP = `#include "ui/canvas/MindMapView.h"
#include <QPinchGesture>

namespace codelabe::ui {

void MindMapView::updateSemanticZoom(qreal scaleFactor) {
    ZoomTier nextTier = ZoomTier::Symbol;
    if (scaleFactor < 0.55) {
        nextTier = ZoomTier::Architecture;
    } else if (scaleFactor < 0.90) {
        nextTier = ZoomTier::Module;
    }
    if (nextTier != currentTier_) {
        currentTier_ = nextTier;
        emit semanticTierChanged(nextTier);
    }
}

} // namespace codelabe::ui`;

const EDGE_IPC_TS = `export interface InferenceFrameContract {
  streamId: string;
  frameIndex: number;
  tensorBytes: Uint8Array;
  deadlineMs: number;
}

export async function dispatchFrameToNative(
  contract: InferenceFrameContract
): Promise<{ latencyMs: number; boxes: number }> {
  const payload = serializeFlatBuffer(contract);
  return window.nativeBridge.invoke('edge.infer.frame', payload);
}`;

const EDGE_HANDLER_CPP = `namespace edgevision::runtime {

InferResponse InferenceHandler::onFrameContract(const FlatBufferView& payload) {
    auto tensor = zeroCopyDecode(payload);
    auto detections = onnxSession_->run(tensor);
    telemetry_.recordLatency(detections.elapsedMs);
    return serializeResponse(detections);
}

} // namespace edgevision::runtime`;

const GIT_TRACKER_OLD_BODY = `DriftReport GitTracker::checkDrift(const Project& project,
                                   const std::vector<NoteAnchor>& anchors,
                                   const GraphDao& dao) {
    std::string headOid = resolveHeadOid(repo);
    for (const auto& anchor : anchors) {
        auto latestSymbol = dao.findSymbolByQname(project.id, anchor.anchoredQname);
        if (latestSymbol && latestSymbol->bodyHash != anchor.anchoredBodyHash) {
            report.driftedAnchors.push_back({anchor.id, latestSymbol->qualifiedName});
        }
    }
    return report;
}`;

export function createInitialWorkspaceState(): WorkspaceState {
  const hashTreeSitter = computeBodyHash(TREE_SITTER_CPP);
  const hashGitTrackerCurrent = computeBodyHash(GIT_TRACKER_CPP);
  const hashGitTrackerOld = computeBodyHash(GIT_TRACKER_OLD_BODY);
  const hashCluster = computeBodyHash(CLUSTER_ENGINE_CPP);
  const hashGraphDao = computeBodyHash(GRAPH_DAO_CPP);
  const hashVault = computeBodyHash(VAULT_MANAGER_CPP);
  const hashMcp = computeBodyHash(MCP_SERVER_CPP);
  const hashMindMap = computeBodyHash(MINDMAP_VIEW_CPP);
  const hashEdgeTs = computeBodyHash(EDGE_IPC_TS);
  const hashEdgeCpp = computeBodyHash(EDGE_HANDLER_CPP);

  return {
    activeProjectId: 'proj-codelabe',
    mcpPermission: 'readonly',
    docRolePreset: 'personal_doc',
    docRoleOverrides: {},
    undoStack: [],
    projects: [
      {
        id: 'proj-codelabe',
        name: 'CodeLabe Core',
        repoRootPath: '~/workspace/CodeLabe',
        vaultSubdir: 'doc',
        stage: 'Phase 3 · 巡检与时间线',
        progress: 76,
        colorHex: '#2563EB',
        lastIndexedOid: '9f3c2a1',
        languageStack: 'C++20 / Qt 6 / SQLite FTS5',
        updatedAt: '2026-12-29 14:05',
      },
      {
        id: 'proj-edgevision',
        name: 'EdgeVision Runtime',
        repoRootPath: '~/workspace/EdgeVision',
        vaultSubdir: 'doc',
        stage: 'Phase 3 · 跨端契约桥接',
        progress: 82,
        colorHex: '#0F766E',
        lastIndexedOid: '4b8e11d',
        languageStack: 'TypeScript / C++20 IPC',
        updatedAt: '2026-12-28 21:30',
      },
    ],
    clusters: [
      {
        id: 1,
        projectId: 'proj-codelabe',
        name: 'AST 与 Git 分析引擎',
        summary: 'Tree-sitter 增量解析、libgit2 文档过期检测与 Leiden 子系统聚类',
        colorHex: '#2563EB',
        posX: 110,
        posY: 160,
      },
      {
        id: 2,
        projectId: 'proj-codelabe',
        name: '双层本地存储与知识库',
        summary: 'SQLite WAL + FTS5 索引层与纯本地 Markdown Vault 双向锚定',
        colorHex: '#0F766E',
        posX: 460,
        posY: 160,
      },
      {
        id: 3,
        projectId: 'proj-codelabe',
        name: '空间画布与本机 MCP 网关',
        summary: 'QGraphicsView 语义缩放、圆盘菜单与 127.0.0.1 三档权限回退栈',
        colorHex: '#4338CA',
        posX: 810,
        posY: 160,
      },
      {
        id: 11,
        projectId: 'proj-edgevision',
        name: '前端交互与 IPC 契约层',
        summary: 'TypeScript 帧采集与 FlatBuffer 协议封装',
        colorHex: '#0F766E',
        posX: 180,
        posY: 190,
      },
      {
        id: 12,
        projectId: 'proj-edgevision',
        name: 'C++ 原生推理引擎层',
        summary: '零拷贝解码与 ONNX Runtime 会话调度',
        colorHex: '#2563EB',
        posX: 600,
        posY: 190,
      },
    ],
    sourceFiles: [
      {
        id: 'file-ts-parser',
        projectId: 'proj-codelabe',
        relPath: 'src/engine/TreeSitterParser.cpp',
        language: 'cpp',
        fileSize: 12840,
        commitChurn: 29,
        lastModified: '2026-12-29 11:20',
        sourceCode: TREE_SITTER_CPP,
      },
      {
        id: 'file-git-tracker',
        projectId: 'proj-codelabe',
        relPath: 'src/engine/GitTracker.cpp',
        language: 'cpp',
        fileSize: 10420,
        commitChurn: 38,
        lastModified: '2026-12-29 13:48',
        sourceCode: GIT_TRACKER_CPP,
      },
      {
        id: 'file-cluster',
        projectId: 'proj-codelabe',
        relPath: 'src/engine/ClusterEngine.cpp',
        language: 'cpp',
        fileSize: 7310,
        commitChurn: 14,
        lastModified: '2026-12-27 17:10',
        sourceCode: CLUSTER_ENGINE_CPP,
      },
      {
        id: 'file-graph-dao',
        projectId: 'proj-codelabe',
        relPath: 'src/storage/GraphDao.cpp',
        language: 'cpp',
        fileSize: 15290,
        commitChurn: 34,
        lastModified: '2026-12-29 10:02',
        sourceCode: GRAPH_DAO_CPP,
      },
      {
        id: 'file-vault',
        projectId: 'proj-codelabe',
        relPath: 'src/storage/VaultManager.cpp',
        language: 'cpp',
        fileSize: 6490,
        commitChurn: 19,
        lastModified: '2026-12-28 19:40',
        sourceCode: VAULT_MANAGER_CPP,
      },
      {
        id: 'file-mcp',
        projectId: 'proj-codelabe',
        relPath: 'src/mcp/McpServer.cpp',
        language: 'cpp',
        fileSize: 9820,
        commitChurn: 22,
        lastModified: '2026-12-28 22:15',
        sourceCode: MCP_SERVER_CPP,
      },
      {
        id: 'file-mindmap',
        projectId: 'proj-codelabe',
        relPath: 'src/ui/canvas/MindMapView.cpp',
        language: 'cpp',
        fileSize: 11200,
        commitChurn: 27,
        lastModified: '2026-12-29 09:15',
        sourceCode: MINDMAP_VIEW_CPP,
      },
      {
        id: 'file-edge-ts',
        projectId: 'proj-edgevision',
        relPath: 'frontend/src/bridge/FrameDispatcher.ts',
        language: 'ts',
        fileSize: 4120,
        commitChurn: 24,
        lastModified: '2026-12-28 20:10',
        sourceCode: EDGE_IPC_TS,
      },
      {
        id: 'file-edge-cpp',
        projectId: 'proj-edgevision',
        relPath: 'native/src/InferenceHandler.cpp',
        language: 'cpp',
        fileSize: 8960,
        commitChurn: 31,
        lastModified: '2026-12-28 21:05',
        sourceCode: EDGE_HANDLER_CPP,
      },
    ],
    symbols: [
      {
        id: 'sym-ts-parse',
        projectId: 'proj-codelabe',
        fileId: 'file-ts-parser',
        qualifiedName: 'codelabe::engine::TreeSitterParser::parseFile',
        shortName: 'TreeSitterParser::parseFile',
        kind: 'method',
        signature: 'ParseResult parseFile(const path& absPath, string_view source)',
        startLine: 8,
        endLine: 24,
        bodyCode: TREE_SITTER_CPP,
        bodyHash: hashTreeSitter,
        clusterId: 1,
        inDegree: 2,
        outDegree: 4,
        members: ['extractSymbolsRecursive()', 'extractCallEdges()', 'computeNormalizedBodyHash()'],
      },
      {
        id: 'sym-git-drift',
        projectId: 'proj-codelabe',
        fileId: 'file-git-tracker',
        qualifiedName: 'codelabe::engine::GitTracker::checkDrift',
        shortName: 'GitTracker::checkDrift',
        kind: 'method',
        signature: 'DriftReport checkDrift(const Project&, const vector<NoteAnchor>&, const GraphDao&)',
        startLine: 6,
        endLine: 30,
        bodyCode: GIT_TRACKER_CPP,
        bodyHash: hashGitTrackerCurrent,
        clusterId: 1,
        inDegree: 3,
        outDegree: 3,
        members: ['resolveHeadOid()', 'diffTreeToHead()', 'compareBodyHash()'],
      },
      {
        id: 'sym-cluster-leiden',
        projectId: 'proj-codelabe',
        fileId: 'file-cluster',
        qualifiedName: 'codelabe::engine::ClusterEngine::runLeiden',
        shortName: 'ClusterEngine::runLeiden',
        kind: 'method',
        signature: 'vector<ClusterSummary> runLeiden(symbols, edges)',
        startLine: 6,
        endLine: 16,
        bodyCode: CLUSTER_ENGINE_CPP,
        bodyHash: hashCluster,
        clusterId: 1,
        inDegree: 1,
        outDegree: 2,
        members: ['initializeSingletonPartition()', 'moveNodesFastLocal()', 'summarizeAndRankGodNodes()'],
      },
      {
        id: 'sym-graph-dao',
        projectId: 'proj-codelabe',
        fileId: 'file-graph-dao',
        qualifiedName: 'codelabe::storage::GraphDao::upsertFileGraph',
        shortName: 'GraphDao::upsertFileGraph',
        kind: 'method',
        signature: 'void upsertFileGraph(int64_t projectId, const SourceFile&, symbols, edges)',
        startLine: 6,
        endLine: 17,
        bodyCode: GRAPH_DAO_CPP,
        bodyHash: hashGraphDao,
        clusterId: 2,
        inDegree: 4,
        outDegree: 3,
        members: ['upsertSourceFile()', 'replaceSymbolsForFile()', 'rebuildFtsIndexForFile()'],
      },
      {
        id: 'sym-vault-mgr',
        projectId: 'proj-codelabe',
        fileId: 'file-vault',
        qualifiedName: 'codelabe::storage::VaultManager::extractCodeAnchors',
        shortName: 'VaultManager::extractCodeAnchors',
        kind: 'method',
        signature: 'vector<string> extractCodeAnchors(string_view markdownBody)',
        startLine: 6,
        endLine: 16,
        bodyCode: VAULT_MANAGER_CPP,
        bodyHash: hashVault,
        clusterId: 2,
        inDegree: 2,
        outDegree: 2,
        members: ['scanMarkdownFiles()', 'extractCodeAnchors()', 'syncAnchorTable()'],
      },
      {
        id: 'sym-mcp-rpc',
        projectId: 'proj-codelabe',
        fileId: 'file-mcp',
        qualifiedName: 'codelabe::mcp::McpServer::handleJsonRpc',
        shortName: 'McpServer::handleJsonRpc',
        kind: 'method',
        signature: 'RpcResponse handleJsonRpc(const RpcRequest& req)',
        startLine: 6,
        endLine: 20,
        bodyCode: MCP_SERVER_CPP,
        bodyHash: hashMcp,
        clusterId: 3,
        inDegree: 2,
        outDegree: 3,
        members: ['checkPermissionGate()', 'pushUndoCommand()', 'dispatchReadOnlyTool()'],
      },
      {
        id: 'sym-mindmap-zoom',
        projectId: 'proj-codelabe',
        fileId: 'file-mindmap',
        qualifiedName: 'codelabe::ui::MindMapView::updateSemanticZoom',
        shortName: 'MindMapView::updateSemanticZoom',
        kind: 'method',
        signature: 'void updateSemanticZoom(qreal scaleFactor)',
        startLine: 6,
        endLine: 18,
        bodyCode: MINDMAP_VIEW_CPP,
        bodyHash: hashMindMap,
        clusterId: 3,
        inDegree: 2,
        outDegree: 2,
        members: ['handlePinchGesture()', 'updateSemanticZoom()', 'bundleBezierEdges()'],
      },
      {
        id: 'sym-edge-dispatch',
        projectId: 'proj-edgevision',
        fileId: 'file-edge-ts',
        qualifiedName: 'edgevision::frontend::dispatchFrameToNative',
        shortName: 'dispatchFrameToNative',
        kind: 'function',
        signature: 'async function dispatchFrameToNative(contract: InferenceFrameContract)',
        startLine: 8,
        endLine: 13,
        bodyCode: EDGE_IPC_TS,
        bodyHash: hashEdgeTs,
        clusterId: 11,
        inDegree: 2,
        outDegree: 2,
        members: ['serializeFlatBuffer()', 'nativeBridge.invoke()'],
      },
      {
        id: 'sym-edge-handler',
        projectId: 'proj-edgevision',
        fileId: 'file-edge-cpp',
        qualifiedName: 'edgevision::runtime::InferenceHandler::onFrameContract',
        shortName: 'InferenceHandler::onFrameContract',
        kind: 'method',
        signature: 'InferResponse onFrameContract(const FlatBufferView& payload)',
        startLine: 3,
        endLine: 8,
        bodyCode: EDGE_HANDLER_CPP,
        bodyHash: hashEdgeCpp,
        clusterId: 12,
        inDegree: 3,
        outDegree: 2,
        members: ['zeroCopyDecode()', 'onnxSession_->run()', 'telemetry_.recordLatency()'],
      },
    ],
    symbolEdges: [
      {
        id: 'edge-1',
        projectId: 'proj-codelabe',
        srcSymbolId: 'sym-ts-parse',
        dstSymbolId: 'sym-graph-dao',
        edgeKind: 'CALLS',
        confidence: 'EXTRACTED',
        label: '批量事务写入 AST',
        weight: 1.0,
      },
      {
        id: 'edge-2',
        projectId: 'proj-codelabe',
        srcSymbolId: 'sym-git-drift',
        dstSymbolId: 'sym-graph-dao',
        edgeKind: 'CALLS',
        confidence: 'EXTRACTED',
        label: '查询最新 body_hash',
        weight: 1.0,
      },
      {
        id: 'edge-3',
        projectId: 'proj-codelabe',
        srcSymbolId: 'sym-vault-mgr',
        dstSymbolId: 'sym-git-drift',
        edgeKind: 'DEPENDS_ON',
        confidence: 'INFERRED',
        label: '同步 code:// 锚点表',
        weight: 0.85,
      },
      {
        id: 'edge-4',
        projectId: 'proj-codelabe',
        srcSymbolId: 'sym-cluster-leiden',
        dstSymbolId: 'sym-mindmap-zoom',
        edgeKind: 'CALLS',
        confidence: 'EXTRACTED',
        label: '输出子系统聚类',
        weight: 1.0,
      },
      {
        id: 'edge-5',
        projectId: 'proj-codelabe',
        srcSymbolId: 'sym-mcp-rpc',
        dstSymbolId: 'sym-mindmap-zoom',
        edgeKind: 'CALLS',
        confidence: 'EXTRACTED',
        label: 'QUndoCommand 写画布',
        weight: 1.0,
      },
      {
        id: 'edge-6',
        projectId: 'proj-codelabe',
        srcSymbolId: 'sym-mcp-rpc',
        dstSymbolId: 'sym-graph-dao',
        edgeKind: 'CALLS',
        confidence: 'EXTRACTED',
        label: '查询影响面子图',
        weight: 1.0,
      },
      {
        id: 'edge-7',
        projectId: 'proj-codelabe',
        srcSymbolId: 'sym-ts-parse',
        dstSymbolId: 'sym-git-drift',
        edgeKind: 'TEMPORAL_COUPLE',
        confidence: 'INFERRED',
        label: '84% 同步提交耦合',
        weight: 0.84,
      },
      {
        id: 'edge-8',
        projectId: 'proj-codelabe',
        srcSymbolId: 'sym-graph-dao',
        dstSymbolId: 'sym-vault-mgr',
        edgeKind: 'TEMPORAL_COUPLE',
        confidence: 'INFERRED',
        label: '76% 同步提交耦合',
        weight: 0.76,
      },
      {
        id: 'edge-9',
        projectId: 'proj-edgevision',
        srcSymbolId: 'sym-edge-dispatch',
        dstSymbolId: 'sym-edge-handler',
        edgeKind: 'CONTRACT_BRIDGE',
        confidence: 'EXTRACTED',
        label: 'IPC: edge.infer.frame',
        weight: 1.0,
      },
    ],
    canvasNodes: [
      {
        id: 'node-ts-parse',
        projectId: 'proj-codelabe',
        boardName: 'main',
        nodeType: 'symbol',
        title: 'TreeSitterParser::parseFile',
        subtitle: 'src/engine/TreeSitterParser.cpp',
        targetFileId: 'file-ts-parser',
        targetSymbolId: 'sym-ts-parse',
        clusterId: 1,
        posX: 56,
        posY: 40,
        isPinned: true,
        isCollapsed: false,
        topicGroup: 'AST 增量建图链路',
      },
      {
        id: 'node-git-drift',
        projectId: 'proj-codelabe',
        boardName: 'main',
        nodeType: 'symbol',
        title: 'GitTracker::checkDrift',
        subtitle: 'src/engine/GitTracker.cpp',
        targetFileId: 'file-git-tracker',
        targetSymbolId: 'sym-git-drift',
        noteId: 'note-drift-design',
        clusterId: 1,
        posX: 56,
        posY: 278,
        isPinned: true,
        isCollapsed: false,
        topicGroup: 'Git 文档防过期检测',
      },
      {
        id: 'node-cluster',
        projectId: 'proj-codelabe',
        boardName: 'main',
        nodeType: 'symbol',
        title: 'ClusterEngine::runLeiden',
        subtitle: 'src/engine/ClusterEngine.cpp',
        targetFileId: 'file-cluster',
        targetSymbolId: 'sym-cluster-leiden',
        clusterId: 1,
        posX: 56,
        posY: 518,
        isPinned: false,
        isCollapsed: true,
        topicGroup: 'AST 增量建图链路',
      },
      {
        id: 'node-graph-dao',
        projectId: 'proj-codelabe',
        boardName: 'main',
        nodeType: 'symbol',
        title: 'GraphDao::upsertFileGraph',
        subtitle: 'src/storage/GraphDao.cpp',
        targetFileId: 'file-graph-dao',
        targetSymbolId: 'sym-graph-dao',
        noteId: 'note-sqlite-wal',
        clusterId: 2,
        posX: 388,
        posY: 96,
        isPinned: true,
        isCollapsed: false,
        topicGroup: 'AST 增量建图链路',
      },
      {
        id: 'node-vault',
        projectId: 'proj-codelabe',
        boardName: 'main',
        nodeType: 'symbol',
        title: 'VaultManager::extractCodeAnchors',
        subtitle: 'src/storage/VaultManager.cpp',
        targetFileId: 'file-vault',
        targetSymbolId: 'sym-vault-mgr',
        noteId: 'note-drift-design',
        clusterId: 2,
        posX: 388,
        posY: 316,
        isPinned: false,
        isCollapsed: false,
        topicGroup: 'Git 文档防过期检测',
      },
      {
        id: 'node-mcp',
        projectId: 'proj-codelabe',
        boardName: 'main',
        nodeType: 'symbol',
        title: 'McpServer::handleJsonRpc',
        subtitle: 'src/mcp/McpServer.cpp',
        targetFileId: 'file-mcp',
        targetSymbolId: 'sym-mcp-rpc',
        noteId: 'note-mcp-undo',
        clusterId: 3,
        posX: 720,
        posY: 96,
        isPinned: true,
        isCollapsed: false,
        topicGroup: '本机 MCP 写操作回退',
      },
      {
        id: 'node-mindmap',
        projectId: 'proj-codelabe',
        boardName: 'main',
        nodeType: 'symbol',
        title: 'MindMapView::updateSemanticZoom',
        subtitle: 'src/ui/canvas/MindMapView.cpp',
        targetFileId: 'file-mindmap',
        targetSymbolId: 'sym-mindmap-zoom',
        clusterId: 3,
        posX: 720,
        posY: 316,
        isPinned: false,
        isCollapsed: false,
        topicGroup: '本机 MCP 写操作回退',
      },
      {
        id: 'node-edge-ts',
        projectId: 'proj-edgevision',
        boardName: 'main',
        nodeType: 'symbol',
        title: 'dispatchFrameToNative',
        subtitle: 'frontend/src/bridge/FrameDispatcher.ts',
        targetFileId: 'file-edge-ts',
        targetSymbolId: 'sym-edge-dispatch',
        noteId: 'note-edge-ipc',
        clusterId: 11,
        posX: 120,
        posY: 180,
        isPinned: true,
        isCollapsed: false,
        topicGroup: '跨端契约桥接',
      },
      {
        id: 'node-edge-cpp',
        projectId: 'proj-edgevision',
        boardName: 'main',
        nodeType: 'symbol',
        title: 'InferenceHandler::onFrameContract',
        subtitle: 'native/src/InferenceHandler.cpp',
        targetFileId: 'file-edge-cpp',
        targetSymbolId: 'sym-edge-handler',
        noteId: 'note-edge-ipc',
        clusterId: 12,
        posX: 520,
        posY: 180,
        isPinned: true,
        isCollapsed: false,
        topicGroup: '跨端契约桥接',
      },
    ],
    canvasLinks: [
      {
        id: 'clink-1',
        projectId: 'proj-codelabe',
        boardName: 'main',
        srcNodeId: 'node-vault',
        dstNodeId: 'node-mcp',
        label: '提供笔记上下文',
        colorHex: '#64748B',
        isDashed: true,
      },
    ],
    notes: [
      {
        id: 'note-drift-design',
        projectId: 'proj-codelabe',
        mdRelPath: '主题/Git语义锚点防过期机制.md',
        title: 'Git 语义锚点防过期机制复盘',
        tags: ['Git', 'AST', 'Doc-Drift'],
        updatedAt: '2026-12-29 13:50',
        content: `---
bind_files:
  - src/engine/GitTracker.cpp
  - src/engine/TreeSitterParser.cpp
  - src/storage/VaultManager.cpp
---

# Git 语义锚点防过期机制

当源码文件发生行号偏移或仅修改注释时，文档不应误报过期。核心策略由三处协同完成：

1. 解析阶段在 [TreeSitterParser::parseFile](code://codelabe::engine::TreeSitterParser::parseFile) 剥离注释与空白字符，输出稳定的 \`body_hash\`。
2. 增量校验阶段在 [GitTracker::checkDrift](code://codelabe::engine::GitTracker::checkDrift) 对比 \`note_anchors.anchored_body_hash\` 与最新符号哈希。
3. 笔记中的 \`code://\` 伪协议与反引号引用由 [VaultManager::extractCodeAnchors](code://codelabe::storage::VaultManager::extractCodeAnchors) 统一提取建索引。

> 注意：最新一次提交引入了 \`diffTreeToHead\` 增量过滤与文件重命名检测，请确认文档中的流程图同步更新。`,
      },
      {
        id: 'note-sqlite-wal',
        projectId: 'proj-codelabe',
        mdRelPath: '主题/SQLite-WAL与FTS5调优.md',
        title: 'SQLite WAL 事务与 FTS5 索引调优',
        tags: ['SQLite', 'FTS5', '性能'],
        updatedAt: '2026-12-28 18:12',
        content: `---
bind_files:
  - src/storage/GraphDao.cpp
---

# SQLite WAL + FTS5 批量写入约束

在 [GraphDao::upsertFileGraph](code://codelabe::storage::GraphDao::upsertFileGraph) 中必须确保：

- 连接初始化时开启 \`PRAGMA journal_mode = WAL\` 与 \`PRAGMA foreign_keys = ON\`。
- 单文件解析产生的符号、边与 FTS5 条目放在同一个 \`SQLite::Transaction\` 内提交，避免并发读 UI 线程看到半截符号树。
- 每日启动时自动轮转 7 份本地备份。`,
      },
      {
        id: 'note-mcp-undo',
        projectId: 'proj-codelabe',
        mdRelPath: '主题/本机MCP三档权限规范.md',
        title: '本机 MCP 三档权限与 QUndoStack 回退规范',
        tags: ['MCP', '安全', 'UndoStack'],
        updatedAt: '2026-12-28 22:20',
        content: `---
bind_files:
  - src/mcp/McpServer.cpp
  - src/ui/canvas/MindMapView.cpp
---

# 本机 MCP Server 安全边界

入口实现位于 [McpServer::handleJsonRpc](code://codelabe::mcp::McpServer::handleJsonRpc)：

- 仅绑定 \`127.0.0.1\` 回环地址，杜绝局域网暴露。
- 默认设为 **只读** 档位，开放 \`explore_architecture\`、\`get_symbol_impact\`、\`list_notes\`、\`read_note\`、\`get_doc_context\` 与 \`run_release_checklist\`。
- 开启 **可读写** 后，写入画布与笔记的动作必须经过安全路径校验并共享 [MindMapView::updateSemanticZoom](code://codelabe::ui::MindMapView::updateSemanticZoom) 所在的撤销栈。`,
      },
      {
        id: 'note-roadmap',
        projectId: 'proj-codelabe',
        mdRelPath: '开发计划/迭代需求-时间线与发布巡检及画布折叠.md',
        title: '迭代需求：时间线、发布巡检与画布折叠',
        tags: ['开发计划', '里程碑'],
        updatedAt: '2026-12-29 14:20',
        content: `---
bind_files:
  - src/ui/canvas/MindMapView.cpp
  - src/engine/GitTracker.cpp
  - src/engine/ClusterEngine.cpp
---

# 迭代需求规划（已落地）

1. **画布节点折叠 + Ctrl+F 画布内搜索定位**：按集群/文件折叠展开节点，外部边自动重连，命中自动展开。
2. **项目动态时间线 + 周报导出**：按日期聚合 Git 提交、知识库更新与 Doc-Drift 预警，一键输出至 \`开发记录/\`。
3. **发布 / 交接前自动巡检**：发版或写 \`交接.md\` 前一键扫描文档漂移、高耦合漏改、FS 冲突与收集箱未闭环异常。`,
      },
      {
        id: 'note-devlog',
        projectId: 'proj-codelabe',
        mdRelPath: '开发记录/2026-12-28-架构与索引联调.md',
        title: '2026-12-28 架构与索引联调记录',
        tags: ['开发记录', '周报'],
        updatedAt: '2026-12-28 23:10',
        content: `---
bind_files:
  - src/engine/ClusterEngine.cpp
  - src/storage/GraphDao.cpp
---

# 2026-12-28 开发记录

- 完成 [ClusterEngine::runLeiden](code://codelabe::engine::ClusterEngine::runLeiden) 与分层自动布局对接。
- 修复 \`GraphDao::upsertFileGraph\` 批量事务更新画布坐标时的锁竞争。`,
      },
      {
        id: 'note-handover',
        projectId: 'proj-codelabe',
        mdRelPath: '交接.md',
        title: '项目交接与发版核对单',
        tags: ['交接', '发版'],
        updatedAt: '2026-12-29 10:15',
        content: `---
bind_files:
  - src/engine/GitTracker.cpp
  - src/mcp/McpServer.cpp
---

# 交接说明

当前仓库处于 \`v0.2.0-rc1\` 发版前准备阶段：

- 已完成 AST 增量解析与 \`doc/\` 零改写自动绑定。
- 发版前请先运行顶部工具栏的 **「发布巡检」**，确认无阻断项后再追加巡检报告到本文档末尾。`,
      },
      {
        id: 'note-boundary',
        projectId: 'proj-codelabe',
        mdRelPath: 'BOUNDARY.md',
        title: '架构分层边界与红线约束 (BOUNDARY)',
        tags: ['架构', '红线'],
        updatedAt: '2026-12-29 14:40',
        content: `---
role: constraint
bind_files:
  - src/engine/ClusterEngine.cpp
  - src/ui/canvas/MindMapView.cpp
  - src/storage/GraphDao.cpp
---

# 架构边界红线（可执行规则）

CodeLabe 内核会实时解析下列声明式约束并与画布真实调用边碰撞：

- \`engine -> !ui\` : 分析引擎层禁止直接反向调用 UI 视图层，须通过事件信号或 DTO 解耦
- \`storage -> !ui\` : 持久化与索引层禁止反向依赖 UI 组件
- \`storage -> !mcp\` : 存储层禁止耦合 MCP 传输协议

> 巡检提示：当前 \`ClusterEngine::runLeiden\` 直接调用 \`MindMapView::updateSemanticZoom\` 已触发 \`engine -> !ui\` 红线，需在下个迭代改为信号派发。`,
      },
      {
        id: 'note-verify-git',
        projectId: 'proj-codelabe',
        mdRelPath: '验证记录/2026-12-28-Git漂移与重命名实测.md',
        title: 'Git 漂移检测与文件重命名自愈实测',
        tags: ['实测', 'Git'],
        updatedAt: '2026-12-28 20:10',
        content: `---
bind_files:
  - src/engine/GitTracker.cpp
bind_symbols:
  - codelabe::engine::GitTracker::checkDrift
---

# Git 漂移与重命名实测结论

- 被测符号：[GitTracker::checkDrift](code://codelabe::engine::GitTracker::checkDrift)
- 实测环境：macOS arm64 + libgit2 1.8，2,400 个 C++ 文件重命名与行号偏移测试通过。
- 注意：一旦 \`GitTracker::checkDrift\` 函数体实质变更，本验证记录绿盾将自动击穿并转为琥珀告警。`,
      },
      {
        id: 'note-verify-sqlite',
        projectId: 'proj-codelabe',
        mdRelPath: '验证记录/2026-12-27-SQLite并发压测.md',
        title: 'SQLite WAL 事务与 FTS5 双字检索压测',
        tags: ['实测', 'SQLite'],
        updatedAt: '2026-12-27 19:30',
        content: `---
bind_files:
  - src/storage/GraphDao.cpp
bind_symbols:
  - codelabe::storage::GraphDao::upsertFileGraph
---

# SQLite WAL + CJK Bigram FTS5 压测结论

- 被测符号：[GraphDao::upsertFileGraph](code://codelabe::storage::GraphDao::upsertFileGraph)
- 实测结果：5,000 符号批量写入事务耗时 42 ms；双字中文（“死锁”“红线”“画布”）召回率 100%，零静默漏检。`,
      },
      {
        id: 'note-hazard-pitfalls',
        projectId: 'proj-codelabe',
        mdRelPath: '问题记录.md',
        title: '高频踩坑与雷区记录（ASan / 死锁 / 重命名）',
        tags: ['踩坑', 'ASan', '死锁'],
        updatedAt: '2026-12-29 12:30',
        content: `---
bind_files:
  - src/engine/TreeSitterParser.cpp
  - src/engine/GitTracker.cpp
bind_symbols:
  - codelabe::engine::TreeSitterParser::parseFile
  - codelabe::engine::GitTracker::checkDrift
---

# 历史踩坑与雷区卡

- **ASan 析构死锁与悬垂指针**：在 [TreeSitterParser::parseFile](code://codelabe::engine::TreeSitterParser::parseFile) 中，严禁先于 \`TSTreeCursor\` 调用 \`ts_tree_delete\`，否则多线程增量解析会触发 heap-use-after-free。
- **重命名窗口死锁防线**：在 [GitTracker::checkDrift](code://codelabe::engine::GitTracker::checkDrift) 刷新大仓库 diff 时，严禁在持有 SQLite 写事务锁期间回调 libgit2 磁盘 I/O，避免双锁死锁。`,
      },
      {
        id: 'note-current-tasks',
        projectId: 'proj-codelabe',
        mdRelPath: '当前任务.md',
        title: '当前迭代任务源 (TaskSource)',
        tags: ['任务', '里程碑'],
        updatedAt: '2026-12-29 14:45',
        content: `---
bind_files:
  - src/mcp/McpServer.cpp
  - src/storage/GraphDao.cpp
---

# 当前任务清单

- [x] Tree-sitter C++20 符号与 body_hash 解析器 @branch:feat/ts-cpp-parser @tag:v0.1.0-alpha
- [ ] libgit2 增量 Diff 与 Doc-Drift 标黄引擎 @branch:feat/libgit2-drift @due:2026-12-31
- [ ] 本机 MCP 抗 DNS 重绑定 + Bearer 令牌安全加固 @branch:feat/mcp-undo-stack @tag:v0.2.0-rc1
- [ ] Leiden 子系统聚类与 90 天时间耦合热力图 @branch:feat/leiden-heatmap @due:2027-01-09`,
      },
      {
        id: 'note-v2-blueprint',
        projectId: 'proj-codelabe',
        mdRelPath: '开发计划/v2.0-活体知识库与安全MCP演进蓝图.md',
        title: 'v2.0 演进蓝图：活体知识库与安全本机 MCP',
        tags: ['开发计划', 'v2.0', 'MCP'],
        updatedAt: '2026-12-29 14:55',
        content: `---
role: topic_board
bind_files:
  - src/mcp/McpServer.cpp
  - src/storage/GraphDao.cpp
  - src/engine/GitTracker.cpp
---

# CodeLabe v2.0 演进蓝图

1. **五类抽象文档角色**：\`Constraint\`（架构红线）、\`Verification\`（验证绿盾）、\`Hazard\`（雷区卡）、\`TaskSource\`（任务源）、\`TopicBoard\`（专题画布），零侵入适配 \`doc/\` 与 \`docs/adr\`。
2. **CJK 重叠双字 + 精确符号双轨检索**：解决 SQLite FTS5 搜索“死锁”“红线”“画布”与 \`C++\` 符号漏检。
3. **本机安全 MCP**：强制固定回环 Host/Origin 白名单防 DNS 重绑定（HTTP 403）+ 高熵 Bearer 令牌（HTTP 401）+ 2026 \`ToolAnnotations\` + \`_meta\` 新鲜度信封。`,
      },
      {
        id: 'note-index',
        projectId: 'proj-codelabe',
        mdRelPath: 'Index.md',
        title: '知识库总目录 (Index)',
        tags: ['目录'],
        updatedAt: '2026-12-29 14:55',
        content: `# CodeLabe 知识库总目录

- **架构红线**：\`BOUNDARY.md\`
- **验证记录**：\`验证记录/2026-12-28-Git漂移与重命名实测.md\`、\`验证记录/2026-12-27-SQLite并发压测.md\`
- **踩坑雷区**：\`问题记录.md\`
- **当前任务**：\`当前任务.md\`
- **主题架构**：\`主题/Git语义锚点防过期机制.md\`、\`主题/SQLite-WAL与FTS5调优.md\`、\`主题/本机MCP三档权限规范.md\`
- **开发计划**：\`开发计划/v2.0-活体知识库与安全MCP演进蓝图.md\`、\`开发计划/迭代需求-时间线与发布巡检及画布折叠.md\`
- **发版交接**：\`交接.md\``,
      },
      {
        id: 'note-edge-ipc',
        projectId: 'proj-edgevision',
        mdRelPath: '主题/跨端帧推理IPC契约.md',
        title: '跨端帧推理 IPC 协议契约说明',
        tags: ['IPC', 'FlatBuffer', '跨端'],
        updatedAt: '2026-12-28 21:10',
        content: `---
bind_files:
  - frontend/src/bridge/FrameDispatcher.ts
  - native/src/InferenceHandler.cpp
---

# 前端到 C++ 原生推理链路

- 前端发送端：[dispatchFrameToNative](code://edgevision::frontend::dispatchFrameToNative)
- 后端接收端：[InferenceHandler::onFrameContract](code://edgevision::runtime::InferenceHandler::onFrameContract)

关键约定：\`deadlineMs\` 超时 33ms 时直接丢弃旧帧，保证实时预览不积压。`,
      },
    ],
    noteAnchors: [
      {
        id: 'anchor-git-drift',
        noteId: 'note-drift-design',
        symbolId: 'sym-git-drift',
        fileId: 'file-git-tracker',
        anchoredQname: 'codelabe::engine::GitTracker::checkDrift',
        anchoredCommit: '7c10e44',
        anchoredBodyHash: hashGitTrackerOld,
        isDrifted: true,
        driftSummary: '函数体新增 diffTreeToHead 增量过滤分支与 rename 检测，body_hash 已变动',
        previousSnippet: GIT_TRACKER_OLD_BODY,
        currentSnippet: GIT_TRACKER_CPP,
      },
      {
        id: 'anchor-ts-parse',
        noteId: 'note-drift-design',
        symbolId: 'sym-ts-parse',
        fileId: 'file-ts-parser',
        anchoredQname: 'codelabe::engine::TreeSitterParser::parseFile',
        anchoredCommit: '9f3c2a1',
        anchoredBodyHash: hashTreeSitter,
        isDrifted: false,
      },
      {
        id: 'anchor-graph-dao',
        noteId: 'note-sqlite-wal',
        symbolId: 'sym-graph-dao',
        fileId: 'file-graph-dao',
        anchoredQname: 'codelabe::storage::GraphDao::upsertFileGraph',
        anchoredCommit: '9f3c2a1',
        anchoredBodyHash: hashGraphDao,
        isDrifted: false,
      },
      {
        id: 'anchor-mcp-rpc',
        noteId: 'note-mcp-undo',
        symbolId: 'sym-mcp-rpc',
        fileId: 'file-mcp',
        anchoredQname: 'codelabe::mcp::McpServer::handleJsonRpc',
        anchoredCommit: '9f3c2a1',
        anchoredBodyHash: hashMcp,
        isDrifted: false,
      },
      {
        id: 'anchor-verify-sqlite',
        noteId: 'note-verify-sqlite',
        symbolId: 'sym-graph-dao',
        fileId: 'file-graph-dao',
        anchoredQname: 'codelabe::storage::GraphDao::upsertFileGraph',
        anchoredCommit: '9f3c2a1',
        anchoredBodyHash: hashGraphDao,
        isDrifted: false,
      },
      {
        id: 'anchor-verify-git',
        noteId: 'note-verify-git',
        symbolId: 'sym-git-drift',
        fileId: 'file-git-tracker',
        anchoredQname: 'codelabe::engine::GitTracker::checkDrift',
        anchoredCommit: '7c10e44',
        anchoredBodyHash: hashGitTrackerOld,
        isDrifted: true,
        driftSummary: 'GitTracker::checkDrift 函数体变更，原重命名与漂移实测结论已被击穿',
        previousSnippet: GIT_TRACKER_OLD_BODY,
        currentSnippet: GIT_TRACKER_CPP,
      },
      {
        id: 'anchor-edge-cpp',
        noteId: 'note-edge-ipc',
        symbolId: 'sym-edge-handler',
        fileId: 'file-edge-cpp',
        anchoredQname: 'edgevision::runtime::InferenceHandler::onFrameContract',
        anchoredCommit: '4b8e11d',
        anchoredBodyHash: hashEdgeCpp,
        isDrifted: false,
      },
    ],
    tasks: [
      {
        id: 'task-1',
        projectId: 'proj-codelabe',
        title: 'Tree-sitter C++20 符号与 body_hash 解析器',
        status: 'DONE',
        progress: 100,
        startDate: '2026-12-18',
        dueDate: '2026-12-23',
        gitBranch: 'feat/ts-cpp-parser',
        gitTag: 'v0.1.0-alpha',
        sortOrder: 1,
      },
      {
        id: 'task-2',
        projectId: 'proj-codelabe',
        title: 'libgit2 增量 Diff 与 Doc-Drift 标黄引擎',
        status: 'IN_PROGRESS',
        progress: 75,
        startDate: '2026-12-24',
        dueDate: '2026-12-31',
        gitBranch: 'feat/libgit2-drift',
        sortOrder: 2,
      },
      {
        id: 'task-3',
        projectId: 'proj-codelabe',
        title: '本机 MCP Server 三档权限与 QUndoStack 集成',
        status: 'REVIEW',
        progress: 85,
        startDate: '2026-12-28',
        dueDate: '2027-01-04',
        gitBranch: 'feat/mcp-undo-stack',
        gitTag: 'v0.2.0-rc1',
        sortOrder: 3,
      },
      {
        id: 'task-4',
        projectId: 'proj-codelabe',
        title: 'Leiden 子系统聚类与 90 天时间耦合热力图',
        status: 'TODO',
        progress: 25,
        startDate: '2027-01-02',
        dueDate: '2027-01-09',
        gitBranch: 'feat/leiden-heatmap',
        sortOrder: 4,
      },
      {
        id: 'task-5',
        projectId: 'proj-edgevision',
        title: 'TS/C++ FlatBuffer 跨端契约桥接与延迟监控',
        status: 'IN_PROGRESS',
        progress: 80,
        startDate: '2026-12-22',
        dueDate: '2026-12-30',
        gitBranch: 'feat/ipc-contract-bridge',
        gitTag: 'v0.3.0-beta',
        sortOrder: 5,
      },
    ],
    taskDependencies: [
      { predecessorId: 'task-1', successorId: 'task-2', depType: 'FS', lagDays: 0 },
      // Intentional FS conflict: task-2 ends 2026-12-31, task-3 starts 2026-12-28
      { predecessorId: 'task-2', successorId: 'task-3', depType: 'FS', lagDays: 0 },
      { predecessorId: 'task-3', successorId: 'task-4', depType: 'FS', lagDays: 0 },
    ],
    inboxItems: [
      {
        id: 'inbox-1',
        itemType: 'asan',
        title: 'ASan heap-use-after-free in TSTree cursor cleanup',
        content: `==49211==ERROR: AddressSanitizer: heap-use-after-free on address 0x604000018a50
READ of size 8 at 0x604000018a50 thread T3
    #0 ts_tree_cursor_delete src/engine/TreeSitterParser.cpp:42
    #1 TreeSitterParser::parseFile src/engine/TreeSitterParser.cpp:21
根因定位：ts_tree_delete 先于局部 cursor 析构，已改为 RAII 守卫按逆序释放。`,
        suggestedProjId: 'proj-codelabe',
        targetSymbolId: 'sym-ts-parse',
        isArchived: false,
        createdAt: '2026-12-29 12:18',
      },
      {
        id: 'inbox-2',
        itemType: 'crash',
        title: 'macOS 双指捏合缩放时 QGraphicsView 视口抖动',
        content: `在 M3 MacBook Pro 触控板快速连续触发 QPinchGesture 时，scaleFactor 在 0.55 临界值反复抖动导致 SemanticZoom 频繁重绘。
解决方案：在 updateSemanticZoom 加入 0.04 迟滞区间（hysteresis）防抖。`,
        suggestedProjId: 'proj-codelabe',
        targetSymbolId: 'sym-mindmap-zoom',
        isArchived: false,
        createdAt: '2026-12-29 09:42',
      },
      {
        id: 'inbox-3',
        itemType: 'protocol',
        title: 'EdgeVision FlatBuffer v2 帧头对齐字节序备忘',
        content: `Native 侧 zeroCopyDecode 要求 tensorBytes 起始地址 16 字节对齐，否则 AVX2/NEON 指令路径退化为标量拷贝。`,
        suggestedProjId: 'proj-edgevision',
        targetSymbolId: 'sym-edge-handler',
        isArchived: false,
        createdAt: '2026-12-28 20:55',
      },
    ],
    gitCommits: [
      {
        id: 'commit-1',
        projectId: 'proj-codelabe',
        shortOid: '9f3c2a1',
        dateStr: '2026-12-29',
        author: 'Lin Chen',
        summary: 'feat(git): 新增 diffTreeToHead 增量过滤与文件重命名检测',
        changedFiles: ['src/engine/GitTracker.cpp', 'src/storage/VaultManager.cpp'],
        additions: 84,
        deletions: 19,
      },
      {
        id: 'commit-2',
        projectId: 'proj-codelabe',
        shortOid: '6d2e84b',
        dateStr: '2026-12-29',
        author: 'Lin Chen',
        summary: 'feat(canvas): 实现集群节点折叠与 Ctrl+F 画布搜索定位条',
        changedFiles: ['src/ui/canvas/MindMapView.cpp', 'src/engine/ClusterEngine.cpp'],
        additions: 146,
        deletions: 28,
      },
      {
        id: 'commit-3',
        projectId: 'proj-codelabe',
        shortOid: '3a90f12',
        dateStr: '2026-12-28',
        author: 'Lin Chen',
        summary: 'feat(mcp): 补齐知识库读写与发布巡检 JSON-RPC 工具',
        changedFiles: ['src/mcp/McpServer.cpp', 'src/storage/VaultManager.cpp'],
        additions: 118,
        deletions: 14,
      },
      {
        id: 'commit-4',
        projectId: 'proj-codelabe',
        shortOid: '1c74d09',
        dateStr: '2026-12-27',
        author: 'Lin Chen',
        summary: 'perf(storage): GraphDao 批量更新画布坐标与 FTS5 事务优化',
        changedFiles: ['src/storage/GraphDao.cpp', 'src/engine/TreeSitterParser.cpp'],
        additions: 63,
        deletions: 22,
      },
      {
        id: 'commit-5',
        projectId: 'proj-edgevision',
        shortOid: '4b8e11d',
        dateStr: '2026-12-28',
        author: 'Lin Chen',
        summary: 'feat(ipc): 对齐 FlatBuffer 帧推理超时丢帧策略',
        changedFiles: ['frontend/src/bridge/FrameDispatcher.ts', 'native/src/InferenceHandler.cpp'],
        additions: 42,
        deletions: 11,
      },
    ],
    fileDiffs: [
      {
        projectId: 'proj-codelabe',
        relPath: 'src/engine/GitTracker.cpp',
        status: 'modified',
        additions: 14,
        deletions: 4,
        unifiedPatch: `@@ -45,16 +45,26 @@ DriftReport GitTracker::checkDrift(const Project& project,
     git_repository_open(&repo, project.repoRootPath.c_str());
 
     std::string headOid = resolveHeadOid(repo);
+    auto changedFiles = diffTreeToHead(repo, project.lastIndexedOid, headOid);
 
     DriftReport report{headOid, {}};
     for (const auto& anchor : anchors) {
         auto latestSymbol = dao.findSymbolByQname(project.id, anchor.anchoredQname);
         if (!latestSymbol) continue;
 
-        if (latestSymbol->bodyHash != anchor.anchoredBodyHash) {
-            report.driftedAnchors.push_back({anchor.id, latestSymbol->qualifiedName});
+        // Compare semantic body_hash with ignore-whitespace policy
+        if (latestSymbol->bodyHash != anchor.anchoredBodyHash) {
+            report.driftedAnchors.push_back({
+                anchor.id,
+                latestSymbol->qualifiedName,
+                "函数体新增 diffTreeToHead 增量过滤分支与 rename 检测"
+            });
         }
     }`,
      },
      {
        projectId: 'proj-codelabe',
        relPath: 'src/storage/VaultManager.cpp',
        status: 'modified',
        additions: 9,
        deletions: 2,
        unifiedPatch: `@@ -112,8 +112,15 @@ std::vector<std::string> VaultManager::extractCodeAnchors(
     static const std::regex kPattern(R"(code://([A-Za-z0-9_:.<>/-]+))");
     std::vector<std::string> anchors;
+    // Also extract YAML bind_files & inline backtick symbol tokens
+    auto bindings = extractBindings(markdownBody);
+    for (const auto& sym : bindings.boundSymbols) {
+        anchors.emplace_back(sym);
+    }
     for (auto it = std::cregex_iterator(markdownBody.begin(), markdownBody.end(), kPattern);
          it != std::cregex_iterator(); ++it) {
         anchors.emplace_back((*it)[1].str());
     }`,
      },
      {
        projectId: 'proj-codelabe',
        relPath: 'src/ui/canvas/MindMapView.cpp',
        status: 'modified',
        additions: 18,
        deletions: 3,
        unifiedPatch: `@@ -154,6 +154,21 @@ void MindMapView::updateSemanticZoom(qreal scaleFactor) {
     if (nextTier != currentTier_) {
         currentTier_ = nextTier;
         emit semanticTierChanged(nextTier);
     }
+}
+
+void MindMapView::collapseGroup(const QString& groupKey, const QString& label) {
+    // Hide member symbol cards and re-route external edges to CollapsedGroupItem
+    collapsedGroups_[groupKey] = label;
+    rebuildCollapsedProxies();
 }`,
      },
      {
        projectId: 'proj-codelabe',
        relPath: 'src/mcp/McpServer.cpp',
        status: 'modified',
        additions: 11,
        deletions: 1,
        unifiedPatch: `@@ -136,6 +136,16 @@ RpcResponse McpServer::handleJsonRpc(const RpcRequest& req) {
     if (req.method == "upsert_review_card") {
         if (permission_ != Permission::ReadWrite) {
             return RpcResponse::forbidden("ReadOnly mode blocks canvas writes");
         }
+    } else if (req.method == "run_release_checklist") {
+        auto report = ReleaseChecklistEngine::runForProject(activeProjectId_, dao_, git_);
+        return RpcResponse::ok(serializeChecklist(report));
     }`,
      },
      {
        projectId: 'proj-edgevision',
        relPath: 'native/src/InferenceHandler.cpp',
        status: 'modified',
        additions: 6,
        deletions: 1,
        unifiedPatch: `@@ -185,6 +185,11 @@ InferResponse InferenceHandler::onFrameContract(const FlatBufferView& payload) {
     auto tensor = zeroCopyDecode(payload);
+    if (payload.deadlineMs() > 33) {
+        telemetry_.recordDroppedFrame();
+        return InferResponse::dropped();
+    }
     auto detections = onnxSession_->run(tensor);`,
      },
    ],
    workingTreeFiles: {
      // GitTracker.cpp is modified in working tree while its 84%-coupled partner TreeSitterParser.cpp is untouched -> triggers real missed-coupling alert in Release Checklist!
      'proj-codelabe': ['src/engine/GitTracker.cpp'],
      'proj-edgevision': ['native/src/InferenceHandler.cpp'],
    },
  };
}
