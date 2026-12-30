import { detectGanttConflicts } from './ganttEngine';
import {
  evaluateArchitectureRedlines,
  evaluateVerificationShields,
} from './knowledgeEngine';
import type {
  CanvasNode,
  Note,
  SymbolEdge,
  SymbolItem,
  WorkspaceState,
} from './models';

export type ChecklistSeverity = 'pass' | 'warning' | 'error';

export interface ChecklistFinding {
  id: string;
  severity: ChecklistSeverity;
  category: 'doc_drift' | 'redline' | 'verification' | 'coupling' | 'milestone' | 'inbox';
  title: string;
  detail: string;
  targetNoteId?: string;
  targetSymbolId?: string;
  targetFilePath?: string;
}

export interface ChecklistReport {
  projectId: string;
  projectName: string;
  checkedAtDate: string;
  passCount: number;
  warningCount: number;
  errorCount: number;
  healthScore: number;
  findings: ChecklistFinding[];
}

export interface ExtractedDocBindings {
  codeAnchors: string[];
  boundFiles: string[];
  boundSymbols: string[];
}

/**
 * Pure TypeScript mirror of desktop C++20 VaultManager::extractBindings:
 * parses YAML frontmatter bind_files/bind_symbols, code:// links, markdown links,
 * and inline backticks while ignoring fenced code blocks.
 */
