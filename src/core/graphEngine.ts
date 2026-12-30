import type {
  CanvasLink,
  CanvasNode,
  DocumentRole,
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
import {
  evaluateArchitectureRedlines,
  evaluateHazardScars,
  evaluateVerificationShields,
  resolveNoteRole,
  searchWorkspaceDualTrack,
  validateMcpHttpSecurity,
  type McpHttpSecurityRequest,
  type McpToolAnnotations,
} from './knowledgeEngine';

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
  role?: DocumentRole;
  matchTrack?: 'exact_symbol' | 'cjk_bigram' | 'hybrid';
}

/**
 * Dual-track CJK Overlapping Bigram + Exact Technical Symbol instant workspace search.
 */
export function searchWorkspace(query: string, state: WorkspaceState): SearchHit[] {
  return searchWorkspaceDualTrack(query, state, { limit: 14 }).map((hit) => ({
    entityType: hit.entityType,
    entityId: hit.entityId,
    projectId: hit.projectId,
    title: hit.title,
    snippet: hit.snippet,
    role: hit.role,
    matchTrack: hit.matchTrack,
  }));
}

export type McpToolName =
  | 'explore_architecture'
  | 'inspect_symbol_context'
  | 'get_symbol_impact'
  | 'get_active_rules_and_tasks'
  | 'query_personal_notes'
  | 'list_notes'
  | 'read_note'
  | 'get_doc_context'
  | 'run_release_checklist'
  | 'upsert_review_card'
  | 'write_note';

export interface McpToolMetadata {
  name: McpToolName;
  label: string;
  summary: string;
  requiresWrite: boolean;
  annotations: McpToolAnnotations;
}

export const MCP_TOOL_CATALOG: McpToolMetadata[] = [
  {
    name: 'inspect_symbol_context',
    label: '单次高密度查符号（含红线与雷区）',
    summary: '一次往返返回定义源码、调用关系、生效架构红线、验证绿盾状态与历史雷区警示，消除二次读文件',
    requiresWrite: false,
    annotations: { readOnlyHint: true, destructiveHint: false, idempotentHint: true, openWorldHint: false },
  },
  {
    name: 'explore_architecture',
    label: '全局架构与红线总览',
    summary: '返回 Leiden 子系统聚类、核心枢纽类（God Nodes）、漂移计数与架构红线违规汇总',
    requiresWrite: false,
    annotations: { readOnlyHint: true, destructiveHint: false, idempotentHint: true, openWorldHint: false },
  },
  {
    name: 'get_active_rules_and_tasks',
    label: '当前生效红线与任务源',
    summary: '按抽象角色提取生效中的 BOUNDARY 架构红线与进行中任务，大幅压缩 AI 上下文 Token',
    requiresWrite: false,
    annotations: { readOnlyHint: true, destructiveHint: false, idempotentHint: true, openWorldHint: false },
  },
  {
    name: 'get_symbol_impact',
    label: '变更爆炸半径分析',
    summary: '计算指定符号的上游调用方、下游依赖、高耦合伙伴及被击穿的验证记录',
    requiresWrite: false,
    annotations: { readOnlyHint: true, destructiveHint: false, idempotentHint: true, openWorldHint: false },
  },
  {
    name: 'query_personal_notes',
    label: '双轨混合检索（CJK Bigram）',
    summary: '使用 CJK 重叠双字 + 精确符号双轨索引检索个人 Markdown 知识库与踩坑卡',
    requiresWrite: false,
    annotations: { readOnlyHint: true, destructiveHint: false, idempotentHint: true, openWorldHint: false },
  },
  {
    name: 'get_doc_context',
    label: '文档绑定代码与 Diff 上下文',
    summary: '返回某篇 doc/ 文档绑定的源码范围、节点数量与最新 Git Diff 摘要',
    requiresWrite: false,
    annotations: { readOnlyHint: true, destructiveHint: false, idempotentHint: true, openWorldHint: false },
  },
  {
    name: 'run_release_checklist',
    label: '发布与交接前巡检',
    summary: '一键汇总架构红线越界、验证击穿、漂移文档、高耦合漏改与 FS 冲突',
    requiresWrite: false,
    annotations: { readOnlyHint: true, destructiveHint: false, idempotentHint: true, openWorldHint: false },
  },
  {
    name: 'list_notes',
    label: '列出知识库目录与角色',
    summary: '枚举知识库全部 Markdown 路径及其解析后的抽象角色',
    requiresWrite: false,
    annotations: { readOnlyHint: true, destructiveHint: false, idempotentHint: true, openWorldHint: false },
  },
  {
    name: 'read_note',
    label: '读取单篇知识库文档',
    summary: '读取指定相对路径的 Markdown 原文与解析角色',
    requiresWrite: false,
    annotations: { readOnlyHint: true, destructiveHint: false, idempotentHint: true, openWorldHint: false },
  },
  {
    name: 'upsert_review_card',
    label: '写入画布复盘卡（可撤销）',
    summary: '在画布目标符号旁新增复盘卡与虚线锚定，压入 QUndoStack 支持一键撤销',
    requiresWrite: true,
    annotations: { readOnlyHint: false, destructiveHint: false, idempotentHint: false, openWorldHint: false },
  },
  {
    name: 'write_note',
    label: '受控写入知识库文档（可撤销）',
    summary: '限定在知识库目录内创建/更新 .md 文档并压入撤销栈，绝不触碰源码仓库',
    requiresWrite: true,
    annotations: { readOnlyHint: false, destructiveHint: false, idempotentHint: true, openWorldHint: false },
  },
];

