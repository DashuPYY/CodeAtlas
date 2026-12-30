#include "storage/GraphDao.h"

#include <SQLiteCpp/Transaction.h>
#include <cctype>
#include <chrono>
#include <deque>
#include <spdlog/spdlog.h>
#include <sstream>
#include <unordered_map>

namespace codelabe::storage {

namespace {
int64_t nowEpochSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

/**
 * Escapes arbitrary user input (e.g. "codelabe::GitTracker", "foo-bar") into
 * safe FTS5 prefix phrase tokens so reserved syntax characters never throw.
 */
std::string buildSafeFtsQuery(const std::string& raw) {
    std::istringstream iss(raw);
    std::string token;
    std::ostringstream out;
    bool first = true;
    while (iss >> token) {
        std::string escaped;
        escaped.reserve(token.size() + 4);
        for (char c : token) {
            if (c == '"') {
                escaped += "\"\"";
            } else if (c != '\0') {
                escaped.push_back(c);
            }
        }
        if (escaped.empty()) continue;
        if (!first) out << ' ';
        out << '"' << escaped << "\"*";
        first = false;
    }
    return out.str();
}
} // namespace

GraphDao::GraphDao(Database& db) : db_(db) {}

int64_t GraphDao::upsertProject(const core::Project& project) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    const int64_t now = nowEpochSeconds();
    SQLite::Statement stmt(
        db_.raw(),
        "INSERT INTO projects (name, repo_root_path, vault_subdir, stage, progress, color_hex, last_indexed_oid, created_at, updated_at) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) "
        "ON CONFLICT(repo_root_path) DO UPDATE SET "
        "name = excluded.name, vault_subdir = excluded.vault_subdir, stage = excluded.stage, "
        "progress = excluded.progress, color_hex = excluded.color_hex, "
        "last_indexed_oid = excluded.last_indexed_oid, updated_at = excluded.updated_at;"
    );
    stmt.bind(1, project.name);
    stmt.bind(2, project.repoRootPath);
    stmt.bind(3, project.vaultSubdir);
    stmt.bind(4, project.stage);
    stmt.bind(5, project.progress);
    stmt.bind(6, project.colorHex);
    stmt.bind(7, project.lastIndexedOid);
    stmt.bind(8, project.createdAt > 0 ? project.createdAt : now);
    stmt.bind(9, now);
    stmt.exec();

    SQLite::Statement lookup(db_.raw(), "SELECT id FROM projects WHERE repo_root_path = ?1;");
    lookup.bind(1, project.repoRootPath);
    return lookup.executeStep() ? lookup.getColumn(0).getInt64() : db_.raw().getLastInsertRowid();
}

std::vector<core::Project> GraphDao::listProjects() {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::Project> result;
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, name, repo_root_path, vault_subdir, stage, progress, color_hex, last_indexed_oid, created_at, updated_at "
        "FROM projects ORDER BY updated_at DESC;"
    );
    while (q.executeStep()) {
        core::Project p;
        p.id = q.getColumn(0).getInt64();
        p.name = q.getColumn(1).getString();
        p.repoRootPath = q.getColumn(2).getString();
        p.vaultSubdir = q.getColumn(3).getString();
        p.stage = q.getColumn(4).getString();
        p.progress = q.getColumn(5).getInt();
        p.colorHex = q.getColumn(6).getString();
        p.lastIndexedOid = q.getColumn(7).getString();
        p.createdAt = q.getColumn(8).getInt64();
        p.updatedAt = q.getColumn(9).getInt64();
        result.push_back(std::move(p));
    }
    return result;
}

std::optional<core::Project> GraphDao::findProjectById(int64_t projectId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, name, repo_root_path, vault_subdir, stage, progress, color_hex, last_indexed_oid, created_at, updated_at "
        "FROM projects WHERE id = ?1;"
    );
    q.bind(1, projectId);
    if (!q.executeStep()) return std::nullopt;
    core::Project p;
    p.id = q.getColumn(0).getInt64();
    p.name = q.getColumn(1).getString();
    p.repoRootPath = q.getColumn(2).getString();
    p.vaultSubdir = q.getColumn(3).getString();
    p.stage = q.getColumn(4).getString();
    p.progress = q.getColumn(5).getInt();
    p.colorHex = q.getColumn(6).getString();
    p.lastIndexedOid = q.getColumn(7).getString();
    p.createdAt = q.getColumn(8).getInt64();
    p.updatedAt = q.getColumn(9).getInt64();
    return p;
}

void GraphDao::updateProjectIndexedOid(int64_t projectId, const std::string& oid) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(db_.raw(), "UPDATE projects SET last_indexed_oid = ?1, updated_at = ?2 WHERE id = ?3;");
    stmt.bind(1, oid);
    stmt.bind(2, nowEpochSeconds());
    stmt.bind(3, projectId);
    stmt.exec();
}

