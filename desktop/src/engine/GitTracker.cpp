#include "engine/GitTracker.h"

#include <git2.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <map>
#include <set>
#include <string_view>

namespace codelabe::engine {

namespace {

std::string formatUtcDate(std::time_t timestamp) {
    std::tm tmBuf{};
#ifdef _WIN32
    gmtime_s(&tmBuf, &timestamp);
#else
    gmtime_r(&timestamp, &tmBuf);
#endif
    char buf[32]{};
    std::snprintf(
        buf,
        sizeof(buf),
        "%04d-%02d-%02d",
        tmBuf.tm_year + 1900,
        tmBuf.tm_mon + 1,
        tmBuf.tm_mday
    );
    return std::string(buf);
}

std::string deltaStatusToString(git_delta_t status) {
    switch (status) {
        case GIT_DELTA_ADDED:
            return "added";
        case GIT_DELTA_DELETED:
            return "deleted";
        case GIT_DELTA_RENAMED:
            return "renamed";
        case GIT_DELTA_UNTRACKED:
            return "untracked";
        default:
            return "modified";
    }
}

struct PatchCollectContext {
    std::map<std::string, FileDiffReport> byPath;
    std::vector<std::string> pathOrder;
    std::map<std::string, bool> truncated;
    static constexpr std::size_t kMaxPatchBytes = 24 * 1024;
};

int collectPatchLineCallback(
    const git_diff_delta* delta,
    const git_diff_hunk* hunk,
    const git_diff_line* line,
    void* payload
) {
    (void)hunk;
    if (!delta || !line || !payload) return 0;

    auto* ctx = static_cast<PatchCollectContext*>(payload);
    const char* rawPath = delta->new_file.path ? delta->new_file.path : delta->old_file.path;
    if (!rawPath || rawPath[0] == '\0') return 0;

    const std::string relPath(rawPath);
    auto it = ctx->byPath.find(relPath);
    if (it == ctx->byPath.end()) {
        FileDiffReport report;
        report.relPath = relPath;
        report.status = deltaStatusToString(delta->status);
        it = ctx->byPath.emplace(relPath, std::move(report)).first;
        ctx->pathOrder.push_back(relPath);
    }

    auto& report = it->second;
    if (line->origin == GIT_DIFF_LINE_ADDITION) {
        ++report.additions;
    } else if (line->origin == GIT_DIFF_LINE_DELETION) {
        ++report.deletions;
    }

    if (ctx->truncated[relPath]) {
        return 0;
    }

    if (report.unifiedPatch.size() >= PatchCollectContext::kMaxPatchBytes) {
        report.unifiedPatch.append("\n... (Diff 内容超过 24KB，已截断) ...\n");
        ctx->truncated[relPath] = true;
        return 0;
    }

    if (line->origin == GIT_DIFF_LINE_ADDITION ||
        line->origin == GIT_DIFF_LINE_DELETION ||
        line->origin == GIT_DIFF_LINE_CONTEXT) {
        report.unifiedPatch.push_back(line->origin);
    }
    if (line->content && line->content_len > 0) {
        report.unifiedPatch.append(line->content, line->content_len);
    }
    return 0;
}

std::vector<FileDiffReport> extractPatchReports(git_diff* diff) {
    PatchCollectContext ctx;
    if (!diff) return {};

    const std::size_t numDeltas = git_diff_num_deltas(diff);
    for (std::size_t i = 0; i < numDeltas; ++i) {
        const git_diff_delta* d = git_diff_get_delta(diff, i);
        if (!d) continue;
        const char* rawPath = d->new_file.path ? d->new_file.path : d->old_file.path;
        if (!rawPath || rawPath[0] == '\0') continue;
        const std::string relPath(rawPath);
        if (!ctx.byPath.contains(relPath)) {
            FileDiffReport report;
            report.relPath = relPath;
            report.status = deltaStatusToString(d->status);
            ctx.byPath.emplace(relPath, std::move(report));
            ctx.pathOrder.push_back(relPath);
        }
    }

    git_diff_print(diff, GIT_DIFF_FORMAT_PATCH, collectPatchLineCallback, &ctx);

    std::vector<FileDiffReport> out;
    out.reserve(ctx.pathOrder.size());
    for (const auto& path : ctx.pathOrder) {
        auto it = ctx.byPath.find(path);
        if (it != ctx.byPath.end()) {
            out.push_back(std::move(it->second));
        }
    }
    return out;
}

std::string firstLine(const char* raw) {
    if (!raw) return {};
    std::string_view sv(raw);
    const auto nl = sv.find('\n');
    if (nl != std::string_view::npos) {
        sv = sv.substr(0, nl);
    }
    while (!sv.empty() && (sv.back() == '\r' || sv.back() == ' ')) {
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

} // namespace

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
        // File-level bindings (e.g. "file:src/foo.cpp") are tracked for scope & diff, not symbol-body drift
        if (anchor.anchoredQname.starts_with("file:")) {
            continue;
        }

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

DocDiffReport GitTracker::computeDiffForFiles(
    const std::string& repoRootPath,
    const std::vector<std::string>& relPaths,
    const std::string& sinceCommitOid,
    int maxRecentCommits
) const {
    DocDiffReport report;

    std::set<std::string> uniqueSet;
    std::vector<std::string> cleanPaths;
    for (const auto& p : relPaths) {
        if (!p.empty() && uniqueSet.insert(p).second) {
            cleanPaths.push_back(p);
        }
    }
    if (cleanPaths.empty()) {
        report.summary = "该文档暂未自动识别到关联的源码文件（可在文中引用反引号路径、符号名、Frontmatter bind_files 或 code:// 锚点）。";
        return report;
    }

    git_repository* repo = nullptr;
    if (git_repository_open(&repo, repoRootPath.c_str()) != 0 || !repo) {
        report.isGitRepo = false;
        report.summary = "当前目录尚未初始化 Git 仓库（请先扫描真实 Git 仓库以查看文档关联代码的变更 Diff）。";
        return report;
    }
    report.isGitRepo = true;

    git_oid headOid{};
    git_object* headObj = nullptr;
    git_tree* headTree = nullptr;
    if (git_reference_name_to_id(&headOid, repo, "HEAD") == 0) {
        char buf[GIT_OID_HEXSZ + 1]{};
        git_oid_tostr(buf, sizeof(buf), &headOid);
        report.headOid = std::string(buf).substr(0, 7);
        if (git_revparse_single(&headObj, repo, "HEAD") == 0 && headObj) {
            git_object_peel(reinterpret_cast<git_object**>(&headTree), headObj, GIT_OBJECT_TREE);
        }
    }

    std::vector<char*> pathPtrs;
    pathPtrs.reserve(cleanPaths.size());
    for (auto& p : cleanPaths) {
        pathPtrs.push_back(const_cast<char*>(p.c_str()));
    }

    git_diff_options opts = GIT_DIFF_OPTIONS_INIT;
    opts.context_lines = 3;
    opts.pathspec.strings = pathPtrs.data();
    opts.pathspec.count = pathPtrs.size();

    // 1. Try diffing from sinceCommitOid (if resolvable) or HEAD against index + working tree
    git_object* sinceObj = nullptr;
    git_tree* sinceTree = nullptr;
    git_tree* baseTree = headTree;
    report.baseLabel = report.headOid.empty() ? "WORKTREE" : ("HEAD (" + report.headOid + ") .. 工作区");

    if (!sinceCommitOid.empty() &&
        git_revparse_single(&sinceObj, repo, sinceCommitOid.c_str()) == 0 &&
        sinceObj &&
        git_object_peel(reinterpret_cast<git_object**>(&sinceTree), sinceObj, GIT_OBJECT_TREE) == 0 &&
        sinceTree) {
        baseTree = sinceTree;
        report.baseLabel = "锚定基线 " + sinceCommitOid + " .. 工作区";
    }

    if (baseTree) {
        git_diff* liveDiff = nullptr;
        if (git_diff_tree_to_workdir_with_index(&liveDiff, repo, baseTree, &opts) == 0 && liveDiff) {
            if (git_diff_num_deltas(liveDiff) > 0) {
                report.fileDiffs = extractPatchReports(liveDiff);
            }
            git_diff_free(liveDiff);
        }
    }

    // 2. Walk recent Git history to collect commits touching these files; if working tree is clean,
    //    also populate fileDiffs from the latest commit that modified any bound file.
    git_revwalk* walk = nullptr;
    if (git_revwalk_new(&walk, repo) == 0 && walk) {
        git_revwalk_sorting(walk, GIT_SORT_TIME);
        if (git_revwalk_push_head(walk) == 0) {
            git_oid oid{};
            int scanned = 0;
            constexpr int kMaxWalkCommits = 150;
            while (scanned < kMaxWalkCommits && git_revwalk_next(&oid, walk) == 0) {
                ++scanned;
                git_commit* commit = nullptr;
                if (git_commit_lookup(&commit, repo, &oid) != 0 || !commit) break;

                git_tree* curTree = nullptr;
                git_tree* parentTree = nullptr;
                git_commit* parent = nullptr;
                if (git_commit_tree(&curTree, commit) == 0 && curTree) {
                    if (git_commit_parentcount(commit) > 0 && git_commit_parent(&parent, commit, 0) == 0) {
                        git_commit_tree(&parentTree, parent);
                    }
                    git_diff* cDiff = nullptr;
                    if (git_diff_tree_to_tree(&cDiff, repo, parentTree, curTree, &opts) == 0 && cDiff) {
                        if (git_diff_num_deltas(cDiff) > 0) {
                            char oidBuf[GIT_OID_HEXSZ + 1]{};
                            git_oid_tostr(oidBuf, sizeof(oidBuf), &oid);
                            const std::string shortOid = std::string(oidBuf).substr(0, 7);
                            const std::string dateStr = formatUtcDate(static_cast<std::time_t>(git_commit_time(commit)));
                            const std::string msg = firstLine(git_commit_message(commit));

                            if (static_cast<int>(report.recentCommits.size()) < std::max(1, maxRecentCommits)) {
                                report.recentCommits.push_back(shortOid + " · " + dateStr + " · " + msg);
                            }

                            if (report.fileDiffs.empty()) {
                                report.fileDiffs = extractPatchReports(cDiff);
                                report.baseLabel = "最近相关提交 " + shortOid + " (" + dateStr + ")";
                            }
                        }
                        git_diff_free(cDiff);
                    }
                }

                if (parentTree) git_tree_free(parentTree);
                if (curTree) git_tree_free(curTree);
                if (parent) git_commit_free(parent);
                git_commit_free(commit);

                if (static_cast<int>(report.recentCommits.size()) >= std::max(1, maxRecentCommits) &&
                    !report.fileDiffs.empty()) {
                    break;
                }
            }
        }
        git_revwalk_free(walk);
    }

    if (sinceTree) git_tree_free(sinceTree);
    if (sinceObj) git_object_free(sinceObj);
    if (headTree) git_tree_free(headTree);
    if (headObj) git_object_free(headObj);
    git_repository_free(repo);

    if (report.fileDiffs.empty()) {
        report.summary = "关联的 " + std::to_string(cleanPaths.size()) +
                         " 个源码文件近期无 Git 变更记录（工作区干净）。";
    } else {
        int totalAdd = 0;
        int totalDel = 0;
        for (const auto& fd : report.fileDiffs) {
            totalAdd += fd.additions;
            totalDel += fd.deletions;
        }
        report.summary = report.baseLabel + " · " +
                         std::to_string(report.fileDiffs.size()) + " 个变更文件 (+" +
                         std::to_string(totalAdd) + " / -" + std::to_string(totalDel) + ")";
    }
    return report;
}

std::vector<ActivityCommit> GitTracker::listRecentActivityCommits(
    const std::string& repoRootPath,
    int daysWindow,
    int maxCommits
) const {
    std::vector<ActivityCommit> commits;
    git_repository* repo = nullptr;
    if (git_repository_open(&repo, repoRootPath.c_str()) != 0 || !repo) {
        return commits;
    }

    const auto cutoff = std::chrono::duration_cast<std::chrono::seconds>(
        (std::chrono::system_clock::now() - std::chrono::hours(24 * std::max(1, daysWindow))).time_since_epoch()
    ).count();

    struct LineCountCtx {
        int additions{0};
        int deletions{0};
    };
    auto countCb = [](const git_diff_delta*, const git_diff_hunk*, const git_diff_line* line, void* payload) -> int {
        if (!line || !payload) return 0;
        auto* ctx = static_cast<LineCountCtx*>(payload);
        if (line->origin == GIT_DIFF_LINE_ADDITION) ++ctx->additions;
        else if (line->origin == GIT_DIFF_LINE_DELETION) ++ctx->deletions;
        return 0;
    };

    git_revwalk* walk = nullptr;
    if (git_revwalk_new(&walk, repo) == 0 && walk) {
        git_revwalk_sorting(walk, GIT_SORT_TIME);
        if (git_revwalk_push_head(walk) == 0) {
            git_oid oid{};
            const int limit = std::max(1, maxCommits);
            while (static_cast<int>(commits.size()) < limit && git_revwalk_next(&oid, walk) == 0) {
                git_commit* commit = nullptr;
                if (git_commit_lookup(&commit, repo, &oid) != 0 || !commit) break;
                const int64_t ts = static_cast<int64_t>(git_commit_time(commit));
                if (ts < cutoff) {
                    git_commit_free(commit);
                    break;
                }

                ActivityCommit item;
                char oidBuf[GIT_OID_HEXSZ + 1]{};
                git_oid_tostr(oidBuf, sizeof(oidBuf), &oid);
                item.shortOid = std::string(oidBuf).substr(0, 7);
                item.timestamp = ts;
                item.dateStr = formatUtcDate(static_cast<std::time_t>(ts));
                item.summary = firstLine(git_commit_message(commit));
                if (const git_signature* sig = git_commit_author(commit); sig && sig->name) {
                    item.author = sig->name;
                }

                git_tree* curTree = nullptr;
                git_tree* parentTree = nullptr;
                git_commit* parent = nullptr;
                if (git_commit_tree(&curTree, commit) == 0 && curTree) {
                    if (git_commit_parentcount(commit) > 0 && git_commit_parent(&parent, commit, 0) == 0) {
                        git_commit_tree(&parentTree, parent);
                    }
                    git_diff* diff = nullptr;
                    if (git_diff_tree_to_tree(&diff, repo, parentTree, curTree, nullptr) == 0 && diff) {
                        const std::size_t deltas = git_diff_num_deltas(diff);
                        std::set<std::string> uniqueFiles;
                        for (std::size_t i = 0; i < deltas; ++i) {
                            const git_diff_delta* d = git_diff_get_delta(diff, i);
                            if (!d) continue;
                            const char* rawPath = d->new_file.path ? d->new_file.path : d->old_file.path;
                            if (rawPath && rawPath[0] != '\0') {
                                uniqueFiles.emplace(rawPath);
                            }
                        }
                        item.changedFiles.assign(uniqueFiles.begin(), uniqueFiles.end());

                        LineCountCtx counts;
                        git_diff_print(diff, GIT_DIFF_FORMAT_PATCH, countCb, &counts);
                        item.additions = counts.additions;
                        item.deletions = counts.deletions;
                        git_diff_free(diff);
                    }
                }

                if (parentTree) git_tree_free(parentTree);
                if (curTree) git_tree_free(curTree);
                if (parent) git_commit_free(parent);
                git_commit_free(commit);

                commits.push_back(std::move(item));
            }
        }
        git_revwalk_free(walk);
    }

    git_repository_free(repo);
    return commits;
}

std::vector<std::string> GitTracker::listWorkingTreeChangedFiles(
    const std::string& repoRootPath
) const {
    std::set<std::string> uniqueChanged;
    git_repository* repo = nullptr;
    if (git_repository_open(&repo, repoRootPath.c_str()) != 0 || !repo) {
        return {};
    }

    git_object* headObj = nullptr;
    git_tree* headTree = nullptr;
    if (git_revparse_single(&headObj, repo, "HEAD") == 0 && headObj) {
        git_object_peel(reinterpret_cast<git_object**>(&headTree), headObj, GIT_OBJECT_TREE);
    }

    if (headTree) {
        git_diff* diff = nullptr;
        if (git_diff_tree_to_workdir_with_index(&diff, repo, headTree, nullptr) == 0 && diff) {
            const std::size_t deltas = git_diff_num_deltas(diff);
            for (std::size_t i = 0; i < deltas; ++i) {
                const git_diff_delta* d = git_diff_get_delta(diff, i);
                if (!d) continue;
                const char* rawPath = d->new_file.path ? d->new_file.path : d->old_file.path;
                if (rawPath && rawPath[0] != '\0') {
                    uniqueChanged.emplace(rawPath);
                }
            }
            git_diff_free(diff);
        }
    }

    if (headTree) git_tree_free(headTree);
    if (headObj) git_object_free(headObj);
    git_repository_free(repo);
    return {uniqueChanged.begin(), uniqueChanged.end()};
}

} // namespace codelabe::engine
