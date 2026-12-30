#pragma once

#include "core/Models.h"
#include "storage/Database.h"

#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace codelabe::storage {

class GraphDao {
public:
    explicit GraphDao(Database& db);

    int64_t upsertProject(const core::Project& project);
    std::vector<core::Project> listProjects();
    std::optional<core::Project> findProjectById(int64_t projectId);
    void updateProjectIndexedOid(int64_t projectId, const std::string& oid);

    int64_t upsertFileGraph(
        int64_t projectId,
        const core::SourceFile& file,
        const std::vector<core::Symbol>& symbols,
        const std::vector<core::SymbolEdge>& edges
    );

    void deleteSourceFile(int64_t projectId, const std::string& relPath);
    void deleteStaticOutgoingEdgesForFile(int64_t projectId, int64_t fileId);
    int relinkReferencesForFile(int64_t projectId, int64_t fileId);

    std::vector<core::SourceFile> listSourceFiles(int64_t projectId);
    std::vector<core::Symbol> listSymbols(int64_t projectId);
    std::optional<core::Symbol> findSymbolByQname(int64_t projectId, const std::string& qname);
    std::vector<core::SymbolEdge> listSymbolEdges(int64_t projectId);
    void replaceProjectEdges(int64_t projectId, const std::vector<core::SymbolEdge>& edges);
    void upsertSymbolEdges(int64_t projectId, const std::vector<core::SymbolEdge>& edges);
    void updateSymbolClusterAndDegrees(int64_t symbolId, int clusterId, int inDegree, int outDegree);

    int64_t upsertCanvasNode(const core::CanvasNode& node);
    void updateCanvasNodePosition(int64_t nodeId, double posX, double posY);
    void updateCanvasNodePositionsBatch(const std::vector<std::tuple<int64_t, double, double>>& positions);
    void deleteCanvasNode(int64_t nodeId);
    std::vector<core::CanvasNode> listCanvasNodes(int64_t projectId, const std::string& board = "main");

    int64_t insertCanvasLink(const core::CanvasLink& link);
    std::vector<core::CanvasLink> listCanvasLinks(int64_t projectId, const std::string& board = "main");

    int64_t upsertNote(const core::Note& note, const std::string& markdownBody = {});
    std::vector<core::Note> listNotes(int64_t projectId);
    void replaceNoteAnchors(int64_t noteId, const std::vector<core::NoteAnchor>& anchors);
    std::vector<core::NoteAnchor> listAnchorsForNote(int64_t noteId);
    std::vector<core::NoteAnchor> listAnchorsForProject(int64_t projectId);
    void setAnchorDriftState(int64_t anchorId, bool isDrifted, const std::string& summary);
    void syncAnchorHash(int64_t anchorId, const std::string& commitOid, const std::string& bodyHash);

    int64_t upsertTask(const core::TaskItem& task);
    std::vector<core::TaskItem> listTasks(int64_t projectId);
    void upsertTaskDependency(const core::TaskDependency& dep);
    std::vector<core::TaskDependency> listTaskDependencies(int64_t projectId);

    int64_t insertInboxItem(const core::InboxItem& item);
    std::vector<core::InboxItem> listInboxItems(bool includeArchived = false);
    void archiveInboxItem(int64_t inboxId, bool archived = true);

    std::vector<core::SearchHit> searchFts(const std::string& query, int limit = 20);

private:
    Database& db_;
};

} // namespace codelabe::storage