int64_t GraphDao::upsertFileGraph(
    int64_t projectId,
    const core::SourceFile& file,
    const std::vector<core::Symbol>& symbols,
    const std::vector<core::SymbolEdge>& edges
) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Transaction tx(db_.raw());

    SQLite::Statement fileStmt(
        db_.raw(),
        "INSERT INTO source_files (project_id, rel_path, language, file_size, fs_inode, content_hash, git_blob_oid, commit_churn, last_modified) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9) "
        "ON CONFLICT(project_id, rel_path) DO UPDATE SET "
        "language = excluded.language, file_size = excluded.file_size, fs_inode = excluded.fs_inode, "
        "content_hash = excluded.content_hash, git_blob_oid = excluded.git_blob_oid, "
        "commit_churn = excluded.commit_churn, last_modified = excluded.last_modified;"
    );
    fileStmt.bind(1, projectId);
    fileStmt.bind(2, file.relPath);
    fileStmt.bind(3, file.language);
    fileStmt.bind(4, file.fileSize);
    fileStmt.bind(5, file.fsInode);
    fileStmt.bind(6, file.contentHash);
    fileStmt.bind(7, file.gitBlobOid);
    fileStmt.bind(8, file.commitChurn);
    fileStmt.bind(9, file.lastModified);
    fileStmt.exec();

    SQLite::Statement idQuery(db_.raw(), "SELECT id FROM source_files WHERE project_id = ?1 AND rel_path = ?2;");
    idQuery.bind(1, projectId);
    idQuery.bind(2, file.relPath);
    const int64_t fileId = idQuery.executeStep() ? idQuery.getColumn(0).getInt64() : 0;

    // Load existing symbol IDs for this file so unchanged symbols keep their stable IDs
    // (preserving incoming cross-file symbol_edges, canvas_nodes, and note_anchors).
    std::unordered_map<std::string, std::deque<int64_t>> existingByKey;
    {
        SQLite::Statement prevQ(
            db_.raw(),
            "SELECT id, qualified_name, kind FROM symbols WHERE file_id = ?1 ORDER BY id ASC;"
        );
        prevQ.bind(1, fileId);
        while (prevQ.executeStep()) {
            const int64_t oldId = prevQ.getColumn(0).getInt64();
            const std::string key = prevQ.getColumn(1).getString() + "|" + prevQ.getColumn(2).getString();
            existingByKey[key].push_back(oldId);
        }
    }

    // Clear old FTS entries for this file before refreshing symbols
    SQLite::Statement delFts(
        db_.raw(),
        "DELETE FROM search_fts WHERE entity_type = 'symbol' AND entity_id IN (SELECT id FROM symbols WHERE file_id = ?1);"
    );
    delFts.bind(1, fileId);
    delFts.exec();

    SQLite::Statement updSym(
        db_.raw(),
        "UPDATE symbols SET short_name = ?1, signature = ?2, start_line = ?3, end_line = ?4, body_hash = ?5 "
        "WHERE id = ?6;"
    );
    SQLite::Statement insSym(
        db_.raw(),
        "INSERT INTO symbols (project_id, file_id, qualified_name, short_name, kind, signature, start_line, end_line, body_hash, cluster_id, in_degree, out_degree) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12);"
    );
    SQLite::Statement insFts(
        db_.raw(),
        "INSERT INTO search_fts (entity_type, entity_id, project_id, title, body) VALUES ('symbol', ?1, ?2, ?3, ?4);"
    );

    for (const auto& sym : symbols) {
        const std::string key = sym.qualifiedName + "|" + sym.kind;
        int64_t symId = 0;
        auto it = existingByKey.find(key);
        if (it != existingByKey.end() && !it->second.empty()) {
            symId = it->second.front();
            it->second.pop_front();

            updSym.reset();
            updSym.clearBindings();
            updSym.bind(1, sym.shortName);
            updSym.bind(2, sym.signature);
            updSym.bind(3, sym.startLine);
            updSym.bind(4, sym.endLine);
            updSym.bind(5, sym.bodyHash);
            updSym.bind(6, symId);
            updSym.exec();
        } else {
            insSym.reset();
            insSym.clearBindings();
            insSym.bind(1, projectId);
            insSym.bind(2, fileId);
            insSym.bind(3, sym.qualifiedName);
            insSym.bind(4, sym.shortName);
            insSym.bind(5, sym.kind);
            insSym.bind(6, sym.signature);
            insSym.bind(7, sym.startLine);
            insSym.bind(8, sym.endLine);
            insSym.bind(9, sym.bodyHash);
            insSym.bind(10, sym.clusterId);
            insSym.bind(11, sym.inDegree);
            insSym.bind(12, sym.outDegree);
            insSym.exec();
            symId = db_.raw().getLastInsertRowid();
        }

        insFts.reset();
        insFts.clearBindings();
        insFts.bind(1, symId);
        insFts.bind(2, projectId);
        insFts.bind(3, sym.shortName);
        insFts.bind(4, sym.qualifiedName + " " + sym.signature);
        insFts.exec();
    }

    // Remove symbols that no longer exist in this file
    SQLite::Statement delRemovedSym(db_.raw(), "DELETE FROM symbols WHERE id = ?1;");
    for (const auto& [_, leftoverIds] : existingByKey) {
        for (int64_t staleId : leftoverIds) {
            delRemovedSym.reset();
            delRemovedSym.clearBindings();
            delRemovedSym.bind(1, staleId);
            delRemovedSym.exec();
        }
    }

    SQLite::Statement insEdge(
        db_.raw(),
        "INSERT OR REPLACE INTO symbol_edges (project_id, src_symbol_id, dst_symbol_id, edge_kind, confidence, label, weight) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7);"
    );
    for (const auto& edge : edges) {
        if (edge.srcSymbolId <= 0 || edge.dstSymbolId <= 0) continue;
        insEdge.reset();
        insEdge.clearBindings();
        insEdge.bind(1, projectId);
        insEdge.bind(2, edge.srcSymbolId);
        insEdge.bind(3, edge.dstSymbolId);
        insEdge.bind(4, edge.edgeKind);
        insEdge.bind(5, edge.confidence);
        insEdge.bind(6, edge.label);
        insEdge.bind(7, edge.weight);
        insEdge.exec();
    }

    tx.commit();
    return fileId;
}

