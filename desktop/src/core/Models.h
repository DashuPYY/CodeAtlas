#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace codelabe::core {

enum class SemanticZoomTier {
    Architecture,
    Module,
    Symbol
};

enum class McpPermission {
    Off,
    ReadOnly,
    ReadWrite
};

struct Project {
    int64_t id{0};
    std::string name;
    std::string repoRootPath;
    std::string vaultSubdir;
    std::string stage{"开发中"};
    int progress{0};
    std::string colorHex{"#2563EB"};
    std::string lastIndexedOid;
    int64_t createdAt{0};
    int64_t updatedAt{0};
};

struct SourceFile {
    int64_t id{0};
    int64_t projectId{0};
    std::string relPath;
    std::string language;
    int64_t fileSize{0};
    std::string fsInode;
    std::string contentHash;
    std::string gitBlobOid;
    int commitChurn{0};
    int64_t lastModified{0};
};

struct Symbol {
    int64_t id{0};
    int64_t projectId{0};
    int64_t fileId{0};
    std::optional<int64_t> parentSymbolId;
    std::string qualifiedName;
    std::string shortName;
    std::string kind; // namespace / class / struct / function / method
    std::string signature;
    int startLine{1};
    int endLine{1};
    std::string bodyHash;
    int clusterId{0};
    int inDegree{0};
    int outDegree{0};
};

struct SymbolEdge {
    int64_t id{0};
    int64_t projectId{0};
    int64_t srcSymbolId{0};
    int64_t dstSymbolId{0};
    std::string edgeKind;   // CALLS / INHERITS / TEMPORAL_COUPLE / CONTRACT_BRIDGE
    std::string confidence{"EXTRACTED"}; // EXTRACTED / INFERRED
    std::string label;
    double weight{1.0};
};

struct CanvasNode {
    int64_t id{0};
    int64_t projectId{0};
    std::string boardName{"main"};
    std::optional<int64_t> parentNodeId;
    std::string nodeType{"symbol"}; // symbol / cluster / review_card / sticky
    std::string title;
    std::optional<int64_t> targetFileId;
    std::optional<int64_t> targetSymbolId;
    std::optional<int64_t> noteId;
    std::string assetRelPath;
    std::string stickyNote;
    std::string colorHex{"#2563EB"};
    double posX{0.0};
    double posY{0.0};
    bool isPinned{false};
    bool isCollapsed{false};
};

struct CanvasLink {
    int64_t id{0};
    int64_t projectId{0};
    std::string boardName{"main"};
    int64_t srcNodeId{0};
    int64_t dstNodeId{0};
    std::string label;
    std::string colorHex{"#64748B"};
    bool isDashed{true};
};

struct Note {
    int64_t id{0};
    std::optional<int64_t> projectId;
    std::string mdRelPath;
    std::string title;
    std::string tagsJson{"[]"};
    int64_t updatedAt{0};
};

struct NoteAnchor {
    int64_t id{0};
    int64_t noteId{0};
    std::optional<int64_t> symbolId;
    std::optional<int64_t> fileId;
    std::string anchoredQname;
    std::string anchoredCommit;
    std::string anchoredBodyHash;
    bool isDrifted{false};
    std::string driftSummary;
};

struct SearchHit {
    std::string entityType;
    int64_t entityId{0};
    int64_t projectId{0};
    std::string title;
    std::string snippet;
};

struct TaskItem {
    int64_t id{0};
    int64_t projectId{0};
    std::optional<int64_t> parentTaskId;
    std::string title;
    std::string status{"TODO"}; // TODO / IN_PROGRESS / REVIEW / DONE
    int progress{0};
    std::string startDate; // YYYY-MM-DD
    std::string dueDate;   // YYYY-MM-DD
    std::string gitBranch;
    std::string gitTag;
    int sortOrder{0};
};

struct TaskDependency {
    int64_t predecessorId{0};
    int64_t successorId{0};
    std::string depType{"FS"};
    int lagDays{0};
};

struct InboxItem {
    int64_t id{0};
    std::string itemType; // asan / crash / protocol / note
    std::string title;
    std::string content;
    std::string assetRelPath;
    std::optional<int64_t> suggestedProjId;
    bool isArchived{false};
    int64_t createdAt{0};
};

struct ClusterSummary {
    int clusterId{0};
    std::string label;
    std::vector<int64_t> symbolIds;
    std::vector<int64_t> godNodeIds;
};

} // namespace codelabe::core