export interface McpFreshnessMeta {
  indexed_commit: string;
  staleness: 'fresh' | 'stale_working_tree';
  stale_warning?: string;
  drifted_anchors: number;
  redline_violations: number;
  annotations: McpToolAnnotations;
}

export interface McpToolExecutionResult {
  ok: boolean;
  code: number;
  message: string;
  _meta?: McpFreshnessMeta;
  payload?: unknown;
  mutatedNode?: CanvasNode;
  mutatedLink?: CanvasLink;
  mutatedNote?: Note;
}

function buildFreshnessMeta(
  toolName: McpToolName,
  projectId: string,
  state: WorkspaceState
): McpFreshnessMeta {
  const project = state.projects.find((p) => p.id === projectId) || state.projects[0];
  const dirtyFiles = state.workingTreeFiles[projectId] || [];
  const projectSymbols = state.symbols.filter((s) => s.projectId === projectId);
  const driftedCount = state.noteAnchors.filter(
    (a) => a.isDrifted && projectSymbols.some((s) => s.id === a.symbolId)
  ).length;
  const redlineCount = evaluateArchitectureRedlines(state, projectId).violations.length;
  const catalogEntry = MCP_TOOL_CATALOG.find((t) => t.name === toolName);
  const annotations: McpToolAnnotations = catalogEntry?.annotations ?? {
    readOnlyHint: true,
    destructiveHint: false,
    idempotentHint: true,
    openWorldHint: false,
  };

  return {
    indexed_commit: project?.lastIndexedOid || 'HEAD',
    staleness: dirtyFiles.length > 0 ? 'stale_working_tree' : 'fresh',
    stale_warning:
      dirtyFiles.length > 0
        ? `工作区存在 ${dirtyFiles.length} 个未提交修改文件（${dirtyFiles.join(', ')}），图谱可能略滞后于磁盘最新代码。`
        : undefined,
    drifted_anchors: driftedCount,
    redline_violations: redlineCount,
    annotations,
  };
}

/**
 * Execute a local 127.0.0.1 Streamable HTTP MCP JSON-RPC tool with:
 * - Anti-DNS-Rebinding fixed loopback Host/Origin allowlist & Bearer token guard (optional for unit tests, enforced when httpSecurity is provided)
 * - 3-tier permission gating (off / readonly / readwrite)
 * - 2026 ToolAnnotations & Repowise-style `_meta` freshness envelope
 */