void GraphDao::deleteSourceFile(int64_t projectId, const std::string& relPath) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Transaction tx(db_.raw());

    SQLite::Statement idQuery(
        db_.raw(),
        "SELECT id FROM source_files WHERE project_id = ?1 AND rel_path = ?2;"
    );
    idQuery.bind(1, projectId);
    idQuery.bind(2, relPath);
    if (idQuery.executeStep()) {
        const int64_t fileId = idQuery.getColumn(0).getInt64();
        SQLite::Statement delFts(
            db_.raw(),
            "DELETE FROM search_fts WHERE entity_type = 'symbol' "
            "AND entity_id IN (SELECT id FROM symbols WHERE file_id = ?1);"
        );
        delFts.bind(1, fileId);
        delFts.exec();

        SQLite::Statement delFile(db_.raw(), "DELETE FROM source_files WHERE id = ?1;");
        delFile.bind(1, fileId);
        delFile.exec();
    }

    tx.commit();
}

void GraphDao::deleteStaticOutgoingEdgesForFile(int64_t projectId, int64_t fileId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement del(
        db_.raw(),
        "DELETE FROM symbol_edges "
        "WHERE project_id = ?1 "
        "  AND confidence = 'EXTRACTED' "
        "  AND src_symbol_id IN (SELECT id FROM symbols WHERE file_id = ?2);"
    );
    del.bind(1, projectId);
    del.bind(2, fileId);
    del.exec();
}

int GraphDao::relinkReferencesForFile(int64_t projectId, int64_t fileId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Transaction tx(db_.raw());

    SQLite::Statement relinkCanvas(
        db_.raw(),
        "UPDATE canvas_nodes "
        "SET target_symbol_id = ("
        "  SELECT s.id FROM symbols s "
        "  WHERE s.project_id = ?1 AND s.file_id = ?2 AND s.short_name = canvas_nodes.title "
        "  ORDER BY s.start_line ASC LIMIT 1"
        ") "
        "WHERE project_id = ?1 AND target_file_id = ?2 AND target_symbol_id IS NULL;"
    );
    relinkCanvas.bind(1, projectId);
    relinkCanvas.bind(2, fileId);
    const int canvasRelinked = relinkCanvas.exec();

    SQLite::Statement relinkAnchors(
        db_.raw(),
        "UPDATE note_anchors "
        "SET symbol_id = ("
        "  SELECT s.id FROM symbols s "
        "  WHERE s.project_id = ?1 AND s.qualified_name = note_anchors.anchored_qname "
        "  LIMIT 1"
        ") "
        "WHERE file_id = ?2 AND symbol_id IS NULL;"
    );
    relinkAnchors.bind(1, projectId);
    relinkAnchors.bind(2, fileId);
    const int anchorsRelinked = relinkAnchors.exec();

    tx.commit();
    return canvasRelinked + anchorsRelinked;
}

std::vector<core::SourceFile> GraphDao::listSourceFiles(int64_t projectId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::SourceFile> files;
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, project_id, rel_path, language, file_size, fs_inode, content_hash, git_blob_oid, commit_churn, last_modified "
        "FROM source_files WHERE project_id = ?1 ORDER BY rel_path ASC;"
    );
    q.bind(1, projectId);
    while (q.executeStep()) {
        core::SourceFile f;
        f.id = q.getColumn(0).getInt64();
        f.projectId = q.getColumn(1).getInt64();
        f.relPath = q.getColumn(2).getString();
        f.language = q.getColumn(3).getString();
        f.fileSize = q.getColumn(4).getInt64();
        f.fsInode = q.getColumn(5).getString();
        f.contentHash = q.getColumn(6).getString();
        f.gitBlobOid = q.getColumn(7).getString();
        f.commitChurn = q.getColumn(8).getInt();
        f.lastModified = q.getColumn(9).getInt64();
        files.push_back(std::move(f));
    }
    return files;
}

