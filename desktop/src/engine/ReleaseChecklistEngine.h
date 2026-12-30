#pragma once

#include "core/Models.h"
#include "engine/GitTracker.h"
#include "storage/GraphDao.h"

#include <string>
#include <vector>

namespace codelabe::engine {

enum class ChecklistSeverity {
    Pass,
    Warning,
    Error
};

struct ChecklistFinding {
    ChecklistSeverity severity{ChecklistSeverity::Pass};
    std::string category; // "doc_drift" | "coupling" | "milestone" | "inbox"
    std::string title;
    std::string detail;
    std::string targetNotePath;
    std::string targetFilePath;
    std::string targetSymbolQname;
};

struct ChecklistInput {
    std::string projectName;
    std::string checkedAtDate; // optional YYYY-MM-DD; auto-filled if empty
    std::vector<core::Note> notes;
    std::vector<core::NoteAnchor> anchors;
    std::vector<core::TaskItem> tasks;
    std::vector<core::TaskDependency> dependencies;
    std::vector<core::InboxItem> inboxItems;
    std::vector<std::string> recentChangedFiles;
    std::vector<TemporalCouplingPair> couplingPairs;
};

struct ChecklistReport {
    std::string projectName;
    std::string checkedAtDate;
    int passCount{0};
    int warningCount{0};
    int errorCount{0};
    int healthScore{100};
    std::vector<ChecklistFinding> findings;
};

/**
 * Pure C++20 pre-release & handover audit engine checking Doc-Drift,
 * missed high-coupling co-changes, milestone/FS-conflict task blockers,
 * and unarchived crash/bug inbox items.
 */
class ReleaseChecklistEngine {
public:
    static ChecklistReport evaluate(const ChecklistInput& input);

    static ChecklistReport runForProject(
        int64_t projectId,
        storage::GraphDao& dao,
        const GitTracker& git
    );

    static std::string renderMarkdownReport(const ChecklistReport& report);
    static const char* severityToString(ChecklistSeverity severity) noexcept;
};

} // namespace codelabe::engine
