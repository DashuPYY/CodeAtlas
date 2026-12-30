#pragma once

#include "core/Models.h"
#include "storage/GraphDao.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace codelabe::engine {

struct DriftFinding {
    int64_t anchorId{0};
    std::string qualifiedName;
    std::string oldHash;
    std::string newHash;
    std::string summary;
};

struct TemporalCouplingPair {
    std::string fileA;
    std::string fileB;
    int coChangeCount{0};
    double couplingWeight{0.0};
};

struct FileDiffReport {
    std::string relPath;
    std::string status; // added | modified | deleted | renamed | untracked
    int additions{0};
    int deletions{0};
    std::string unifiedPatch;
};

struct DocDiffReport {
    bool isGitRepo{false};
    std::string baseLabel;
    std::string headOid;
    std::vector<std::string> recentCommits;
    std::vector<FileDiffReport> fileDiffs;
    std::string summary;
};

struct ActivityCommit {
    std::string shortOid;
    std::string dateStr; // YYYY-MM-DD
    int64_t timestamp{0};
    std::string author;
    std::string summary;
    std::vector<std::string> changedFiles;
    int additions{0};
    int deletions{0};
};

class GitTracker {
public:
    GitTracker();
    ~GitTracker();

    std::string resolveHeadOid(const std::string& repoRootPath) const;
    std::vector<std::string> listChangedFilesSince(
        const std::string& repoRootPath,
        const std::string& oldCommitOid,
        const std::string& newCommitOid
    ) const;

    std::vector<DriftFinding> checkDocDrift(
        int64_t projectId,
        storage::GraphDao& dao
    ) const;

    std::unordered_map<std::string, int> computeRecentChurn(
        const std::string& repoRootPath,
        int daysWindow = 90
    ) const;

    std::vector<TemporalCouplingPair> computeTemporalCoupling(
        const std::string& repoRootPath,
        int daysWindow = 90,
        double minWeight = 0.5
    ) const;

    DocDiffReport computeDiffForFiles(
        const std::string& repoRootPath,
        const std::vector<std::string>& relPaths,
        const std::string& sinceCommitOid = {},
        int maxRecentCommits = 5
    ) const;

    std::vector<ActivityCommit> listRecentActivityCommits(
        const std::string& repoRootPath,
        int daysWindow = 30,
        int maxCommits = 60
    ) const;

    std::vector<std::string> listWorkingTreeChangedFiles(
        const std::string& repoRootPath
    ) const;
};

} // namespace codelabe::engine