std::vector<core::Symbol> GraphDao::listSymbols(int64_t projectId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::Symbol> list;
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, project_id, file_id, qualified_name, short_name, kind, signature, start_line, end_line, body_hash, cluster_id, in_degree, out_degree "
        "FROM symbols WHERE project_id = ?1 ORDER BY file_id, start_line;"
    );
    q.bind(1, projectId);
    while (q.executeStep()) {
        core::Symbol s;
        s.id = q.getColumn(0).getInt64();
        s.projectId = q.getColumn(1).getInt64();
        s.fileId = q.getColumn(2).getInt64();
        s.qualifiedName = q.getColumn(3).getString();
        s.shortName = q.getColumn(4).getString();
        s.kind = q.getColumn(5).getString();
        s.signature = q.getColumn(6).getString();
        s.startLine = q.getColumn(7).getInt();
        s.endLine = q.getColumn(8).getInt();
        s.bodyHash = q.getColumn(9).getString();
        s.clusterId = q.getColumn(10).getInt();
        s.inDegree = q.getColumn(11).getInt();
        s.outDegree = q.getColumn(12).getInt();
        list.push_back(std::move(s));
    }
    return list;
}

std::optional<core::Symbol> GraphDao::findSymbolByQname(int64_t projectId, const std::string& qname) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, project_id, file_id, qualified_name, short_name, kind, signature, start_line, end_line, body_hash, cluster_id, in_degree, out_degree "
        "FROM symbols WHERE project_id = ?1 AND qualified_name = ?2 LIMIT 1;"
    );
    q.bind(1, projectId);
    q.bind(2, qname);
    if (!q.executeStep()) return std::nullopt;
    core::Symbol s;
    s.id = q.getColumn(0).getInt64();
    s.projectId = q.getColumn(1).getInt64();
    s.fileId = q.getColumn(2).getInt64();
    s.qualifiedName = q.getColumn(3).getString();
    s.shortName = q.getColumn(4).getString();
    s.kind = q.getColumn(5).getString();
    s.signature = q.getColumn(6).getString();
    s.startLine = q.getColumn(7).getInt();
    s.endLine = q.getColumn(8).getInt();
    s.bodyHash = q.getColumn(9).getString();
    s.clusterId = q.getColumn(10).getInt();
    s.inDegree = q.getColumn(11).getInt();
    s.outDegree = q.getColumn(12).getInt();
    return s;
}

std::vector<core::SymbolEdge> GraphDao::listSymbolEdges(int64_t projectId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::SymbolEdge> edges;
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, project_id, src_symbol_id, dst_symbol_id, edge_kind, confidence, label, weight "
        "FROM symbol_edges WHERE project_id = ?1;"
    );
    q.bind(1, projectId);
    while (q.executeStep()) {
        core::SymbolEdge e;
        e.id = q.getColumn(0).getInt64();
        e.projectId = q.getColumn(1).getInt64();
        e.srcSymbolId = q.getColumn(2).getInt64();
        e.dstSymbolId = q.getColumn(3).getInt64();
        e.edgeKind = q.getColumn(4).getString();
        e.confidence = q.getColumn(5).getString();
        e.label = q.getColumn(6).getString();
        e.weight = q.getColumn(7).getDouble();
        edges.push_back(std::move(e));
    }
    return edges;
}

void GraphDao::replaceProjectEdges(int64_t projectId, const std::vector<core::SymbolEdge>& edges) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Transaction tx(db_.raw());

    SQLite::Statement del(db_.raw(), "DELETE FROM symbol_edges WHERE project_id = ?1;");
    del.bind(1, projectId);
    del.exec();

    SQLite::Statement insEdge(
        db_.raw(),
        "INSERT OR REPLACE INTO symbol_edges (project_id, src_symbol_id, dst_symbol_id, edge_kind, confidence, label, weight) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7);"
    );
    for (const auto& edge : edges) {
        if (edge.srcSymbolId <= 0 || edge.dstSymbolId <= 0) continue;
        insEdge.reset();
        insEdge.clearBindings();
        insEdge.bind(1, projectId);
        insEdge.bind(2, edge.srcSymbolId);
        insEdge.bind(3, edge.dstSymbolId);
        insEdge.bind(4, edge.edgeKind);
        insEdge.bind(5, edge.confidence);
        insEdge.bind(6, edge.label);
        insEdge.bind(7, edge.weight);
        insEdge.exec();
    }

    tx.commit();
}

void GraphDao::upsertSymbolEdges(int64_t projectId, const std::vector<core::SymbolEdge>& edges) {
    if (edges.empty()) return;
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Transaction tx(db_.raw());

    SQLite::Statement insEdge(
        db_.raw(),
        "INSERT OR REPLACE INTO symbol_edges (project_id, src_symbol_id, dst_symbol_id, edge_kind, confidence, label, weight) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7);"
    );
    for (const auto& edge : edges) {
        if (edge.srcSymbolId <= 0 || edge.dstSymbolId <= 0 || edge.srcSymbolId == edge.dstSymbolId) {
            continue;
        }
        insEdge.reset();
        insEdge.clearBindings();
        insEdge.bind(1, projectId);
        insEdge.bind(2, edge.srcSymbolId);
        insEdge.bind(3, edge.dstSymbolId);
        insEdge.bind(4, edge.edgeKind);
        insEdge.bind(5, edge.confidence);
        insEdge.bind(6, edge.label);
        insEdge.bind(7, edge.weight);
        insEdge.exec();
    }

    tx.commit();
}

