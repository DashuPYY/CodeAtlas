#include "engine/ReleaseChecklistEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace codelabe::engine {

namespace {

std::string todayIsoDate() {
    const std::time_t now = std::time(nullptr);
    std::tm tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &now);
#else
    localtime_r(&now, &tmBuf);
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

} // namespace

const char* ReleaseChecklistEngine::severityToString(ChecklistSeverity severity) noexcept {
    switch (severity) {
        case ChecklistSeverity::Pass:
            return "PASS";
        case ChecklistSeverity::Warning:
            return "WARNING";
        case ChecklistSeverity::Error:
            return "ERROR";
    }
    return "PASS";
}

ChecklistReport ReleaseChecklistEngine::evaluate(const ChecklistInput& input) {
    ChecklistReport report;
    report.projectName = input.projectName;
    report.checkedAtDate = input.checkedAtDate.empty() ? todayIsoDate() : input.checkedAtDate;

    std::unordered_map<int64_t, std::string> notePathById;
    for (const auto& n : input.notes) {
        notePathById[n.id] = n.mdRelPath;
    }

    // 1. Doc-Drift audit
    int driftIssues = 0;
    for (const auto& anchor : input.anchors) {
        if (!anchor.isDrifted) continue;
        ++driftIssues;
        const bool deleted = anchor.driftSummary.find("删除") != std::string::npos ||
                             anchor.driftSummary.find("deleted") != std::string::npos;
        ChecklistFinding f;
        f.severity = deleted ? ChecklistSeverity::Error : ChecklistSeverity::Warning;
        f.category = "doc_drift";
        f.title = (deleted ? "文档锚定符号已删除: " : "文档内容可能过期: ") + anchor.anchoredQname;
        f.detail = anchor.driftSummary.empty()
            ? "代码语义哈希与文档锚定基线不一致，请核对并更新文档。"
            : anchor.driftSummary;
        if (auto it = notePathById.find(anchor.noteId); it != notePathById.end()) {
            f.targetNotePath = it->second;
            f.detail += " (文档: " + it->second + ")";
        }
        f.targetSymbolQname = anchor.anchoredQname;
        report.findings.push_back(std::move(f));
    }
    if (driftIssues == 0) {
        report.findings.push_back({
            ChecklistSeverity::Pass,
            "doc_drift",
            "知识库文档与代码锚点全部同步",
            "未发现过期的函数/类 AST 哈希偏差。",
            "", "", ""
        });
    }

    // 2. High temporal-coupling missed co-change check
    std::unordered_set<std::string> changedSet(
        input.recentChangedFiles.begin(),
        input.recentChangedFiles.end()
    );
    int couplingWarnings = 0;
    std::set<std::pair<std::string, std::string>> reportedPairs;
    for (const auto& pair : input.couplingPairs) {
        const bool aChanged = changedSet.contains(pair.fileA);
        const bool bChanged = changedSet.contains(pair.fileB);
        if (aChanged == bChanged) continue; // Both changed or neither changed

        const std::string& touched = aChanged ? pair.fileA : pair.fileB;
        const std::string& missing = aChanged ? pair.fileB : pair.fileA;
        if (!reportedPairs.insert({touched, missing}).second) continue;

        ++couplingWarnings;
        const int pct = static_cast<int>(std::round(pair.couplingWeight * 100.0));
        report.findings.push_back({
            ChecklistSeverity::Warning,
            "coupling",
            "高耦合文件可能漏改: " + missing,
            "已修改 `" + touched + "`，但其与 `" + missing + "` 历史共变 " +
                std::to_string(pair.coChangeCount) + " 次 (" + std::to_string(pct) +
                "%)，请确认是否需同步更新。",
            "",
            missing,
            ""
        });
    }
    if (couplingWarnings == 0) {
        report.findings.push_back({
            ChecklistSeverity::Pass,
            "coupling",
            "高耦合文件同步检查通过",
            changedSet.empty()
                ? "当前工作区无待检改动文件。"
                : "本次修改涉及的 " + std::to_string(changedSet.size()) + " 个文件未发现遗漏共变伙伴。",
            "", "", ""
        });
    }

    // 3. Milestone unfinished tasks & FS dependency schedule conflicts
    std::unordered_map<int64_t, const core::TaskItem*> taskById;
    for (const auto& t : input.tasks) {
        taskById[t.id] = &t;
    }

    int taskIssues = 0;
    for (const auto& t : input.tasks) {
        if (t.status == "DONE") continue;
        if (!t.gitTag.empty()) {
            ++taskIssues;
            report.findings.push_back({
                ChecklistSeverity::Warning,
                "milestone",
                "里程碑任务尚未完成: " + t.title,
                "关联 Tag `" + t.gitTag + "` · 当前状态 " + t.status +
                    " (" + std::to_string(t.progress) + "%)" +
                    (t.dueDate.empty() ? "" : " · 截止 " + t.dueDate),
                "", "", ""
            });
        }
    }

    for (const auto& dep : input.dependencies) {
        if (dep.depType != "FS") continue;
        auto predIt = taskById.find(dep.predecessorId);
        auto succIt = taskById.find(dep.successorId);
        if (predIt == taskById.end() || succIt == taskById.end()) continue;
        const auto* pred = predIt->second;
        const auto* succ = succIt->second;
        if (pred->dueDate.empty() || succ->startDate.empty()) continue;
        if (succ->startDate < pred->dueDate) {
            ++taskIssues;
            report.findings.push_back({
                ChecklistSeverity::Error,
                "milestone",
                "甘特图 FS 依赖冲突: " + succ->title,
                "后置任务开始日期 (" + succ->startDate + ") 早于前置任务「" +
                    pred->title + "」截止日期 (" + pred->dueDate + ")。",
                "", "", ""
            });
        }
    }
    if (taskIssues == 0) {
        report.findings.push_back({
            ChecklistSeverity::Pass,
            "milestone",
            "里程碑与排期依赖检查通过",
            "未发现阻塞里程碑的未完成任务或 FS 排期冲突。",
            "", "", ""
        });
    }

    // 4. Unarchived inbox crash/bug items
    int inboxWarnings = 0;
    for (const auto& item : input.inboxItems) {
        if (item.isArchived) continue;
        if (item.itemType == "asan" || item.itemType == "crash" || item.itemType == "bug") {
            ++inboxWarnings;
            report.findings.push_back({
                ChecklistSeverity::Warning,
                "inbox",
                "收集箱存在未闭环异常线索: " + item.title,
                "类型 [" + item.itemType + "] 尚未归档处理，发版或交接前请确认是否已修复。",
                "", "", ""
            });
        }
    }
    if (inboxWarnings == 0) {
        report.findings.push_back({
            ChecklistSeverity::Pass,
            "inbox",
            "案头收集箱无遗留高优异常",
            "未发现未归档的崩溃 (ASan) 或 Bug 线索。",
            "", "", ""
        });
    }

    int score = 100;
    for (const auto& f : report.findings) {
        if (f.severity == ChecklistSeverity::Pass) {
            ++report.passCount;
        } else if (f.severity == ChecklistSeverity::Warning) {
            ++report.warningCount;
            score -= 8;
        } else {
            ++report.errorCount;
            score -= 20;
        }
    }
    report.healthScore = std::clamp(score, 0, 100);
    return report;
}

