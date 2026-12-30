import { useMemo, useState } from 'react';
import {
  AlertTriangle,
  ArrowUpRight,
  FileOutput,
  FileText,
  GitCommitHorizontal,
  Search,
  X,
} from 'lucide-react';
import type { WorkspaceState } from '../core/models';

type TimelineCategory = 'all' | 'git' | 'doc' | 'drift';

interface TimelineEntry {
  id: string;
  dateStr: string;
  category: 'git' | 'doc' | 'drift';
  title: string;
  subtitle: string;
  meta: string;
  changedFiles?: string[];
  noteId?: string;
  symbolId?: string;
}

interface ActivityTimelinePanelProps {
  state: WorkspaceState;
  filterProjectId: string;
  onOpenNote: (noteId: string) => void;
  onFocusSymbol: (symbolId: string) => void;
  onExportWeeklyReport: (relPath: string, markdown: string) => void;
}

const REFERENCE_DATE = new Date('2026-12-29T00:00:00Z').getTime();

export function ActivityTimelinePanel({
  state,
  filterProjectId,
  onOpenNote,
  onFocusSymbol,
  onExportWeeklyReport,
}: ActivityTimelinePanelProps) {
  const [windowDays, setWindowDays] = useState<number>(30);
  const [category, setCategory] = useState<TimelineCategory>('all');
  const [query, setQuery] = useState('');
  const [exportModalOpen, setExportModalOpen] = useState(false);
  const [exportPath, setExportPath] = useState('开发记录/2026-12-29-迭代小结.md');
  const [exportDraft, setExportDraft] = useState('');

  const targetProjectId =
    filterProjectId === 'ALL' ? state.activeProjectId : filterProjectId;
  const targetProject =
    state.projects.find((p) => p.id === targetProjectId) || state.projects[0];

  const entries = useMemo<TimelineEntry[]>(() => {
    const list: TimelineEntry[] = [];
    const projMatches = (pid: string) =>
      filterProjectId === 'ALL' || pid === filterProjectId;

    // 1. Git commits
    for (const c of state.gitCommits) {
      if (!projMatches(c.projectId)) continue;
      list.push({
        id: `tl-git-${c.id}`,
        dateStr: c.dateStr,
        category: 'git',
        title: c.summary,
        subtitle: `涉及文件：${c.changedFiles.join('、')}`,
        meta: `${c.shortOid} · ${c.author} · +${c.additions}/-${c.deletions}`,
        changedFiles: c.changedFiles,
      });
    }

    // 2. Knowledge base docs
    for (const n of state.notes) {
      if (!projMatches(n.projectId)) continue;
      const dateStr = (n.updatedAt || '2026-12-28').slice(0, 10);
      list.push({
        id: `tl-doc-${n.id}`,
        dateStr,
        category: 'doc',
        title: `更新文档：${n.title}`,
        subtitle: n.mdRelPath,
        meta: n.tags.length > 0 ? n.tags.join(' · ') : 'Markdown Vault',
        noteId: n.id,
      });
    }

    // 3. Doc-Drift alerts
    const symbolMap = new Map(state.symbols.map((s) => [s.id, s]));
    const noteMap = new Map(state.notes.map((n) => [n.id, n]));
    for (const a of state.noteAnchors) {
      if (!a.isDrifted) continue;
      const sym = symbolMap.get(a.symbolId);
      if (!sym || !projMatches(sym.projectId)) continue;
      const note = noteMap.get(a.noteId);
      list.push({
        id: `tl-drift-${a.id}`,
        dateStr: '2026-12-29',
        category: 'drift',
        title: `检测到文档漂移：${a.anchoredQname}`,
        subtitle:
          a.driftSummary ||
          `函数体哈希变化，关联文档：${note?.mdRelPath || a.noteId}`,
        meta: `${a.anchoredCommit} → HEAD`,
        noteId: note?.id,
        symbolId: a.symbolId,
      });
    }

    const q = query.trim().toLowerCase();
    return list
      .filter((item) => {
        if (category !== 'all' && item.category !== category) return false;
        const ts = new Date(`${item.dateStr}T00:00:00Z`).getTime();
        if (!Number.isNaN(ts)) {
          const ageDays = Math.max(0, (REFERENCE_DATE - ts) / 86_400_000);
          if (ageDays > windowDays) return false;
        }
        if (q) {
          return (
            item.title.toLowerCase().includes(q) ||
            item.subtitle.toLowerCase().includes(q) ||
            item.meta.toLowerCase().includes(q)
          );
        }
        return true;
      })
      .sort((a, b) => b.dateStr.localeCompare(a.dateStr));
  }, [
    category,
    filterProjectId,
    query,
    state.gitCommits,
    state.noteAnchors,
    state.notes,
    state.symbols,
    windowDays,
  ]);

  const groupedByDate = useMemo(() => {
    const map = new Map<string, TimelineEntry[]>();
    for (const item of entries) {
      if (!map.has(item.dateStr)) map.set(item.dateStr, []);
      map.get(item.dateStr)!.push(item);
    }
    return Array.from(map.entries()).sort((a, b) => b[0].localeCompare(a[0]));
  }, [entries]);

  const buildWeeklySummaryMarkdown = () => {
    const touchedFiles = Array.from(
      new Set(entries.flatMap((e) => e.changedFiles || []))
    );
    const gitEntries = entries.filter((e) => e.category === 'git');
    const docEntries = entries.filter((e) => e.category === 'doc');
    const driftEntries = entries.filter((e) => e.category === 'drift');

    const lines: string[] = [];
    if (touchedFiles.length > 0) {
      lines.push('---');
      lines.push('bind_files:');
      for (const f of touchedFiles.slice(0, 8)) {
        lines.push(`  - ${f}`);
      }
      lines.push('---', '');
    }

    lines.push(`# ${targetProject.name} 近 ${windowDays} 天迭代小结（2026-12-29）`, '');
    lines.push(
      `- 统计范围：近 ${windowDays} 天 · Git 提交 ${gitEntries.length} 条 · 知识库更新 ${docEntries.length} 篇 · 漂移提醒 ${driftEntries.length} 项`,
      ''
    );

    lines.push('## 一、代码演进与提交', '');
    if (gitEntries.length === 0) {
      lines.push('- 本周期无新增 Git 提交记录。');
    } else {
      for (const g of gitEntries) {
        lines.push(`- [${g.dateStr}] ${g.title}（${g.meta}）`);
      }
    }

    lines.push('', '## 二、知识库与文档更新', '');
    if (docEntries.length === 0) {
      lines.push('- 本周期无文档更新。');
    } else {
      for (const d of docEntries) {
        lines.push(`- [${d.dateStr}] ${d.title} — \`${d.subtitle}\``);
      }
    }

    lines.push('', '## 三、待闭环风险（文档漂移）', '');
    if (driftEntries.length === 0) {
      lines.push('- 全部文档与代码语义锚点保持同步。');
    } else {
      for (const dr of driftEntries) {
        lines.push(`- ${dr.title}：${dr.subtitle}`);
      }
    }

    return lines.join('\n');
  };

  const handleOpenExport = () => {
    setExportDraft(buildWeeklySummaryMarkdown());
    setExportModalOpen(true);
  };

  return (
    <div
      data-testid="activity-timeline"
      className="bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl overflow-hidden"
    >
      {/* Toolbar */}
      <div className="px-5 py-3.5 border-b border-slate-200 dark:border-slate-800 flex flex-wrap items-center justify-between gap-3">
        <div className="flex items-center flex-wrap gap-2.5">
          <div className="relative w-56">
            <Search
              aria-hidden="true"
              className="w-3.5 h-3.5 text-slate-400 absolute left-3 top-1/2 -translate-y-1/2 pointer-events-none"
            />
            <input
              type="search"
              value={query}
              onChange={(e) => setQuery(e.target.value)}
              placeholder="检索提交、文档或漂移..."
              aria-label="筛选时间线动态"
              className="w-full pl-8 pr-3 py-1.5 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
            />
          </div>

          <select
            aria-label="时间窗口"
            value={windowDays}
            onChange={(e) => setWindowDays(Number(e.target.value))}
            className="px-2.5 py-1.5 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-800 dark:text-slate-200 cursor-pointer"
          >
            <option value={7}>最近 7 天</option>
            <option value={14}>最近 14 天</option>
            <option value={30}>最近 30 天</option>
            <option value={90}>最近 90 天</option>
          </select>

          <div
            role="group"
            aria-label="动态类型筛选"
            className="flex items-center gap-0.5 p-0.5 bg-slate-100 dark:bg-slate-800 rounded-lg"
          >
            {(
              [
                { id: 'all', label: '全部' },
                { id: 'git', label: 'Git 提交' },
                { id: 'doc', label: '知识库' },
                { id: 'drift', label: '文档漂移' },
              ] as Array<{ id: TimelineCategory; label: string }>
            ).map((opt) => (
              <button
                key={opt.id}
                type="button"
                onClick={() => setCategory(opt.id)}
                className={`px-2.5 py-1 text-xs font-medium rounded-md whitespace-nowrap transition-colors cursor-pointer ${
                  category === opt.id
                    ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                    : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
                }`}
              >
                {opt.label}
              </button>
            ))}
          </div>
        </div>

        <button
          type="button"
          onClick={handleOpenExport}
          className="px-3.5 py-1.5 text-xs font-semibold rounded-lg bg-blue-600 hover:bg-blue-700 text-white transition-colors inline-flex items-center gap-1.5 whitespace-nowrap cursor-pointer"
        >
          <FileOutput className="w-3.5 h-3.5" />
          导出周报 / 迭代小结
        </button>
      </div>

      {/* Date-grouped Timeline Feed */}
      {groupedByDate.length === 0 ? (
        <div className="p-10 text-center text-sm text-slate-500 dark:text-slate-400">
          所选时间窗口与筛选条件下暂无项目动态记录。
        </div>
      ) : (
        <div className="p-5 space-y-6">
          {groupedByDate.map(([dateStr, items]) => (
            <section key={dateStr} aria-label={`${dateStr} 项目动态`}>
              <div className="flex items-center gap-3 mb-3">
                <h2 className="text-xs font-bold font-mono tabular-nums text-slate-900 dark:text-slate-100">
                  {dateStr}
                </h2>
                <div className="flex-1 h-px bg-slate-200 dark:bg-slate-800" />
                <span className="text-[11px] font-mono tabular-nums text-slate-400">
                  {items.length} 条动态
                </span>
              </div>

              <div className="space-y-2.5 pl-4 border-l border-slate-200 dark:border-slate-800">
                {items.map((item) => {
                  const Icon =
                    item.category === 'git'
                      ? GitCommitHorizontal
                      : item.category === 'doc'
                      ? FileText
                      : AlertTriangle;
                  const iconColor =
                    item.category === 'git'
                      ? 'text-blue-600 dark:text-blue-400'
                      : item.category === 'doc'
                      ? 'text-emerald-600 dark:text-emerald-400'
                      : 'text-amber-600 dark:text-amber-400';
                  const typeLabel =
                    item.category === 'git'
                      ? 'Git 提交'
                      : item.category === 'doc'
                      ? '知识库'
                      : '漂移提醒';

                  return (
                    <div
                      key={item.id}
                      className="p-3.5 rounded-xl border border-slate-200 dark:border-slate-800 bg-slate-50/60 dark:bg-slate-950/60 flex items-start justify-between gap-3"
                    >
                      <div className="flex items-start gap-2.5 min-w-0">
                        <Icon className={`w-4 h-4 mt-0.5 shrink-0 ${iconColor}`} />
                        <div className="min-w-0 space-y-1">
                          <div className="flex items-center gap-2 flex-wrap">
                            <span className={`text-[11px] font-semibold ${iconColor}`}>
                              {typeLabel}
                            </span>
                            <span className="text-xs font-semibold text-slate-900 dark:text-slate-100">
                              {item.title}
                            </span>
                          </div>
                          <div className="text-xs text-slate-600 dark:text-slate-400 font-mono break-all">
                            {item.subtitle}
                          </div>
                          <div className="text-[11px] text-slate-400 font-mono tabular-nums">
                            {item.meta}
                          </div>
                        </div>
                      </div>

                      <div className="shrink-0">
                        {item.noteId ? (
                          <button
                            type="button"
                            onClick={() => onOpenNote(item.noteId!)}
                            className="px-2.5 py-1 text-[11px] font-medium rounded-md border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-200 hover:border-blue-500 hover:text-blue-600 dark:hover:text-blue-400 inline-flex items-center gap-1 whitespace-nowrap cursor-pointer"
                          >
                            打开文档
                            <ArrowUpRight className="w-3 h-3" />
                          </button>
                        ) : item.symbolId ? (
                          <button
                            type="button"
                            onClick={() => onFocusSymbol(item.symbolId!)}
                            className="px-2.5 py-1 text-[11px] font-medium rounded-md border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-200 hover:border-blue-500 hover:text-blue-600 dark:hover:text-blue-400 inline-flex items-center gap-1 whitespace-nowrap cursor-pointer"
                          >
                            定位符号
                            <ArrowUpRight className="w-3 h-3" />
                          </button>
                        ) : null}
                      </div>
                    </div>
                  );
                })}
              </div>
            </section>
          ))}
        </div>
      )}

      {/* Weekly Report Export Modal */}
      {exportModalOpen && (
        <div className="fixed inset-0 z-50 flex items-center justify-center p-4 bg-slate-950/45">
          <div
            role="dialog"
            aria-modal="true"
            aria-labelledby="export-weekly-title"
            className="w-full max-w-xl bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-2xl shadow-2xl overflow-hidden flex flex-col"
          >
            <div className="px-5 py-3.5 border-b border-slate-200 dark:border-slate-800 flex items-center justify-between">
              <h3
                id="export-weekly-title"
                className="text-sm font-bold text-slate-900 dark:text-slate-100"
              >
                导出周报 / 迭代小结至知识库
              </h3>
              <button
                type="button"
                onClick={() => setExportModalOpen(false)}
                aria-label="关闭周报导出弹窗"
                className="p-1 text-slate-400 hover:text-slate-700 dark:hover:text-slate-200 cursor-pointer"
              >
                <X className="w-4 h-4" />
              </button>
            </div>

            <div className="p-5 space-y-3">
              <div className="space-y-1">
                <label
                  htmlFor="weekly-export-path"
                  className="text-xs font-medium text-slate-600 dark:text-slate-400"
                >
                  目标 Markdown 路径（自动写入 doc/ 知识库并绑定涉及源码文件）
                </label>
                <input
                  id="weekly-export-path"
                  type="text"
                  value={exportPath}
                  onChange={(e) => setExportPath(e.target.value)}
                  className="w-full px-3 py-2 text-xs font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                />
              </div>

              <div className="space-y-1">
                <label
                  htmlFor="weekly-export-content"
                  className="text-xs font-medium text-slate-600 dark:text-slate-400"
                >
                  生成内容预览（可编辑）
                </label>
                <textarea
                  id="weekly-export-content"
                  rows={12}
                  value={exportDraft}
                  onChange={(e) => setExportDraft(e.target.value)}
                  className="w-full p-3 text-xs font-mono leading-relaxed bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                />
              </div>
            </div>

            <div className="px-5 py-3.5 border-t border-slate-200 dark:border-slate-800 bg-slate-50 dark:bg-slate-950 flex justify-end gap-2">
              <button
                type="button"
                onClick={() => setExportModalOpen(false)}
                className="px-3 py-1.5 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-200 hover:bg-white dark:hover:bg-slate-900 cursor-pointer"
              >
                取消
              </button>
              <button
                type="button"
                onClick={() => {
                  const cleaned = exportPath.trim() || '开发记录/2026-12-29-迭代小结.md';
                  const finalPath = cleaned.endsWith('.md') ? cleaned : `${cleaned}.md`;
                  onExportWeeklyReport(finalPath, exportDraft);
                  setExportModalOpen(false);
                }}
                className="px-3.5 py-1.5 text-xs font-semibold rounded-lg bg-blue-600 hover:bg-blue-700 text-white cursor-pointer"
              >
                确认写入知识库
              </button>
            </div>
          </div>
        </div>
      )}
    </div>
  );
}