void GraphDao::updateSymbolClusterAndDegrees(int64_t symbolId, int clusterId, int inDegree, int outDegree) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(
        db_.raw(),
        "UPDATE symbols SET cluster_id = ?1, in_degree = ?2, out_degree = ?3 WHERE id = ?4;"
    );
    stmt.bind(1, clusterId);
    stmt.bind(2, inDegree);
    stmt.bind(3, outDegree);
    stmt.bind(4, symbolId);
    stmt.exec();
}

int64_t GraphDao::upsertCanvasNode(const core::CanvasNode& node) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    if (node.id > 0) {
        SQLite::Statement upd(
            db_.raw(),
            "UPDATE canvas_nodes SET title = ?1, sticky_note = ?2, color_hex = ?3, pos_x = ?4, pos_y = ?5, is_pinned = ?6, is_collapsed = ?7 "
            "WHERE id = ?8;"
        );
        upd.bind(1, node.title);
        upd.bind(2, node.stickyNote);
        upd.bind(3, node.colorHex);
        upd.bind(4, node.posX);
        upd.bind(5, node.posY);
        upd.bind(6, node.isPinned ? 1 : 0);
        upd.bind(7, node.isCollapsed ? 1 : 0);
        upd.bind(8, node.id);
        upd.exec();
        return node.id;
    }

    SQLite::Statement ins(
        db_.raw(),
        "INSERT INTO canvas_nodes (project_id, board_name, node_type, title, target_file_id, target_symbol_id, note_id, sticky_note, color_hex, pos_x, pos_y, is_pinned, is_collapsed) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13);"
    );
    ins.bind(1, node.projectId);
    ins.bind(2, node.boardName);
    ins.bind(3, node.nodeType);
    ins.bind(4, node.title);
    if (node.targetFileId) ins.bind(5, *node.targetFileId); else ins.bind(5);
    if (node.targetSymbolId) ins.bind(6, *node.targetSymbolId); else ins.bind(6);
    if (node.noteId) ins.bind(7, *node.noteId); else ins.bind(7);
    ins.bind(8, node.stickyNote);
    ins.bind(9, node.colorHex);
    ins.bind(10, node.posX);
    ins.bind(11, node.posY);
    ins.bind(12, node.isPinned ? 1 : 0);
    ins.bind(13, node.isCollapsed ? 1 : 0);
    ins.exec();
    return db_.raw().getLastInsertRowid();
}

void GraphDao::updateCanvasNodePosition(int64_t nodeId, double posX, double posY) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(db_.raw(), "UPDATE canvas_nodes SET pos_x = ?1, pos_y = ?2 WHERE id = ?3;");
    stmt.bind(1, posX);
    stmt.bind(2, posY);
    stmt.bind(3, nodeId);
    stmt.exec();
}

void GraphDao::updateCanvasNodePositionsBatch(
    const std::vector<std::tuple<int64_t, double, double>>& positions
) {
    if (positions.empty()) return;
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Transaction tx(db_.raw());
    SQLite::Statement stmt(db_.raw(), "UPDATE canvas_nodes SET pos_x = ?1, pos_y = ?2 WHERE id = ?3;");
    for (const auto& [nodeId, posX, posY] : positions) {
        stmt.reset();
        stmt.clearBindings();
        stmt.bind(1, posX);
        stmt.bind(2, posY);
        stmt.bind(3, nodeId);
        stmt.exec();
    }
    tx.commit();
}

void GraphDao::deleteCanvasNode(int64_t nodeId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(db_.raw(), "DELETE FROM canvas_nodes WHERE id = ?1;");
    stmt.bind(1, nodeId);
    stmt.exec();
}

std::vector<core::CanvasNode> GraphDao::listCanvasNodes(int64_t projectId, const std::string& board) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::CanvasNode> nodes;
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, project_id, board_name, node_type, title, target_file_id, target_symbol_id, note_id, sticky_note, color_hex, pos_x, pos_y, is_pinned, is_collapsed "
        "FROM canvas_nodes WHERE project_id = ?1 AND board_name = ?2 ORDER BY id;"
    );
    q.bind(1, projectId);
    q.bind(2, board);
    while (q.executeStep()) {
        core::CanvasNode n;
        n.id = q.getColumn(0).getInt64();
        n.projectId = q.getColumn(1).getInt64();
        n.boardName = q.getColumn(2).getString();
        n.nodeType = q.getColumn(3).getString();
        n.title = q.getColumn(4).getString();
        if (!q.getColumn(5).isNull()) n.targetFileId = q.getColumn(5).getInt64();
        if (!q.getColumn(6).isNull()) n.targetSymbolId = q.getColumn(6).getInt64();
        if (!q.getColumn(7).isNull()) n.noteId = q.getColumn(7).getInt64();
        n.stickyNote = q.getColumn(8).getString();
        n.colorHex = q.getColumn(9).getString();
        n.posX = q.getColumn(10).getDouble();
        n.posY = q.getColumn(11).getDouble();
        n.isPinned = q.getColumn(12).getInt() != 0;
        n.isCollapsed = q.getColumn(13).getInt() != 0;
        nodes.push_back(std::move(n));
    }
    return nodes;
}