export function extractDocBindings(markdown: string): ExtractedDocBindings {
  const codeAnchors = new Set<string>();
  const boundFiles = new Set<string>();
  const boundSymbols = new Set<string>();

  let body = markdown;
  const fmMatch = markdown.match(/^---\r?\n([\s\S]*?)\r?\n---\r?\n?/);
  if (fmMatch) {
    const fm = fmMatch[1];
    body = markdown.slice(fmMatch[0].length);
    const lines = fm.split(/\r?\n/);
    let section: 'files' | 'symbols' | null = null;
    for (const rawLine of lines) {
      const trimmed = rawLine.trim();
      if (trimmed.startsWith('bind_files:')) {
        section = 'files';
        const inline = trimmed.slice('bind_files:'.length).trim();
        if (inline.startsWith('[') && inline.endsWith(']')) {
          inline
            .slice(1, -1)
            .split(',')
            .map((s) => s.trim().replace(/^['"]|['"]$/g, ''))
            .filter(Boolean)
            .forEach((f) => boundFiles.add(f));
        }
        continue;
      }
      if (trimmed.startsWith('bind_symbols:')) {
        section = 'symbols';
        const inline = trimmed.slice('bind_symbols:'.length).trim();
        if (inline.startsWith('[') && inline.endsWith(']')) {
          inline
            .slice(1, -1)
            .split(',')
            .map((s) => s.trim().replace(/^['"]|['"]$/g, ''))
            .filter(Boolean)
            .forEach((s) => boundSymbols.add(s));
        }
        continue;
      }
      if (trimmed.startsWith('- ') && section) {
        const val = trimmed.slice(2).trim().replace(/^['"]|['"]$/g, '');
        if (val) {
          if (section === 'files') boundFiles.add(val);
          else boundSymbols.add(val);
        }
      } else if (/^[A-Za-z0-9_-]+:/.test(trimmed)) {
        section = null;
      }
    }
  }

  // Strip fenced code blocks before scanning inline prose
  const prose = body.replace(/```[\s\S]*?```/g, '');

  for (const m of prose.matchAll(/code:\/\/([A-Za-z0-9_:.<>/-]+)/g)) {
    const cleaned = m[1].replace(/[.,;:!?]+$/, '');
    if (cleaned) codeAnchors.add(cleaned);
  }

  for (const m of prose.matchAll(/`([^`\n]+)`/g)) {
    const token = m[1].trim();
    if (!token || token.includes(' ')) continue;
    if (/\.(cpp|cc|cxx|h|hpp|ts|tsx|cmake|sql)$/i.test(token) || token === 'CMakeLists.txt') {
      boundFiles.add(token);
    } else if (/^[A-Za-z_][A-Za-z0-9_:]*$/.test(token) && (token.includes('::') || token.length >= 6)) {
      boundSymbols.add(token);
    }
  }

  return {
    codeAnchors: Array.from(codeAnchors),
    boundFiles: Array.from(boundFiles),
    boundSymbols: Array.from(boundSymbols),
  };
}

/**
 * Resolve all canvas node IDs, symbol IDs, and source file paths scoped to a Markdown note.
 */
export function resolveDocScope(
  note: Note | undefined,
  state: WorkspaceState
): {
  nodeIds: string[];
  symbolIds: string[];
  filePaths: string[];
} {
  if (!note) return { nodeIds: [], symbolIds: [], filePaths: [] };

  const projectSymbols = state.symbols.filter((s) => s.projectId === note.projectId);
  const projectFiles = state.sourceFiles.filter((f) => f.projectId === note.projectId);
  const projectNodes = state.canvasNodes.filter((n) => n.projectId === note.projectId);
  const fileById = new Map(projectFiles.map((f) => [f.id, f]));

  const bindings = extractDocBindings(note.content);
  const matchedSymbolIds = new Set<string>();
  const matchedFilePaths = new Set<string>();

  // 1. Existing DB note_anchors
  for (const a of state.noteAnchors) {
    if (a.noteId !== note.id) continue;
    if (a.symbolId) matchedSymbolIds.add(a.symbolId);
    const f = fileById.get(a.fileId);
    if (f) matchedFilePaths.add(f.relPath);
  }

  // 2. Explicit code:// & boundSymbols
  const symbolTokens = [...bindings.codeAnchors, ...bindings.boundSymbols];
  for (const sym of projectSymbols) {
    if (
      symbolTokens.some(
        (tok) =>
          sym.qualifiedName === tok ||
          sym.shortName === tok ||
          sym.qualifiedName.endsWith(`::${tok}`)
      )
    ) {
      matchedSymbolIds.add(sym.id);
      const f = fileById.get(sym.fileId);
      if (f) matchedFilePaths.add(f.relPath);
    }
  }

  // 3. Explicit boundFiles
  for (const file of projectFiles) {
    if (
      bindings.boundFiles.some(
        (bf) => file.relPath === bf || file.relPath.endsWith(`/${bf}`) || file.relPath.endsWith(bf)
      )
    ) {
      matchedFilePaths.add(file.relPath);
      for (const sym of projectSymbols) {
        if (sym.fileId === file.id) matchedSymbolIds.add(sym.id);
      }
    }
  }

  const matchedNodeIds = new Set<string>();
  for (const node of projectNodes) {
    if (node.targetSymbolId && matchedSymbolIds.has(node.targetSymbolId)) {
      matchedNodeIds.add(node.id);
    } else if (node.noteId === note.id) {
      matchedNodeIds.add(node.id);
    }
  }

  return {
    nodeIds: Array.from(matchedNodeIds),
    symbolIds: Array.from(matchedSymbolIds),
    filePaths: Array.from(matchedFilePaths),
  };
}

/**
 * Pure TypeScript mirror of desktop C++20 ClusterEngine::computeAutoLayout:
 * layered left-to-right DAG layout grouped by cluster with guaranteed zero overlap.
 */
export function computeAutoLayout(
  nodes: CanvasNode[],
  symbols: SymbolItem[],
  edges: SymbolEdge[],
  opts: { colGap?: number; rowGap?: number; originX?: number; originY?: number } = {}
): Record<string, { posX: number; posY: number }> {
  const colGap = opts.colGap ?? 310;
  const rowGap = opts.rowGap ?? 185;
  const originX = opts.originX ?? 60;
  const originY = opts.originY ?? 64;

  const symIds = new Set(symbols.map((s) => s.id));
  const outAdj = new Map<string, string[]>();
  const inDeg = new Map<string, number>();
  for (const s of symbols) {
    outAdj.set(s.id, []);
    inDeg.set(s.id, 0);
  }

  for (const e of edges) {
    if (e.edgeKind === 'TEMPORAL_COUPLE') continue;
    if (!symIds.has(e.srcSymbolId) || !symIds.has(e.dstSymbolId)) continue;
    if (e.srcSymbolId === e.dstSymbolId) continue;
    outAdj.get(e.srcSymbolId)!.push(e.dstSymbolId);
    inDeg.set(e.dstSymbolId, (inDeg.get(e.dstSymbolId) ?? 0) + 1);
  }

  // Kahn's topological longest-path ranking
  const rank = new Map<string, number>();
  const queue: string[] = [];
  for (const [id, deg] of inDeg.entries()) {
    if (deg === 0) {
      queue.push(id);
      rank.set(id, 0);
    }
  }

  while (queue.length > 0) {
    const u = queue.shift()!;
    const uRank = rank.get(u) ?? 0;
    for (const v of outAdj.get(u) ?? []) {
      rank.set(v, Math.max(rank.get(v) ?? 0, uRank + 1));
      const nextDeg = (inDeg.get(v) ?? 1) - 1;
      inDeg.set(v, nextDeg);
      if (nextDeg === 0) queue.push(v);
    }
  }

  let maxRank = 0;
  for (const s of symbols) {
    const r = rank.get(s.id) ?? 0;
    rank.set(s.id, r);
    if (r > maxRank) maxRank = r;
  }

  // Bucket nodes by column (DAG rank for symbols, rightmost column for sticky/review cards)
  const columns = new Map<number, CanvasNode[]>();
  for (const node of nodes) {
    const col =
      node.targetSymbolId && rank.has(node.targetSymbolId)
        ? rank.get(node.targetSymbolId)!
        : maxRank + 1;
    if (!columns.has(col)) columns.set(col, []);
    columns.get(col)!.push(node);
  }

  const result: Record<string, { posX: number; posY: number }> = {};
  const sortedCols = Array.from(columns.keys()).sort((a, b) => a - b);

  sortedCols.forEach((colKey, colIndex) => {
    const bucket = columns.get(colKey)!;
    bucket.sort((a, b) => {
      if (a.clusterId !== b.clusterId) return a.clusterId - b.clusterId;
      return a.title.localeCompare(b.title);
    });
    bucket.forEach((node, rowIdx) => {
      result[node.id] = {
        posX: originX + colIndex * colGap,
        posY: originY + rowIdx * rowGap,
      };
    });
  });

  return result;
}

/**
 * Pure TypeScript mirror of desktop C++20 ReleaseChecklistEngine::evaluate:
 * checks Doc-Drift, missed temporal-coupling co-changes, milestone blockers / FS conflicts,
 * and unarchived crash/ASan inbox items.
 */
export function evaluateReleaseChecklist(
  state: WorkspaceState,
  projectId: string,
  checkedAtDate = '2026-12-29'
): ChecklistReport {
  const project = state.projects.find((p) => p.id === projectId) || state.projects[0];
  const projectSymbols = state.symbols.filter((s) => s.projectId === projectId);
  const projectSymbolIds = new Set(projectSymbols.map((s) => s.id));
  const symbolById = new Map(projectSymbols.map((s) => [s.id, s]));
  const projectFiles = state.sourceFiles.filter((f) => f.projectId === projectId);
  const fileById = new Map(projectFiles.map((f) => [f.id, f]));
  const projectNotes = state.notes.filter((n) => n.projectId === projectId);
  const noteById = new Map(projectNotes.map((n) => [n.id, n]));
  const projectTasks = state.tasks.filter((t) => t.projectId === projectId);
  const projectEdges = state.symbolEdges.filter((e) => e.projectId === projectId);

  const findings: ChecklistFinding[] = [];

  // 1. Doc-Drift audit
  let driftCount = 0;
  for (const anchor of state.noteAnchors) {
    if (!anchor.isDrifted || !projectSymbolIds.has(anchor.symbolId)) continue;
    driftCount += 1;
    const deleted =
      (anchor.driftSummary || '').includes('删除') ||
      (anchor.driftSummary || '').toLowerCase().includes('deleted');
    const note = noteById.get(anchor.noteId);
    findings.push({
      id: `drift-${anchor.id}`,
      severity: deleted ? 'error' : 'warning',
      category: 'doc_drift',
      title: `${deleted ? '文档锚定符号已删除' : '文档内容可能过期'}：${anchor.anchoredQname}`,
      detail: `${anchor.driftSummary || '代码 body_hash 与文档基线不一致'}${note ? `（文档：${note.mdRelPath}）` : ''}`,
      targetNoteId: note?.id,
      targetSymbolId: anchor.symbolId,
    });
  }
  if (driftCount === 0) {
    findings.push({
      id: 'pass-doc-drift',
      severity: 'pass',
      category: 'doc_drift',
      title: '知识库文档与代码锚点全部同步',
      detail: '未发现过期的函数或类 AST 语义哈希偏差。',
    });
  }

  // 1b. Executable Architecture Redlines check
  const redlineEval = evaluateArchitectureRedlines(state, projectId);
  if (redlineEval.violations.length > 0) {
    for (const v of redlineEval.violations) {
      findings.push({
        id: `redline-${v.id}`,
        severity: 'error',
        category: 'redline',
        title: `架构红线越界 (${v.ruleText})：${v.srcQname.split('::').slice(-2).join('::')}`,
        detail: `${v.srcQname} -> ${v.dstQname} 违反 ${v.sourceNotePath}（${v.rationale}）`,
        targetNoteId: v.sourceNoteId,
        targetSymbolId: v.srcSymbolId,
      });
    }
  } else if (redlineEval.rules.length > 0) {
    findings.push({
      id: 'pass-redline',
      severity: 'pass',
      category: 'redline',
      title: `架构红线校验通过（${redlineEval.rules.length} 条约束）`,
      detail: '未发现违反 BOUNDARY / Constraint 声明的跨层依赖。',
    });
  }

  // 1c. Verification Shield Breach check
  const shields = Object.values(evaluateVerificationShields(state, projectId));
  const breachedShields = shields.filter((s) => s.status === 'breached');
  if (breachedShields.length > 0) {
    for (const b of breachedShields) {
      const sym = symbolById.get(b.symbolId);
      findings.push({
        id: `verify-breach-${b.symbolId}`,
        severity: 'warning',
        category: 'verification',
        title: `验证绿盾已被击穿：${sym?.shortName || b.symbolId}`,
        detail: `关联验证记录「${b.noteTitles.join('、')}」因底层函数体改动失效（${b.breachReason || '需重新实测'}）。`,
        targetNoteId: b.noteIds[0],
        targetSymbolId: b.symbolId,
      });
    }
  } else if (shields.length > 0) {
    findings.push({
      id: 'pass-verification',
      severity: 'pass',
      category: 'verification',
      title: `实测验证绿盾完整（${shields.length} 个核心符号）`,
      detail: '所有受验证记录覆盖的符号均与锚定哈希一致。',
    });
  }

  // 2. High temporal-coupling missed co-change check
  const changedFiles = new Set(state.workingTreeFiles[projectId] || []);
  let couplingWarnings = 0;
  const seenPairs = new Set<string>();
  for (const edge of projectEdges) {
    if (edge.edgeKind !== 'TEMPORAL_COUPLE' || edge.weight < 0.5) continue;
    const srcSym = symbolById.get(edge.srcSymbolId);
    const dstSym = symbolById.get(edge.dstSymbolId);
    if (!srcSym || !dstSym) continue;
    const fileA = fileById.get(srcSym.fileId)?.relPath;
    const fileB = fileById.get(dstSym.fileId)?.relPath;
    if (!fileA || !fileB || fileA === fileB) continue;

    const aChanged = changedFiles.has(fileA);
    const bChanged = changedFiles.has(fileB);
    if (aChanged === bChanged) continue;

    const touched = aChanged ? fileA : fileB;
    const missing = aChanged ? fileB : fileA;
    const missingSym = aChanged ? dstSym : srcSym;
    const key = `${touched}|${missing}`;
    if (seenPairs.has(key)) continue;
    seenPairs.add(key);

    couplingWarnings += 1;
    findings.push({
      id: `coupling-${edge.id}`,
      severity: 'warning',
      category: 'coupling',
      title: `高耦合文件可能漏改：${missing}`,
      detail: `工作区已改动 ${touched}，但其与 ${missing} 历史共变耦合度达 ${Math.round(edge.weight * 100)}%，建议核对是否需同步更新。`,
      targetSymbolId: missingSym.id,
      targetFilePath: missing,
    });
  }
  if (couplingWarnings === 0) {
    findings.push({
      id: 'pass-coupling',
      severity: 'pass',
      category: 'coupling',
      title: '高耦合文件同步检查通过',
      detail:
        changedFiles.size === 0
          ? '当前工作区无待检改动文件。'
          : `本次改动涉及的 ${changedFiles.size} 个文件未发现遗漏共变伙伴。`,
    });
  }

  // 3. Milestone unfinished tasks & Gantt FS dependency conflicts
  let taskIssues = 0;
  for (const t of projectTasks) {
    if (t.status !== 'DONE' && t.gitTag) {
      taskIssues += 1;
      findings.push({
        id: `milestone-tag-${t.id}`,
        severity: 'warning',
        category: 'milestone',
        title: `里程碑任务尚未完成：${t.title}`,
        detail: `关联 Tag ${t.gitTag} · 当前状态 ${t.status} (${t.progress}%) · 截止 ${t.dueDate}`,
      });
    }
  }

  const conflicts = detectGanttConflicts(projectTasks, state.taskDependencies);
  for (const c of conflicts) {
    taskIssues += 1;
    findings.push({
      id: `milestone-fs-${c.successorId}`,
      severity: 'error',
      category: 'milestone',
      title: `甘特图 FS 依赖冲突：${c.successorTitle}`,
      detail: `后置任务开始日期早于前置任务「${c.predecessorTitle}」截止日期，排期重叠 ${c.overlapDays} 天。`,
    });
  }
  if (taskIssues === 0) {
    findings.push({
      id: 'pass-milestone',
      severity: 'pass',
      category: 'milestone',
      title: '里程碑与排期依赖检查通过',
      detail: '未发现阻塞里程碑的未完成任务或 FS 排期冲突。',
    });
  }

  // 4. Unarchived crash/ASan inbox items
  let inboxWarnings = 0;
  for (const item of state.inboxItems) {
    if (item.isArchived) continue;
    if (item.suggestedProjId !== projectId) continue;
    if (item.itemType === 'asan' || item.itemType === 'crash') {
      inboxWarnings += 1;
      findings.push({
        id: `inbox-${item.id}`,
        severity: 'warning',
        category: 'inbox',
        title: `收集箱存在未闭环异常线索：${item.title}`,
        detail: `类型 [${item.itemType}] 尚未归档处理，发版或交接前请确认已修复或钉至画布复盘。`,
        targetSymbolId: item.targetSymbolId,
      });
    }
  }
  if (inboxWarnings === 0) {
    findings.push({
      id: 'pass-inbox',
      severity: 'pass',
      category: 'inbox',
      title: '案头收集箱无遗留高优异常',
      detail: '未发现未归档的崩溃 (Crash / ASan) 线索。',
    });
  }

  let passCount = 0;
  let warningCount = 0;
  let errorCount = 0;
  let score = 100;
  for (const f of findings) {
    if (f.severity === 'pass') passCount += 1;
    else if (f.severity === 'warning') {
      warningCount += 1;
      score -= 8;
    } else {
      errorCount += 1;
      score -= 20;
    }
  }

  return {
    projectId,
    projectName: project?.name || 'Repository',
    checkedAtDate,
    passCount,
    warningCount,
    errorCount,
    healthScore: Math.max(0, Math.min(100, score)),
    findings,
  };
}

export function renderChecklistMarkdown(report: ChecklistReport): string {
  const lines: string[] = [
    `# 发布 / 交接前巡检报告（${report.checkedAtDate}）`,
    '',
    `- 项目：**${report.projectName}**`,
    `- 巡检健康度：**${report.healthScore} / 100**`,
    `- 统计：通过 ${report.passCount} · 警告 ${report.warningCount} · 阻断 ${report.errorCount}`,
    '',
    '## 巡检明细',
    '',
  ];

  for (const f of report.findings) {
    const badge = f.severity === 'error' ? '[阻断]' : f.severity === 'warning' ? '[警告]' : '[通过]';
    lines.push(`- ${badge} **${f.title}**`);
    if (f.detail) lines.push(`  - ${f.detail}`);
  }
  lines.push('');
  return lines.join('\n');
}
