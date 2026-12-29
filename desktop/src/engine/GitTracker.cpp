#include "engine/GitTracker.h"

#include <git2.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <set>

namespace codelabe::engine {

GitTracker::GitTracker() {
    git_libgit2_init();
}

GitTracker::~GitTracker() {
    git_libgit2_shutdown();
}

std::string GitTracker::resolveHeadOid(const std::string& repoRootPath) const {
    git_repository* repo = nullptr;
    if (git_repository_open(&repo, repoRootPath.c_str()) != 0 || !repo) {
        return {};
    }

    git_oid oid{};
    std::string hex;
    if (git_reference_name_to_id(&oid, repo, "HEAD") == 0) {
        char buf[GIT_OID_HEXSZ + 1]{};
        git_oid_tostr(buf, sizeof(buf), &oid);
        hex = std::string(buf).substr(0, 7);
    }

    git_repository_free(repo);
    return hex;
}

std::vector<std::string> GitTracker::listChangedFilesSince(
    const std::string& repoRootPath,
    const std::string& oldCommitOid,
    const std::string& newCommitOid
) const {
    std::vector<std::string> changed;
    git_repository* repo = nullptr;
    if (git_repository_open(&repo, repoRootPath.c_str()) != 0 || !repo) {
        return changed;
    }

    git_object* oldObj = nullptr;
    git_object* newObj = nullptr;
    git_tree* oldTree = nullptr;
    git_tree* newTree = nullptr;
    git_diff* diff = nullptr;

    if (git_revparse_single(&oldObj, repo, oldCommitOid.c_str()) == 0 &&
        git_revparse_single(&newObj, repo, newCommitOid.c_str()) == 0 &&
        git_object_peel(reinterpret_cast<git_object**>(&oldTree), oldObj, GIT_OBJECT_TREE) == 0 &&
        git_object_peel(reinterpret_cast<git_object**>(&newTree), newObj, GIT_OBJECT_TREE) == 0 &&
        git_diff_tree_to_tree(&diff, repo, oldTree, newTree, nullptr) == 0) {
        const std::size_t deltas = git_diff_num_deltas(diff);
        for (std::size_t i = 0; i < deltas; ++i) {
            const git_diff_delta* d = git_diff_get_delta(diff, i);
            if (d && d->new_file.path) {
                changed.emplace_back(d->new_file.path);
            }
        }
    }

    if (diff) git_diff_free(diff);
    if (oldTree) git_tree_free(oldTree);
    if (newTree) git_tree_free(newTree);
    if (oldObj) git_object_free(oldObj);
    if (newObj) git_object_free(newObj);
    git_repository_free(repo);
    return changed;
}

std::vector<DriftFinding> GitTracker::checkDocDrift(int64_t projectId, storage::GraphDao& dao) const {
    std::vector<DriftFinding> findings;
    const auto anchors = dao.listAnchorsForProject(projectId);

    for (const auto& anchor : anchors) {
        const auto latestSym = dao.findSymbolByQname(projectId, anchor.anchoredQname);
        if (!latestSym) {
            const std::string summary =
                "锚定符号已在源码中删除或重命名: " + anchor.anchoredQname;
            dao.setAnchorDriftState(anchor.id, true, summary);
            findings.push_back({
                anchor.id,
                anchor.anchoredQname,
                anchor.anchoredBodyHash,
                "(deleted)",
                summary
            });
            continue;
        }

        const bool drifted = latestSym->bodyHash != anchor.anchoredBodyHash;
        if (drifted) {
            const std::string summary =
                "符号体语义哈希发生变化: #" + anchor.anchoredBodyHash + " -> #" + latestSym->bodyHash;
            dao.setAnchorDriftState(anchor.id, true, summary);
            findings.push_back({
                anchor.id,
                latestSym->qualifiedName,
                anchor.anchoredBodyHash,
                latestSym->bodyHash,
                summary
            });
        } else if (anchor.isDrifted) {
            dao.setAnchorDriftState(anchor.id, false, "");
        }
    }
    return findings;
}

std::unordered_map<std::string, int> GitTracker::computeRecentChurn(
    const std::string& repoRootPath,
    int daysWindow
) const {
    std::unordered_map<std::string, int> churn;
    git_repository* repo = nullptr;
    if (git_repository_open(&repo, repoRootPath.c_str()) != 0 || !repo) {
        return churn;
    }

    const auto cutoff = std::chrono::duration_cast<std::chrono::seconds>(
        (std::chrono::system_clock::now() - std::chrono::hours(24 * daysWindow)).time_since_epoch()
    ).count();

    git_revwalk* walk = nullptr;
    if (git_revwalk_new(&walk, repo) == 0) {
        git_revwalk_sorting(walk, GIT_SORT_TIME);
        git_revwalk_push_head(walk);

        git_oid oid{};
        while (git_revwalk_next(&oid, walk) == 0) {
            git_commit* commit = nullptr;
            if (git_commit_lookup(&commit, repo, &oid) != 0) break;
            if (git_commit_time(commit) < cutoff) {
                git_commit_free(commit);
                break;
            }

            git_tree* curTree = nullptr;
            git_tree* parentTree = nullptr;
            git_commit* parent = nullptr;
            if (git_commit_tree(&curTree, commit) == 0) {
                if (git_commit_parentcount(commit) > 0 && git_commit_parent(&parent, commit, 0) == 0) {
                    git_commit_tree(&parentTree, parent);
                }
                git_diff* diff = nullptr;
                if (git_diff_tree_to_tree(&diff, repo, parentTree, curTree, nullptr) == 0) {
                    const std::size_t count = git_diff_num_deltas(diff);
                    for (std::size_t i = 0; i < count; ++i) {
                        const git_diff_delta* delta = git_diff_get_delta(diff, i);
                        if (delta && delta->new_file.path) {
                            churn[delta->new_file.path] += 1;
                        }
                    }
                    git_diff_free(diff);
                }
            }
            if (parentTree) git_tree_free(parentTree);
            if (curTree) git_tree_free(curTree);
            if (parent) git_commit_free(parent);
            git_commit_free(commit);
        }
        git_revwalk_free(walk);
    }

    git_repository_free(repo);
    return churn;
}

std::vector<TemporalCouplingPair> GitTracker::computeTemporalCoupling(
    const std::string& repoRootPath,
    int daysWindow,
    double minWeight
) const {
    std::unordered_map<std::string, int> fileCommits;
    std::map<std::pair<std::string, std::string>, int> pairCoChanges;

    git_repository* repo = nullptr;
    if (git_repository_open(&repo, repoRootPath.c_str()) != 0 || !repo) {
        return {};
    }

    const auto cutoff = std::chrono::duration_cast<std::chrono::seconds>(
        (std::chrono::system_clock::now() - std::chrono::hours(24 * daysWindow)).time_since_epoch()
    ).count();

    git_revwalk* walk = nullptr;
    if (git_revwalk_new(&walk, repo) == 0) {
        git_revwalk_sorting(walk, GIT_SORT_TIME);
        git_revwalk_push_head(walk);

        git_oid oid{};
        while (git_revwalk_next(&oid, walk) == 0) {
            git_commit* commit = nullptr;
            if (git_commit_lookup(&commit, repo, &oid) != 0) break;
            if (git_commit_time(commit) < cutoff) {
                git_commit_free(commit);
                break;
            }

            std::set<std::string> touched;
            git_tree* curTree = nullptr;
            git_tree* parentTree = nullptr;
            git_commit* parent = nullptr;
            if (git_commit_tree(&curTree, commit) == 0) {
                if (git_commit_parentcount(commit) > 0 && git_commit_parent(&parent, commit, 0) == 0) {
                    git_commit_tree(&parentTree, parent);
                }
                git_diff* diff = nullptr;
                if (git_diff_tree_to_tree(&diff, repo, parentTree, curTree, nullptr) == 0) {
                    const std::size_t count = git_diff_num_deltas(diff);
                    // Ignore mega-formatting commits (>20 files)
                    if (count > 1 && count <= 20) {
                        for (std::size_t i = 0; i < count; ++i) {
                            const git_diff_delta* delta = git_diff_get_delta(diff, i);
                            if (delta && delta->new_file.path) {
                                touched.emplace(delta->new_file.path);
                            }
                        }
                    }
                    git_diff_free(diff);
                }
            }

            std::vector<std::string> sorted(touched.begin(), touched.end());
            for (const auto& f : sorted) fileCommits[f] += 1;
            for (std::size_t i = 0; i < sorted.size(); ++i) {
                for (std::size_t j = i + 1; j < sorted.size(); ++j) {
                    pairCoChanges[{sorted[i], sorted[j]}] += 1;
                }
            }

            if (parentTree) git_tree_free(parentTree);
            if (curTree) git_tree_free(curTree);
            if (parent) git_commit_free(parent);
            git_commit_free(commit);
        }
        git_revwalk_free(walk);
    }
    git_repository_free(repo);

    std::vector<TemporalCouplingPair> result;
    for (const auto& [pair, coCount] : pairCoChanges) {
        if (coCount < 3) continue;
        const int denom = std::min(fileCommits[pair.first], fileCommits[pair.second]);
        if (denom <= 0) continue;
        const double weight = static_cast<double>(coCount) / static_cast<double>(denom);
        if (weight >= minWeight) {
            result.push_back({pair.first, pair.second, coCount, weight});
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return a.couplingWeight > b.couplingWeight;
    });
    return result;
}

} // namespace codelabe::engine