int64_t GraphDao::insertCanvasLink(const core::CanvasLink& link) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(
        db_.raw(),
        "INSERT INTO canvas_links (project_id, board_name, src_node_id, dst_node_id, label, color_hex, is_dashed) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7);"
    );
    stmt.bind(1, link.projectId);
    stmt.bind(2, link.boardName);
    stmt.bind(3, link.srcNodeId);
    stmt.bind(4, link.dstNodeId);
    stmt.bind(5, link.label);
    stmt.bind(6, link.colorHex);
    stmt.bind(7, link.isDashed ? 1 : 0);
    stmt.exec();
    return db_.raw().getLastInsertRowid();
}

std::vector<core::CanvasLink> GraphDao::listCanvasLinks(int64_t projectId, const std::string& board) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::CanvasLink> links;
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, project_id, board_name, src_node_id, dst_node_id, label, color_hex, is_dashed "
        "FROM canvas_links WHERE project_id = ?1 AND board_name = ?2;"
    );
    q.bind(1, projectId);
    q.bind(2, board);
    while (q.executeStep()) {
        core::CanvasLink l;
        l.id = q.getColumn(0).getInt64();
        l.projectId = q.getColumn(1).getInt64();
        l.boardName = q.getColumn(2).getString();
        l.srcNodeId = q.getColumn(3).getInt64();
        l.dstNodeId = q.getColumn(4).getInt64();
        l.label = q.getColumn(5).getString();
        l.colorHex = q.getColumn(6).getString();
        l.isDashed = q.getColumn(7).getInt() != 0;
        links.push_back(std::move(l));
    }
    return links;
}

int64_t GraphDao::upsertNote(const core::Note& note, const std::string& markdownBody) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(
        db_.raw(),
        "INSERT INTO notes (project_id, md_rel_path, title, tags_json, updated_at) "
        "VALUES (?1, ?2, ?3, ?4, ?5) "
        "ON CONFLICT(md_rel_path) DO UPDATE SET project_id = excluded.project_id, title = excluded.title, tags_json = excluded.tags_json, updated_at = excluded.updated_at;"
    );
    if (note.projectId) stmt.bind(1, *note.projectId); else stmt.bind(1);
    stmt.bind(2, note.mdRelPath);
    stmt.bind(3, note.title);
    stmt.bind(4, note.tagsJson);
    stmt.bind(5, note.updatedAt > 0 ? note.updatedAt : nowEpochSeconds());
    stmt.exec();

    SQLite::Statement q(db_.raw(), "SELECT id FROM notes WHERE md_rel_path = ?1;");
    q.bind(1, note.mdRelPath);
    const int64_t noteId = q.executeStep() ? q.getColumn(0).getInt64() : db_.raw().getLastInsertRowid();

    SQLite::Statement delFts(db_.raw(), "DELETE FROM search_fts WHERE entity_type = 'note' AND entity_id = ?1;");
    delFts.bind(1, noteId);
    delFts.exec();

    SQLite::Statement insFts(db_.raw(), "INSERT INTO search_fts (entity_type, entity_id, project_id, title, body) VALUES ('note', ?1, ?2, ?3, ?4);");
    insFts.bind(1, noteId);
    insFts.bind(2, note.projectId.value_or(0));
    insFts.bind(3, note.title);
    std::string ftsBody = note.mdRelPath + " " + note.tagsJson;
    if (!markdownBody.empty()) {
        ftsBody += "\n" + markdownBody;
    }
    insFts.bind(4, ftsBody);
    insFts.exec();

    return noteId;
}

std::vector<core::Note> GraphDao::listNotes(int64_t projectId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::Note> notes;
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, project_id, md_rel_path, title, tags_json, updated_at FROM notes WHERE project_id = ?1 ORDER BY updated_at DESC;"
    );
    q.bind(1, projectId);
    while (q.executeStep()) {
        core::Note n;
        n.id = q.getColumn(0).getInt64();
        if (!q.getColumn(1).isNull()) n.projectId = q.getColumn(1).getInt64();
        n.mdRelPath = q.getColumn(2).getString();
        n.title = q.getColumn(3).getString();
        n.tagsJson = q.getColumn(4).getString();
        n.updatedAt = q.getColumn(5).getInt64();
        notes.push_back(std::move(n));
    }
    return notes;
}

void GraphDao::replaceNoteAnchors(int64_t noteId, const std::vector<core::NoteAnchor>& anchors) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Transaction tx(db_.raw());
    SQLite::Statement del(db_.raw(), "DELETE FROM note_anchors WHERE note_id = ?1;");
    del.bind(1, noteId);
    del.exec();

    SQLite::Statement ins(
        db_.raw(),
        "INSERT INTO note_anchors (note_id, symbol_id, file_id, anchored_qname, anchored_commit, anchored_body_hash, is_drifted, drift_summary) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8);"
    );
    for (const auto& a : anchors) {
        ins.reset();
        ins.clearBindings();
        ins.bind(1, noteId);
        if (a.symbolId) ins.bind(2, *a.symbolId); else ins.bind(2);
        if (a.fileId) ins.bind(3, *a.fileId); else ins.bind(3);
        ins.bind(4, a.anchoredQname);
        ins.bind(5, a.anchoredCommit);
        ins.bind(6, a.anchoredBodyHash);
        ins.bind(7, a.isDrifted ? 1 : 0);
        ins.bind(8, a.driftSummary);
        ins.exec();
    }
    tx.commit();
}

