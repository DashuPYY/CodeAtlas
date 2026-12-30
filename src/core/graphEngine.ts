import type {
  CanvasLink,
  CanvasNode,
  McpPermission,
  Note,
  NoteAnchor,
  SymbolEdge,
  SymbolItem,
  WorkspaceState,
} from './models';
import {
  evaluateReleaseChecklist,
  renderChecklistMarkdown,
  resolveDocScope,
} from './releaseChecklist';

/**
 * Strip C/C++/TS comments and normalize whitespace so formatting or line shifts
 * never trigger false-positive Doc-Drift warnings.
 */
export function normalizeCodeBody(source: string): string {
  const withoutBlockComments = source.replace(/\/\*[\s\S]*?\*\//g, '');
  const withoutLineComments = withoutBlockComments.replace(/\/\/[^\n]*/g, '');
  return withoutLineComments.replace(/\s+/g, ' ').trim();
}

/**
 * Deterministic 32-bit FNV-1a hash formatted as 8-char hex string.
 */
export function computeBodyHash(source: string): string {
  const normalized = normalizeCodeBody(source);
  let hash = 0x811c9dc5;
  for (let i = 0; i < normalized.length; i += 1) {
    hash ^= normalized.charCodeAt(i);
    hash = Math.imul(hash, 0x01000193);
  }
  return (hash >>> 0).toString(16).padStart(8, '0');
}

export interface DriftCheckResult {
  anchorId: string;
  isDrifted: boolean;
  expectedHash: string;
  actualHash: string;
}

/**
 * Recompute anchor drift state by comparing each note anchor's recorded
 * body_hash against the latest symbol body_hash.
 */
export function evaluateDocDrift(
  anchors: NoteAnchor[],
  symbols: SymbolItem[]
): DriftCheckResult[] {
  const symbolMap = new Map(symbols.map((sym) => [sym.id, sym]));
  return anchors.map((anchor) => {
    const sym = symbolMap.get(anchor.symbolId);
    const actualHash = sym ? sym.bodyHash : anchor.anchoredBodyHash;
    const isDrifted = Boolean(sym && sym.bodyHash !== anchor.anchoredBodyHash);
    return {
      anchorId: anchor.id,
      isDrifted,
      expectedHash: anchor.anchoredBodyHash,
      actualHash,
    };
  });
}

export interface SymbolImpactReport {
  symbol: SymbolItem;
  upstreamCallers: Array<{ symbol: SymbolItem; edge: SymbolEdge }>;
  downstreamCallees: Array<{ symbol: SymbolItem; edge: SymbolEdge }>;
  temporalCouples: Array<{ symbol: SymbolItem; edge: SymbolEdge }>;
  totalDegree: number;
  isGodNode: boolean;
}

/**
 * Compute upstream callers, downstream dependencies, temporal couples, and
 * God Node centrality classification for a given symbol.
 */
export function computeSymbolImpact(
  symbolId: string,
  edges: SymbolEdge[],
  symbols: SymbolItem[]
): SymbolImpactReport | null {
  const symbolMap = new Map(symbols.map((s) => [s.id, s]));
  const target = symbolMap.get(symbolId);
  if (!target) return null;

  const upstreamCallers: Array<{ symbol: SymbolItem; edge: SymbolEdge }> = [];
  const downstreamCallees: Array<{ symbol: SymbolItem; edge: SymbolEdge }> = [];
  const temporalCouples: Array<{ symbol: SymbolItem; edge: SymbolEdge }> = [];

  for (const edge of edges) {
    if (edge.edgeKind === 'TEMPORAL_COUPLE') {
      if (edge.srcSymbolId === symbolId) {
        const peer = symbolMap.get(edge.dstSymbolId);
        if (peer) temporalCouples.push({ symbol: peer, edge });
      } else if (edge.dstSymbolId === symbolId) {
        const peer = symbolMap.get(edge.srcSymbolId);
        if (peer) temporalCouples.push({ symbol: peer, edge });
      }
      continue;
    }

    if (edge.dstSymbolId === symbolId) {
      const caller = symbolMap.get(edge.srcSymbolId);
      if (caller) upstreamCallers.push({ symbol: caller, edge });
    }
    if (edge.srcSymbolId === symbolId) {
      const callee = symbolMap.get(edge.dstSymbolId);
      if (callee) downstreamCallees.push({ symbol: callee, edge });
    }
  }

  const totalDegree = Math.max(
    target.inDegree + target.outDegree,
    upstreamCallers.length + downstreamCallees.length
  );

  return {
    symbol: target,
    upstreamCallers,
    downstreamCallees,
    temporalCouples,
    totalDegree,
    isGodNode: totalDegree >= 5,
  };
}

/**
 * Extract unique `code://...` semantic anchor URIs from Markdown prose.
 */
export function parseCodeLinks(markdown: string): string[] {
  const regex = /code:\/\/([A-Za-z0-9_:.<>/-]+)/g;
  const results = new Set<string>();
  let match: RegExpExecArray | null = regex.exec(markdown);
  while (match) {
    const cleaned = match[1].replace(/[.,;:!?]+$/, '');
    if (cleaned) {
      results.add(cleaned);
    }
    match = regex.exec(markdown);
  }
  return Array.from(results);
}

export interface SearchHit {
  entityType: 'symbol' | 'note' | 'file' | 'task' | 'inbox';
  entityId: string;
  projectId: string;
  title: string;
  snippet: string;
}

/**
 * Client-side FTS5-equivalent instant workspace search.
 */
export function searchWorkspace(query: string, state: WorkspaceState): SearchHit[] {
  const q = query.trim().toLowerCase();
  if (!q) return [];

  const hits: SearchHit[] = [];

  for (const sym of state.symbols) {
    if (
      sym.shortName.toLowerCase().includes(q) ||
      sym.qualifiedName.toLowerCase().includes(q) ||
      sym.signature.toLowerCase().includes(q)
    ) {
      hits.push({
        entityType: 'symbol',
        entityId: sym.id,
        projectId: sym.projectId,
        title: sym.shortName,
        snippet: sym.qualifiedName,
      });
    }
  }

  for (const note of state.notes) {
    if (
      note.title.toLowerCase().includes(q) ||
      note.content.toLowerCase().includes(q) ||
      note.mdRelPath.toLowerCase().includes(q)
    ) {
      hits.push({
        entityType: 'note',
        entityId: note.id,
        projectId: note.projectId,
        title: note.title,
        snippet: note.mdRelPath,
      });
    }
  }

  for (const file of state.sourceFiles) {
    if (file.relPath.toLowerCase().includes(q)) {
      hits.push({
        entityType: 'file',
        entityId: file.id,
        projectId: file.projectId,
        title: file.relPath,
        snippet: `${file.language.toUpperCase()} · ${file.commitChurn} 次提交`,
      });
    }
  }

  for (const task of state.tasks) {
    if (
      task.title.toLowerCase().includes(q) ||
      task.gitBranch.toLowerCase().includes(q)
    ) {
      hits.push({
        entityType: 'task',
        entityId: task.id,
        projectId: task.projectId,
        title: task.title,
        snippet: `${task.status} · ${task.gitBranch}`,
      });
    }
  }

  return hits.slice(0, 12);
}

export type McpToolName =
  | 'explore_architecture'
  | 'get_symbol_impact'
  | 'query_personal_notes'
  | 'list_notes'
  | 'read_note'
  | 'get_doc_context'
  | 'run_release_checklist'
  | 'upsert_review_card'
  | 'write_note';

export interface McpToolExecutionResult {
  ok: boolean;
  code: number;
  message: string;
  payload?: unknown;
  mutatedNode?: CanvasNode;
  mutatedLink?: CanvasLink;
  mutatedNote?: Note;
}

/**
 * Execute a local 127.0.0.1 MCP JSON-RPC tool with 3-tier permission gating:
 * - off: rejects every tool
 * - readonly: permits read tools, rejects upsert_review_card
 * - readwrite: permits all tools and returns mutation payloads for QUndoStack
 */
export function executeMcpTool(
  toolName: McpToolName,
  args: Record<string, string>,
  permission: McpPermission,
  state: WorkspaceState
): McpToolExecutionResult {
  if (permission === 'off') {
    return {
      ok: false,
      code: 403,
      message: '本机 MCP Server 当前处于“关闭”状态，拒绝 127.0.0.1 接入请求。',
    };
  }

  const projectId = args.projectId || state.activeProjectId;

  if (toolName === 'explore_architecture') {
    const clusters = state.clusters.filter((c) => c.projectId === projectId);
    const projectSymbols = state.symbols.filter((s) => s.projectId === projectId);
    const godNodes = projectSymbols
      .filter((s) => s.inDegree + s.outDegree >= 5)
      .map((s) => ({
        qualifiedName: s.qualifiedName,
        degree: s.inDegree + s.outDegree,
        bodyHash: s.bodyHash,
      }));
    const driftedAnchors = state.noteAnchors.filter(
      (a) => a.isDrifted && projectSymbols.some((s) => s.id === a.symbolId)
    );

    return {
      ok: true,
      code: 200,
      message: `已返回 ${clusters.length} 个 Leiden 子系统聚类与 ${godNodes.length} 个 God Nodes。`,
      payload: {
        projectId,
        clusters: clusters.map((c) => ({ id: c.id, name: c.name, summary: c.summary })),
        godNodes,
        driftedAnchorCount: driftedAnchors.length,
      },
    };
  }

  if (toolName === 'get_symbol_impact') {
    const targetQuery = (args.qualifiedName || '').trim();
    const match =
      state.symbols.find(
        (s) =>
          s.projectId === projectId &&
          (s.qualifiedName === targetQuery || s.shortName === targetQuery)
      ) || state.symbols.find((s) => s.projectId === projectId);

    if (!match) {
      return {
        ok: false,
        code: 404,
        message: `未找到符号：${targetQuery || '(empty)'}`,
      };
    }

    const report = computeSymbolImpact(match.id, state.symbolEdges, state.symbols);
    return {
      ok: true,
      code: 200,
      message: `已计算 ${match.qualifiedName} 的调用与时间耦合影响面。`,
      payload: {
        symbol: match.qualifiedName,
        bodyHash: match.bodyHash,
        isGodNode: report?.isGodNode ?? false,
        upstreamCallers: report?.upstreamCallers.map((u) => u.symbol.qualifiedName) ?? [],
        downstreamCallees: report?.downstreamCallees.map((d) => d.symbol.qualifiedName) ?? [],
        temporalCouples: report?.temporalCouples.map((t) => ({
          symbol: t.symbol.qualifiedName,
          weight: t.edge.weight,
        })) ?? [],
      },
    };
  }

  if (toolName === 'query_personal_notes') {
    const keyword = (args.query || '').trim().toLowerCase();
    const matched = state.notes.filter(
      (n) =>
        n.projectId === projectId &&
        (!keyword ||
          n.title.toLowerCase().includes(keyword) ||
          n.content.toLowerCase().includes(keyword) ||
          n.tags.some((t) => t.toLowerCase().includes(keyword)))
    );

    return {
      ok: true,
      code: 200,
      message: `检索到 ${matched.length} 篇本地 Markdown 笔记。`,
      payload: matched.map((n) => ({
        mdRelPath: n.mdRelPath,
        title: n.title,
        tags: n.tags,
        codeLinks: parseCodeLinks(n.content),
      })),
    };
  }

  if (toolName === 'upsert_review_card') {
    if (permission !== 'readwrite') {
      return {
        ok: false,
        code: 403,
        message: '权限不足：当前为“只读”模式，写入操作 upsert_review_card 已被拦截。',
      };
    }

    const title = (args.title || '').trim();
    const summary = (args.summary || '').trim();
    if (!title) {
      return {
        ok: false,
        code: 400,
        message: '缺少必填参数 title。',
      };
    }

    const anchorSymbol =
      state.symbols.find(
        (s) =>
          s.projectId === projectId &&
          (s.qualifiedName === args.targetSymbol || s.shortName === args.targetSymbol)
      ) || state.symbols.find((s) => s.projectId === projectId);

    const anchorNode = anchorSymbol
      ? state.canvasNodes.find(
          (n) => n.projectId === projectId && n.targetSymbolId === anchorSymbol.id
        )
      : undefined;

    const newNodeId = `node-mcp-${Date.now()}`;
    const mutatedNode: CanvasNode = {
      id: newNodeId,
      projectId,
      boardName: 'main',
      nodeType: 'review_card',
      title,
      subtitle: 'MCP 写入 · 支持一键撤销',
      targetSymbolId: anchorSymbol?.id,
      clusterId: anchorSymbol?.clusterId ?? 1,
      stickyNote: summary || '由本机 MCP 工具写入的架构复盘记录。',
      colorHex: '#2563EB',
      posX: anchorNode ? anchorNode.posX + 260 : 520,
      posY: anchorNode ? anchorNode.posY - 90 : 180,
      isPinned: true,
      isCollapsed: false,
    };

    const mutatedLink: CanvasLink | undefined = anchorNode
      ? {
          id: `link-mcp-${Date.now()}`,
          projectId,
          boardName: 'main',
          srcNodeId: anchorNode.id,
          dstNodeId: newNodeId,
          label: 'AI 复盘锚定',
          colorHex: '#2563EB',
          isDashed: true,
        }
      : undefined;

    return {
      ok: true,
      code: 200,
      message: `已写入复盘卡片“${title}”并压入 UndoStack。`,
      payload: {
        nodeId: newNodeId,
        anchoredTo: anchorSymbol?.qualifiedName ?? null,
        undoable: true,
      },
      mutatedNode,
      mutatedLink,
    };
  }

  if (toolName === 'list_notes') {
    const projectNotes = state.notes.filter((n) => n.projectId === projectId);
    return {
      ok: true,
      code: 200,
      message: `已列出 ${projectNotes.length} 篇本地知识库文档。`,
      payload: projectNotes.map((n) => ({
        mdRelPath: n.mdRelPath,
        title: n.title,
        updatedAt: n.updatedAt,
      })),
    };
  }

  if (toolName === 'read_note') {
    const pathQuery = (args.mdRelPath || '').trim();
    const note =
      state.notes.find((n) => n.projectId === projectId && n.mdRelPath === pathQuery) ||
      state.notes.find((n) => n.projectId === projectId);
    if (!note) {
      return { ok: false, code: 404, message: `未找到文档：${pathQuery}` };
    }
    return {
      ok: true,
      code: 200,
      message: `已读取 ${note.mdRelPath}。`,
      payload: {
        mdRelPath: note.mdRelPath,
        title: note.title,
        content: note.content,
      },
    };
  }

  if (toolName === 'get_doc_context') {
    const pathQuery = (args.mdRelPath || '').trim();
    const note =
      state.notes.find((n) => n.projectId === projectId && n.mdRelPath === pathQuery) ||
      state.notes.find((n) => n.projectId === projectId);
    if (!note) {
      return { ok: false, code: 404, message: `未找到文档：${pathQuery}` };
    }
    const scope = resolveDocScope(note, state);
    const diffs = state.fileDiffs.filter(
      (d) => d.projectId === projectId && scope.filePaths.includes(d.relPath)
    );
    return {
      ok: true,
      code: 200,
      message: `已汇总 ${note.mdRelPath} 的代码范围与关联 Git Diff。`,
      payload: {
        mdRelPath: note.mdRelPath,
        boundFiles: scope.filePaths,
        boundNodeCount: scope.nodeIds.length,
        diffSummary: diffs.map((d) => ({
          relPath: d.relPath,
          status: d.status,
          additions: d.additions,
          deletions: d.deletions,
        })),
      },
    };
  }

  if (toolName === 'run_release_checklist') {
    const report = evaluateReleaseChecklist(state, projectId);
    return {
      ok: true,
      code: 200,
      message: `发布巡检完成：健康度 ${report.healthScore}/100（阻断 ${report.errorCount} · 警告 ${report.warningCount}）。`,
      payload: {
        projectName: report.projectName,
        healthScore: report.healthScore,
        errorCount: report.errorCount,
        warningCount: report.warningCount,
        passCount: report.passCount,
        findings: report.findings.map((f) => ({
          severity: f.severity,
          category: f.category,
          title: f.title,
        })),
        markdownPreview: renderChecklistMarkdown(report),
      },
    };
  }

  if (toolName === 'write_note') {
    if (permission !== 'readwrite') {
      return {
        ok: false,
        code: 403,
        message: '权限不足：当前为“只读”模式，写入知识库 write_note 已被拦截。',
      };
    }
    const relPath = (args.mdRelPath || '').trim();
    const content = (args.content || '').trim();
    if (!relPath || relPath.includes('..') || !relPath.toLowerCase().endsWith('.md')) {
      return {
        ok: false,
        code: 400,
        message: '路径非法：仅允许在知识库目录内写入 .md 文档。',
      };
    }
    const existing = state.notes.find(
      (n) => n.projectId === projectId && n.mdRelPath === relPath
    );
    const titleMatch = content.match(/^#\s+(.+)$/m);
    const mutatedNote: Note = {
      id: existing?.id || `note-mcp-${Date.now()}`,
      projectId,
      mdRelPath: relPath,
      title: titleMatch ? titleMatch[1].trim() : relPath.split('/').pop() || relPath,
      tags: existing?.tags || ['MCP'],
      content: content || `# ${relPath}\n\n由本机 MCP 写入。`,
      updatedAt: new Date().toISOString().slice(0, 16).replace('T', ' '),
    };
    return {
      ok: true,
      code: 200,
      message: `已写入知识库文档 ${relPath} 并同步锚点（支持撤销）。`,
      payload: { mdRelPath: relPath, updated: Boolean(existing) },
      mutatedNote,
    };
  }

  return {
    ok: false,
    code: 400,
    message: `未知 MCP 工具：${toolName}`,
  };
}

export function buildUndoSnapshot(state: WorkspaceState) {
  return {
    canvasNodes: state.canvasNodes.map((n) => ({ ...n })),
    canvasLinks: state.canvasLinks.map((l) => ({ ...l })),
    notes: state.notes.map((n) => ({ ...n, tags: [...n.tags] })),
    noteAnchors: state.noteAnchors.map((a) => ({ ...a })),
    inboxItems: state.inboxItems.map((i) => ({ ...i })),
  };
}

export function getDriftedAnchorForSymbol(
  symbolId: string | undefined,
  anchors: NoteAnchor[]
): NoteAnchor | undefined {
  if (!symbolId) return undefined;
  return anchors.find((a) => a.symbolId === symbolId && a.isDrifted);
}

export function getNotesForSymbol(
  symbolId: string | undefined,
  notes: Note[],
  anchors: NoteAnchor[]
): Note[] {
  if (!symbolId) return [];
  const noteIds = new Set(
    anchors.filter((a) => a.symbolId === symbolId).map((a) => a.noteId)
  );
  return notes.filter((n) => noteIds.has(n.id));
}