export function executeMcpTool(
  toolName: McpToolName,
  args: Record<string, string>,
  permission: McpPermission,
  state: WorkspaceState,
  httpSecurity?: McpHttpSecurityRequest
): McpToolExecutionResult {
  if (httpSecurity) {
    const decision = validateMcpHttpSecurity(httpSecurity);
    if (!decision.ok) {
      return {
        ok: false,
        code: decision.status,
        message: decision.reason,
      };
    }
  }

  if (permission === 'off') {
    return {
      ok: false,
      code: 403,
      message: '本机 MCP Server 当前处于“关闭”状态，拒绝 127.0.0.1 接入请求。',
    };
  }

  const projectId = args.projectId || state.activeProjectId;
  const meta = buildFreshnessMeta(toolName, projectId, state);

  if (toolName === 'inspect_symbol_context') {
    const targetQuery = (args.qualifiedName || '').trim();
    const match =
      state.symbols.find(
        (s) =>
          s.projectId === projectId &&
          (s.qualifiedName === targetQuery ||
            s.shortName === targetQuery ||
            s.qualifiedName.toLowerCase().includes(targetQuery.toLowerCase()))
      ) || state.symbols.find((s) => s.projectId === projectId);

    if (!match) {
      return { ok: false, code: 404, message: `未找到符号：${targetQuery || '(empty)'}`, _meta: meta };
    }

    const report = computeSymbolImpact(match.id, state.symbolEdges, state.symbols);
    const file = state.sourceFiles.find((f) => f.id === match.fileId);
    const redlines = evaluateArchitectureRedlines(state, projectId);
    const activeRedlines = redlines.rules.map((r) => ({
      rule: r.ruleText,
      rationale: r.rationale,
      source: r.sourceNotePath,
    }));
    const symbolViolations = redlines.violations
      .filter((v) => v.srcSymbolId === match.id || v.dstSymbolId === match.id)
      .map((v) => ({
        rule: v.ruleText,
        src: v.srcQname,
        dst: v.dstQname,
        source: v.sourceNotePath,
      }));
    const shields = evaluateVerificationShields(state, projectId);
    const shield = shields[match.id];
    const hazards = evaluateHazardScars(state, projectId)[match.id];

    return {
      ok: true,
      code: 200,
      _meta: meta,
      message: `已单次聚合 ${match.shortName} 源码上下文、${activeRedlines.length} 条架构红线与 ${hazards?.count ?? 0} 张雷区卡。`,
      payload: {
        symbol: match.qualifiedName,
        filePath: file?.relPath || '',
        lineRange: `${match.startLine}-${match.endLine}`,
        bodyHash: match.bodyHash,
        sourceSnippet: match.bodyCode,
        relations: {
          upstreamCallers:
            report?.upstreamCallers.map((u) => ({
              symbol: u.symbol.qualifiedName,
              confidence: u.edge.confidence,
              label: u.edge.label,
            })) ?? [],
          downstreamCallees:
            report?.downstreamCallees.map((d) => ({
              symbol: d.symbol.qualifiedName,
              confidence: d.edge.confidence,
              label: d.edge.label,
            })) ?? [],
          temporalCouples:
            report?.temporalCouples.map((t) => ({
              symbol: t.symbol.qualifiedName,
              weight: t.edge.weight,
            })) ?? [],
        },
        verificationShield: shield
          ? {
              status: shield.status,
              notes: shield.noteTitles,
              breachReason: shield.breachReason,
            }
          : { status: 'uncovered', notes: [] },
        hazardWarnings: hazards?.notes ?? [],
        architectureRedlines: activeRedlines,
        symbolRedlineViolations: symbolViolations,
      },
    };
  }

  if (toolName === 'get_active_rules_and_tasks') {
    const redlines = evaluateArchitectureRedlines(state, projectId);
    const activeTasks = state.tasks
      .filter((t) => t.projectId === projectId && t.status !== 'DONE')
      .map((t) => ({
        title: t.title,
        status: t.status,
        progress: t.progress,
        dueDate: t.dueDate,
        gitBranch: t.gitBranch,
        gitTag: t.gitTag || null,
      }));

    return {
      ok: true,
      code: 200,
      _meta: meta,
      message: `已提取 ${redlines.rules.length} 条生效架构红线（${redlines.violations.length} 处越界）与 ${activeTasks.length} 项进行中任务。`,
      payload: {
        preset: state.docRolePreset ?? 'personal_doc',
        activeRules: redlines.rules.map((r) => ({
          rule: r.ruleText,
          rationale: r.rationale,
          source: r.sourceNotePath,
        })),
        violations: redlines.violations.map((v) => ({
          rule: v.ruleText,
          src: v.srcQname,
          dst: v.dstQname,
        })),
        activeTasks,
      },
    };
  }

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
    const redlines = evaluateArchitectureRedlines(state, projectId);

    return {
      ok: true,
      code: 200,
      _meta: meta,
      message: `已返回 ${clusters.length} 个 Leiden 子系统聚类、${godNodes.length} 个 God Nodes 与 ${redlines.violations.length} 处红线越界。`,
      payload: {
        projectId,
        clusters: clusters.map((c) => ({ id: c.id, name: c.name, summary: c.summary })),
        godNodes,
        driftedAnchorCount: driftedAnchors.length,
        redlineViolations: redlines.violations.map((v) => ({
          rule: v.ruleText,
          src: v.srcQname,
          dst: v.dstQname,
        })),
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
        _meta: meta,
        message: `未找到符号：${targetQuery || '(empty)'}`,
      };
    }

    const report = computeSymbolImpact(match.id, state.symbolEdges, state.symbols);
    const shield = evaluateVerificationShields(state, projectId)[match.id];
    const hazard = evaluateHazardScars(state, projectId)[match.id];

    return {
      ok: true,
      code: 200,
      _meta: meta,
      message: `已计算 ${match.qualifiedName} 的调用与时间耦合影响面。`,
      payload: {
        symbol: match.qualifiedName,
        bodyHash: match.bodyHash,
        isGodNode: report?.isGodNode ?? false,
        verificationStatus: shield?.status ?? 'uncovered',
        hazardCount: hazard?.count ?? 0,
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
    const keyword = (args.query || '').trim();
    const presetId = state.docRolePreset ?? 'personal_doc';
    const overrides = state.docRoleOverrides;

    if (!keyword) {
      const allNotes = state.notes.filter((n) => n.projectId === projectId);
      return {
        ok: true,
        code: 200,
        _meta: meta,
        message: `返回全部 ${allNotes.length} 篇本地 Markdown 笔记。`,
        payload: allNotes.map((n) => ({
          mdRelPath: n.mdRelPath,
          title: n.title,
          role: resolveNoteRole(n, presetId, overrides).role,
          tags: n.tags,
          codeLinks: parseCodeLinks(n.content),
        })),
      };
    }

    const hits = searchWorkspaceDualTrack(keyword, state, { projectId, limit: 10 }).filter(
      (h) => h.entityType === 'note'
    );
    const noteById = new Map(state.notes.map((n) => [n.id, n]));

    return {
      ok: true,
      code: 200,
      _meta: meta,
      message: `双轨 CJK Bigram 检索命中 ${hits.length} 篇本地 Markdown 笔记。`,
      payload: hits.map((h) => {
        const n = noteById.get(h.entityId)!;
        return {
          mdRelPath: n.mdRelPath,
          title: n.title,
          role: h.role || 'general',
          matchTrack: h.matchTrack,
          score: h.score,
          codeLinks: parseCodeLinks(n.content),
        };
      }),
    };
  }

  if (toolName === 'upsert_review_card') {
    if (permission !== 'readwrite') {
      return {
        ok: false,
        code: 403,
        _meta: meta,
        message: '权限不足：当前为“只读”模式，写入操作 upsert_review_card 已被拦截。',
      };
    }

    const title = (args.title || '').trim();
    const summary = (args.summary || '').trim();
    if (!title) {
      return {
        ok: false,
        code: 400,
        _meta: meta,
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
      _meta: meta,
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
    const presetId = state.docRolePreset ?? 'personal_doc';
    const overrides = state.docRoleOverrides;
    const projectNotes = state.notes.filter((n) => n.projectId === projectId);
    return {
      ok: true,
      code: 200,
      _meta: meta,
      message: `已列出 ${projectNotes.length} 篇本地知识库文档。`,
      payload: projectNotes.map((n) => ({
        mdRelPath: n.mdRelPath,
        title: n.title,
        role: resolveNoteRole(n, presetId, overrides).role,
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
      return { ok: false, code: 404, _meta: meta, message: `未找到文档：${pathQuery}` };
    }
    const resolved = resolveNoteRole(note, state.docRolePreset ?? 'personal_doc', state.docRoleOverrides);
    return {
      ok: true,
      code: 200,
      _meta: meta,
      message: `已读取 ${note.mdRelPath}。`,
      payload: {
        mdRelPath: note.mdRelPath,
        title: note.title,
        role: resolved.role,
        roleSource: resolved.source,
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
      return { ok: false, code: 404, _meta: meta, message: `未找到文档：${pathQuery}` };
    }
    const scope = resolveDocScope(note, state);
    const diffs = state.fileDiffs.filter(
      (d) => d.projectId === projectId && scope.filePaths.includes(d.relPath)
    );
    return {
      ok: true,
      code: 200,
      _meta: meta,
      message: `已汇总 ${note.mdRelPath} 的代码范围与关联 Git Diff。`,
      payload: {
        mdRelPath: note.mdRelPath,
        role: resolveNoteRole(note, state.docRolePreset ?? 'personal_doc', state.docRoleOverrides).role,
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
      _meta: meta,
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
        _meta: meta,
        message: '权限不足：当前为“只读”模式，写入知识库 write_note 已被拦截。',
      };
    }
    const relPath = (args.mdRelPath || '').trim();
    const content = (args.content || '').trim();
    if (!relPath || relPath.includes('..') || !relPath.toLowerCase().endsWith('.md')) {
      return {
        ok: false,
        code: 400,
        _meta: meta,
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
      _meta: meta,
      message: `已写入知识库文档 ${relPath} 并同步锚点（支持撤销）。`,
      payload: { mdRelPath: relPath, updated: Boolean(existing) },
      mutatedNote,
    };
  }

  return {
    ok: false,
    code: 400,
    _meta: meta,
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