std::vector<core::NoteAnchor> GraphDao::listAnchorsForNote(int64_t noteId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::NoteAnchor> anchors;
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, note_id, symbol_id, file_id, anchored_qname, anchored_commit, anchored_body_hash, is_drifted, drift_summary "
        "FROM note_anchors WHERE note_id = ?1;"
    );
    q.bind(1, noteId);
    while (q.executeStep()) {
        core::NoteAnchor a;
        a.id = q.getColumn(0).getInt64();
        a.noteId = q.getColumn(1).getInt64();
        if (!q.getColumn(2).isNull()) a.symbolId = q.getColumn(2).getInt64();
        if (!q.getColumn(3).isNull()) a.fileId = q.getColumn(3).getInt64();
        a.anchoredQname = q.getColumn(4).getString();
        a.anchoredCommit = q.getColumn(5).getString();
        a.anchoredBodyHash = q.getColumn(6).getString();
        a.isDrifted = q.getColumn(7).getInt() != 0;
        a.driftSummary = q.getColumn(8).getString();
        anchors.push_back(std::move(a));
    }
    return anchors;
}

std::vector<core::NoteAnchor> GraphDao::listAnchorsForProject(int64_t projectId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::NoteAnchor> anchors;
    SQLite::Statement q(
        db_.raw(),
        "SELECT na.id, na.note_id, na.symbol_id, na.file_id, na.anchored_qname, na.anchored_commit, na.anchored_body_hash, na.is_drifted, na.drift_summary "
        "FROM note_anchors na INNER JOIN notes n ON na.note_id = n.id WHERE n.project_id = ?1;"
    );
    q.bind(1, projectId);
    while (q.executeStep()) {
        core::NoteAnchor a;
        a.id = q.getColumn(0).getInt64();
        a.noteId = q.getColumn(1).getInt64();
        if (!q.getColumn(2).isNull()) a.symbolId = q.getColumn(2).getInt64();
        if (!q.getColumn(3).isNull()) a.fileId = q.getColumn(3).getInt64();
        a.anchoredQname = q.getColumn(4).getString();
        a.anchoredCommit = q.getColumn(5).getString();
        a.anchoredBodyHash = q.getColumn(6).getString();
        a.isDrifted = q.getColumn(7).getInt() != 0;
        a.driftSummary = q.getColumn(8).getString();
        anchors.push_back(std::move(a));
    }
    return anchors;
}

void GraphDao::setAnchorDriftState(int64_t anchorId, bool isDrifted, const std::string& summary) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(db_.raw(), "UPDATE note_anchors SET is_drifted = ?1, drift_summary = ?2 WHERE id = ?3;");
    stmt.bind(1, isDrifted ? 1 : 0);
    stmt.bind(2, summary);
    stmt.bind(3, anchorId);
    stmt.exec();
}

void GraphDao::syncAnchorHash(int64_t anchorId, const std::string& commitOid, const std::string& bodyHash) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(
        db_.raw(),
        "UPDATE note_anchors SET anchored_commit = ?1, anchored_body_hash = ?2, is_drifted = 0, drift_summary = '' WHERE id = ?3;"
    );
    stmt.bind(1, commitOid);
    stmt.bind(2, bodyHash);
    stmt.bind(3, anchorId);
    stmt.exec();
}

int64_t GraphDao::upsertTask(const core::TaskItem& task) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    if (task.id > 0) {
        SQLite::Statement upd(
            db_.raw(),
            "UPDATE tasks SET title = ?1, status = ?2, progress = ?3, start_date = ?4, due_date = ?5, git_branch = ?6, git_tag = ?7, sort_order = ?8 WHERE id = ?9;"
        );
        upd.bind(1, task.title);
        upd.bind(2, task.status);
        upd.bind(3, task.progress);
        upd.bind(4, task.startDate);
        upd.bind(5, task.dueDate);
        upd.bind(6, task.gitBranch);
        upd.bind(7, task.gitTag);
        upd.bind(8, task.sortOrder);
        upd.bind(9, task.id);
        upd.exec();
        return task.id;
    }

    SQLite::Statement ins(
        db_.raw(),
        "INSERT INTO tasks (project_id, title, status, progress, start_date, due_date, git_branch, git_tag, sort_order) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9);"
    );
    ins.bind(1, task.projectId);
    ins.bind(2, task.title);
    ins.bind(3, task.status);
    ins.bind(4, task.progress);
    ins.bind(5, task.startDate);
    ins.bind(6, task.dueDate);
    ins.bind(7, task.gitBranch);
    ins.bind(8, task.gitTag);
    ins.bind(9, task.sortOrder);
    ins.exec();
    return db_.raw().getLastInsertRowid();
}