ChecklistReport ReleaseChecklistEngine::runForProject(
    int64_t projectId,
    storage::GraphDao& dao,
    const GitTracker& git
) {
    ChecklistInput input;
    const auto proj = dao.findProjectById(projectId);
    input.projectName = proj ? proj->name : "Repository";
    input.notes = dao.listNotes(projectId);
    input.anchors = dao.listAnchorsForProject(projectId);
    input.tasks = dao.listTasks(projectId);
    input.dependencies = dao.listTaskDependencies(projectId);

    for (const auto& item : dao.listInboxItems(false)) {
        if (!item.suggestedProjId.has_value() || *item.suggestedProjId == projectId) {
            input.inboxItems.push_back(item);
        }
    }

    if (proj && !proj->repoRootPath.empty()) {
        input.recentChangedFiles = git.listWorkingTreeChangedFiles(proj->repoRootPath);
        if (input.recentChangedFiles.empty()) {
            const auto latest = git.listRecentActivityCommits(proj->repoRootPath, 30, 1);
            if (!latest.empty()) {
                input.recentChangedFiles = latest.front().changedFiles;
            }
        }
        input.couplingPairs = git.computeTemporalCoupling(proj->repoRootPath, 90, 0.55);
    }

    return evaluate(input);
}

std::string ReleaseChecklistEngine::renderMarkdownReport(const ChecklistReport& report) {
    std::string md;
    md += "# 发布 / 交接前巡检报告（" + report.checkedAtDate + "）\n\n";
    md += "- 项目：**" + report.projectName + "**\n";
    md += "- 健康度评分：**" + std::to_string(report.healthScore) + " / 100**\n";
    md += "- 统计：通过 " + std::to_string(report.passCount) +
          " · 警告 " + std::to_string(report.warningCount) +
          " · 阻断 " + std::to_string(report.errorCount) + "\n\n";

    md += "## 巡检明细\n\n";
    for (const auto& f : report.findings) {
        std::string badge = "[通过]";
        if (f.severity == ChecklistSeverity::Warning) badge = "[警告]";
        else if (f.severity == ChecklistSeverity::Error) badge = "[阻断]";

        md += "- " + badge + " **" + f.title + "**\n";
        if (!f.detail.empty()) {
            md += "  - " + f.detail + "\n";
        }
    }
    md += "\n";
    return md;
}

} // namespace codelabe::engine