std::vector<core::TaskItem> GraphDao::listTasks(int64_t projectId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::TaskItem> tasks;
    SQLite::Statement q(
        db_.raw(),
        "SELECT id, project_id, title, status, progress, start_date, due_date, git_branch, git_tag, sort_order "
        "FROM tasks WHERE project_id = ?1 ORDER BY sort_order, id;"
    );
    q.bind(1, projectId);
    while (q.executeStep()) {
        core::TaskItem t;
        t.id = q.getColumn(0).getInt64();
        t.projectId = q.getColumn(1).getInt64();
        t.title = q.getColumn(2).getString();
        t.status = q.getColumn(3).getString();
        t.progress = q.getColumn(4).getInt();
        t.startDate = q.getColumn(5).getString();
        t.dueDate = q.getColumn(6).getString();
        t.gitBranch = q.getColumn(7).getString();
        t.gitTag = q.getColumn(8).getString();
        t.sortOrder = q.getColumn(9).getInt();
        tasks.push_back(std::move(t));
    }
    return tasks;
}

void GraphDao::upsertTaskDependency(const core::TaskDependency& dep) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(
        db_.raw(),
        "INSERT OR REPLACE INTO task_dependencies (predecessor_id, successor_id, dep_type, lag_days) VALUES (?1, ?2, ?3, ?4);"
    );
    stmt.bind(1, dep.predecessorId);
    stmt.bind(2, dep.successorId);
    stmt.bind(3, dep.depType);
    stmt.bind(4, dep.lagDays);
    stmt.exec();
}

std::vector<core::TaskDependency> GraphDao::listTaskDependencies(int64_t projectId) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::TaskDependency> deps;
    SQLite::Statement q(
        db_.raw(),
        "SELECT td.predecessor_id, td.successor_id, td.dep_type, td.lag_days "
        "FROM task_dependencies td INNER JOIN tasks t ON td.successor_id = t.id WHERE t.project_id = ?1;"
    );
    q.bind(1, projectId);
    while (q.executeStep()) {
        deps.push_back({
            q.getColumn(0).getInt64(),
            q.getColumn(1).getInt64(),
            q.getColumn(2).getString(),
            q.getColumn(3).getInt()
        });
    }
    return deps;
}

int64_t GraphDao::insertInboxItem(const core::InboxItem& item) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(
        db_.raw(),
        "INSERT INTO inbox_items (item_type, title, content, asset_rel_path, suggested_proj_id, is_archived, created_at) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7);"
    );
    stmt.bind(1, item.itemType);
    stmt.bind(2, item.title);
    stmt.bind(3, item.content);
    stmt.bind(4, item.assetRelPath);
    if (item.suggestedProjId) stmt.bind(5, *item.suggestedProjId); else stmt.bind(5);
    stmt.bind(6, item.isArchived ? 1 : 0);
    stmt.bind(7, item.createdAt > 0 ? item.createdAt : nowEpochSeconds());
    stmt.exec();
    return db_.raw().getLastInsertRowid();
}

std::vector<core::InboxItem> GraphDao::listInboxItems(bool includeArchived) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::InboxItem> items;
    const char* sql = includeArchived
        ? "SELECT id, item_type, title, content, asset_rel_path, suggested_proj_id, is_archived, created_at FROM inbox_items ORDER BY created_at DESC;"
        : "SELECT id, item_type, title, content, asset_rel_path, suggested_proj_id, is_archived, created_at FROM inbox_items WHERE is_archived = 0 ORDER BY created_at DESC;";
    SQLite::Statement q(db_.raw(), sql);
    while (q.executeStep()) {
        core::InboxItem item;
        item.id = q.getColumn(0).getInt64();
        item.itemType = q.getColumn(1).getString();
        item.title = q.getColumn(2).getString();
        item.content = q.getColumn(3).getString();
        item.assetRelPath = q.getColumn(4).getString();
        if (!q.getColumn(5).isNull()) item.suggestedProjId = q.getColumn(5).getInt64();
        item.isArchived = q.getColumn(6).getInt() != 0;
        item.createdAt = q.getColumn(7).getInt64();
        items.push_back(std::move(item));
    }
    return items;
}

void GraphDao::archiveInboxItem(int64_t inboxId, bool archived) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    SQLite::Statement stmt(db_.raw(), "UPDATE inbox_items SET is_archived = ?1 WHERE id = ?2;");
    stmt.bind(1, archived ? 1 : 0);
    stmt.bind(2, inboxId);
    stmt.exec();
}

std::vector<core::SearchHit> GraphDao::searchFts(const std::string& query, int limit) {
    std::lock_guard<std::mutex> lock(db_.mutex());
    std::vector<core::SearchHit> hits;
    const std::string safeQuery = buildSafeFtsQuery(query);
    if (safeQuery.empty()) return hits;

    try {
        SQLite::Statement q(
            db_.raw(),
            "SELECT entity_type, entity_id, project_id, title, snippet(search_fts, 4, '[', ']', '...', 12) "
            "FROM search_fts WHERE search_fts MATCH ?1 ORDER BY rank LIMIT ?2;"
        );
        q.bind(1, safeQuery);
        q.bind(2, limit);
        while (q.executeStep()) {
            hits.push_back({
                q.getColumn(0).getString(),
                q.getColumn(1).getInt64(),
                q.getColumn(2).getInt64(),
                q.getColumn(3).getString(),
                q.getColumn(4).getString()
            });
        }
    } catch (const std::exception& ex) {
        spdlog::warn("FTS5 search failed for query '{}': {}", query, ex.what());
    }
    return hits;
}

} // namespace codelabe::storage
