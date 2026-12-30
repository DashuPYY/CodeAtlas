import type {
  DocRolePresetId,
  DocumentRole,
  Note,
  WorkspaceState,
} from './models';
import { resolveDocScope } from './releaseChecklist';

export interface DocumentRoleMeta {
  role: DocumentRole;
  label: string;
  shortLabel: string;
  description: string;
}

export const DOCUMENT_ROLE_META: Record<DocumentRole, DocumentRoleMeta> = {
  constraint: {
    role: 'constraint',
    label: '架构红线',
    shortLabel: '红线',
    description: '声明层间依赖约束与编码规范，自动碰撞画布调用边并注入 AI 改码前上下文',
  },
  verification: {
    role: 'verification',
    label: '验证记录',
    shortLabel: '验证',
    description: '实测结论绑定符号哈希；代码未变动显示验证绿盾，发生漂移立即击穿转琥珀',
  },
  hazard: {
    role: 'hazard',
    label: '雷区卡',
    shortLabel: '雷区',
    description: '沉淀死锁、野指针、ASan 等高成本踩坑经验，驱动画布“雷区滤镜”高亮警示',
  },
  task_source: {
    role: 'task_source',
    label: '任务源',
    shortLabel: '任务',
    description: '解析 Markdown 复选框与分支/截止标签，驱动看板与甘特排期视图',
  },
  topic_board: {
    role: 'topic_board',
    label: '专题画布',
    shortLabel: '专题',
    description: '跨物理目录串联端到端业务链路、设计方案与迭代规划',
  },
  general: {
    role: 'general',
    label: '普通笔记',
    shortLabel: '笔记',
    description: '常规工程记录或目录索引文档',
  },
};

export interface DocRolePresetDefinition {
  id: DocRolePresetId;
  name: string;
  summary: string;
  rules: Array<{ glob: string; role: DocumentRole }>;
}

export const DOC_ROLE_PRESETS: Record<DocRolePresetId, DocRolePresetDefinition> = {
  personal_doc: {
    id: 'personal_doc',
    name: '个人工程流 doc/',
    summary: 'BOUNDARY.md→红线 · 验证记录/**→验证 · 问题记录.md/Cards/**→雷区 · 当前任务.md→任务',
    rules: [
      { glob: 'BOUNDARY.md', role: 'constraint' },
      { glob: '规范.md', role: 'constraint' },
      { glob: '**/BOUNDARY.md', role: 'constraint' },
      { glob: '验证记录/**', role: 'verification' },
      { glob: '问题记录.md', role: 'hazard' },
      { glob: 'Cards/**', role: 'hazard' },
      { glob: '当前任务.md', role: 'task_source' },
      { glob: '主题/**', role: 'topic_board' },
      { glob: '开发计划/**', role: 'topic_board' },
    ],
  },
  oss_adr: {
    id: 'oss_adr',
    name: '开源标准 docs/adr',
    summary: 'docs/adr/**→红线 · docs/verification/**→验证 · postmortems/**→雷区 · ROADMAP.md→任务',
    rules: [
      { glob: 'docs/adr/**', role: 'constraint' },
      { glob: 'ARCHITECTURE.md', role: 'constraint' },
      { glob: 'BOUNDARY.md', role: 'constraint' },
      { glob: 'docs/verification/**', role: 'verification' },
      { glob: 'tests/reports/**', role: 'verification' },
      { glob: 'docs/postmortems/**', role: 'hazard' },
      { glob: 'TROUBLESHOOTING.md', role: 'hazard' },
      { glob: 'TODO.md', role: 'task_source' },
      { glob: 'ROADMAP.md', role: 'task_source' },
      { glob: 'docs/rfc/**', role: 'topic_board' },
      { glob: 'docs/design/**', role: 'topic_board' },
    ],
  },
};

export interface ResolvedNoteRole {
  role: DocumentRole;
  source: 'manual' | 'frontmatter' | 'preset' | 'default';
}

function globToRegExp(glob: string): RegExp {
  const escaped = glob
    .replace(/[.+^${}()|[\]\\]/g, '\\$&')
    .replace(/\*\*\//g, '(?:.*/)?')
    .replace(/\*\*/g, '.*')
    .replace(/\*/g, '[^/]*');
  return new RegExp(`^${escaped}$`, 'i');
}

function parseFrontmatterRole(markdown: string, tags: string[]): DocumentRole | null {
  const fmMatch = markdown.match(/^---\r?\n([\s\S]*?)\r?\n---\r?\n?/);
  if (fmMatch) {
    const roleLine = fmMatch[1].match(/^\s*role\s*:\s*([A-Za-z0-9_-]+)/m);
    if (roleLine) {
      const candidate = roleLine[1].toLowerCase();
      if (
        candidate === 'constraint' ||
        candidate === 'verification' ||
        candidate === 'hazard' ||
        candidate === 'task_source' ||
        candidate === 'topic_board' ||
        candidate === 'general'
      ) {
        return candidate;
      }
    }
  }

  const normalizedTags = new Set(tags.map((t) => t.toLowerCase()));
  const bodyTokens = (markdown.match(/#([A-Za-z0-9_-]+)/g) || []).map((t) =>
    t.slice(1).toLowerCase()
  );
  bodyTokens.forEach((t) => normalizedTags.add(t));

  if (normalizedTags.has('constraint') || normalizedTags.has('boundary')) return 'constraint';
  if (normalizedTags.has('verify') || normalizedTags.has('verification')) return 'verification';
  if (normalizedTags.has('pitfall') || normalizedTags.has('hazard') || normalizedTags.has('postmortem')) {
    return 'hazard';
  }
  if (normalizedTags.has('task_source') || normalizedTags.has('tasks')) return 'task_source';
  if (normalizedTags.has('topic_board') || normalizedTags.has('topic')) return 'topic_board';

  return null;
}

/**
 * Resolve a Markdown note's abstract Document Role using 3-tier loose coupling:
 * 1. Manual per-note override (stored locally, zero-invasive to Markdown)
 * 2. In-document YAML frontmatter `role:` or inline tags (`#pitfall`, `#verify`, `#constraint`)
 * 3. Project-level Glob preset (`personal_doc` vs `oss_adr`)
 */
export function resolveNoteRole(
  note: Note,
  presetId: DocRolePresetId = 'personal_doc',
  overrides?: Record<string, DocumentRole>
): ResolvedNoteRole {
  const manual = overrides?.[note.id];
  if (manual) {
    return { role: manual, source: 'manual' };
  }

  const fromDoc = parseFrontmatterRole(note.content, note.tags);
  if (fromDoc) {
    return { role: fromDoc, source: 'frontmatter' };
  }

  const preset = DOC_ROLE_PRESETS[presetId] || DOC_ROLE_PRESETS.personal_doc;
  const relPath = note.mdRelPath.replace(/^\/+/, '');
  for (const rule of preset.rules) {
    if (globToRegExp(rule.glob).test(relPath)) {
      return { role: rule.role, source: 'preset' };
    }
  }

  return { role: 'general', source: 'default' };
}

export interface BoundaryRule {
  id: string;
  sourceLayer: string;
  forbiddenTargetLayer: string;
  ruleText: string;
  rationale: string;
  sourceNoteId: string;
  sourceNotePath: string;
}

export interface RedlineViolation {
  id: string;
  edgeId: string;
  srcSymbolId: string;
  dstSymbolId: string;
  srcQname: string;
  dstQname: string;
  ruleText: string;
  rationale: string;
  sourceNoteId: string;
  sourceNotePath: string;
}

/**
 * Extract declarative `layerA -> !layerB` architectural boundary rules from all
 * active Constraint notes in a project.
 */
export function parseBoundaryRules(
  notes: Note[],
  presetId: DocRolePresetId = 'personal_doc',
  overrides?: Record<string, DocumentRole>
): BoundaryRule[] {
  const rules: BoundaryRule[] = [];
  const seen = new Set<string>();

  for (const note of notes) {
    const resolved = resolveNoteRole(note, presetId, overrides);
    if (resolved.role !== 'constraint') continue;

    const lines = note.content.split(/\r?\n/);
    for (const line of lines) {
      const m = line.match(/`?\b([A-Za-z_][A-Za-z0-9_-]*)\s*->\s*!([A-Za-z_][A-Za-z0-9_-]*)\b`?(?:\s*[:：—-]\s*(.+))?/);
      if (!m) continue;
      const src = m[1].toLowerCase();
      const dst = m[2].toLowerCase();
      const key = `${note.id}:${src}->!${dst}`;
      if (seen.has(key)) continue;
      seen.add(key);
      rules.push({
        id: `rule-${src}-not-${dst}-${rules.length + 1}`,
        sourceLayer: src,
        forbiddenTargetLayer: dst,
        ruleText: `${src} -> !${dst}`,
        rationale: (m[3] || `${src} 层禁止直接依赖 ${dst} 层`).trim(),
        sourceNoteId: note.id,
        sourceNotePath: note.mdRelPath,
      });
    }
  }

  return rules;
}

function matchesLayer(layer: string, filePath: string, qualifiedName: string): boolean {
  const normalizedPath = `/${filePath.toLowerCase().replace(/\\/g, '/')}/`;
  const normalizedQname = `::${qualifiedName.toLowerCase()}::`;
  const token = layer.toLowerCase();
  return (
    normalizedPath.includes(`/${token}/`) ||
    normalizedQname.includes(`::${token}::`)
  );
}

/**
 * Evaluate executable architecture redlines against actual dependency edges.
 */
export function evaluateArchitectureRedlines(
  state: WorkspaceState,
  projectId: string
): { rules: BoundaryRule[]; violations: RedlineViolation[] } {
  const presetId = state.docRolePreset ?? 'personal_doc';
  const overrides = state.docRoleOverrides;
  const projectNotes = state.notes.filter((n) => n.projectId === projectId);
  const rules = parseBoundaryRules(projectNotes, presetId, overrides);

  const projectSymbols = state.symbols.filter((s) => s.projectId === projectId);
  const symById = new Map(projectSymbols.map((s) => [s.id, s]));
  const fileById = new Map(
    state.sourceFiles.filter((f) => f.projectId === projectId).map((f) => [f.id, f.relPath])
  );
  const projectEdges = state.symbolEdges.filter(
    (e) => e.projectId === projectId && e.edgeKind !== 'TEMPORAL_COUPLE'
  );

  const violations: RedlineViolation[] = [];
  for (const edge of projectEdges) {
    const srcSym = symById.get(edge.srcSymbolId);
    const dstSym = symById.get(edge.dstSymbolId);
    if (!srcSym || !dstSym) continue;
    const srcPath = fileById.get(srcSym.fileId) || '';
    const dstPath = fileById.get(dstSym.fileId) || '';

    for (const rule of rules) {
      if (
        matchesLayer(rule.sourceLayer, srcPath, srcSym.qualifiedName) &&
        matchesLayer(rule.forbiddenTargetLayer, dstPath, dstSym.qualifiedName)
      ) {
        violations.push({
          id: `viol-${edge.id}-${rule.id}`,
          edgeId: edge.id,
          srcSymbolId: srcSym.id,
          dstSymbolId: dstSym.id,
          srcQname: srcSym.qualifiedName,
          dstQname: dstSym.qualifiedName,
          ruleText: rule.ruleText,
          rationale: rule.rationale,
          sourceNoteId: rule.sourceNoteId,
          sourceNotePath: rule.sourceNotePath,
        });
      }
    }
  }

  return { rules, violations };
}

export interface VerificationShieldInfo {
  symbolId: string;
  status: 'verified' | 'breached';
  noteIds: string[];
  noteTitles: string[];
  breachReason?: string;
}

/**
 * Compute per-symbol Verification Shield status:
 * - 'verified' (green shield) when covered by Verification notes and all anchors match
 * - 'breached' (amber breached shield) when the symbol's body_hash has drifted
 */
export function evaluateVerificationShields(
  state: WorkspaceState,
  projectId: string
): Record<string, VerificationShieldInfo> {
  const presetId = state.docRolePreset ?? 'personal_doc';
  const overrides = state.docRoleOverrides;
  const verificationNotes = state.notes.filter(
    (n) => n.projectId === projectId && resolveNoteRole(n, presetId, overrides).role === 'verification'
  );

  const driftedBySymbol = new Map<string, string>();
  for (const anchor of state.noteAnchors) {
    if (anchor.isDrifted) {
      driftedBySymbol.set(
        anchor.symbolId,
        anchor.driftSummary || '底层函数体 body_hash 已变更，原实测结论需重新复核'
      );
    }
  }

  const result: Record<string, VerificationShieldInfo> = {};

  for (const note of verificationNotes) {
    const scope = resolveDocScope(note, state);
    for (const symId of scope.symbolIds) {
      const driftReason = driftedBySymbol.get(symId);
      const existing = result[symId];
      if (!existing) {
        result[symId] = {
          symbolId: symId,
          status: driftReason ? 'breached' : 'verified',
          noteIds: [note.id],
          noteTitles: [note.title],
          breachReason: driftReason,
        };
      } else {
        if (!existing.noteIds.includes(note.id)) {
          existing.noteIds.push(note.id);
          existing.noteTitles.push(note.title);
        }
        if (driftReason) {
          existing.status = 'breached';
          existing.breachReason = driftReason;
        }
      }
    }
  }

  return result;
}

export interface HazardScarInfo {
  symbolId: string;
  count: number;
  notes: Array<{
    noteId: string;
    title: string;
    mdRelPath: string;
    summary: string;
  }>;
}

function extractHazardSnippet(markdown: string, fallbackTitle: string): string {
  const body = markdown.replace(/^---\r?\n[\s\S]*?\r?\n---\r?\n?/, '');
  const lines = body
    .split(/\r?\n/)
    .map((l) => l.trim())
    .filter((l) => l.length > 0 && !l.startsWith('#') && !l.startsWith('```'));
  const bullet = lines.find((l) => l.startsWith('- ') || l.startsWith('> ') || l.startsWith('1. '));
  const chosen = (bullet || lines[0] || fallbackTitle)
    .replace(/^[-*>\d.]+\s*/, '')
    .replace(/\[([^\]]+)\]\([^)]+\)/g, '$1')
    .replace(/\*\*/g, '')
    .replace(/`/g, '')
    .trim();
  return chosen.length > 68 ? `${chosen.slice(0, 68)}…` : chosen;
}

/**
 * Compute per-symbol Hazard Scar cards for Scar Mode ("雷区滤镜") and Inspector warnings.
 */
export function evaluateHazardScars(
  state: WorkspaceState,
  projectId: string
): Record<string, HazardScarInfo> {
  const presetId = state.docRolePreset ?? 'personal_doc';
  const overrides = state.docRoleOverrides;
  const hazardNotes = state.notes.filter(
    (n) => n.projectId === projectId && resolveNoteRole(n, presetId, overrides).role === 'hazard'
  );

  const result: Record<string, HazardScarInfo> = {};
  for (const note of hazardNotes) {
    const scope = resolveDocScope(note, state);
    const summary = extractHazardSnippet(note.content, note.title);
    for (const symId of scope.symbolIds) {
      if (!result[symId]) {
        result[symId] = { symbolId: symId, count: 0, notes: [] };
      }
      if (!result[symId].notes.some((n) => n.noteId === note.id)) {
        result[symId].notes.push({
          noteId: note.id,
          title: note.title,
          mdRelPath: note.mdRelPath,
          summary,
        });
        result[symId].count = result[symId].notes.length;
      }
    }
  }
  return result;
}

// ============================================================================
// Dual-Track CJK Overlapping Bigram + Exact Technical Symbol Search Engine
// ============================================================================

function toHalfWidth(input: string): string {
  return input.replace(/[\uFF01-\uFF5E]/g, (ch) =>
    String.fromCharCode(ch.charCodeAt(0) - 0xfee0)
  );
}

export interface DualTrackTokens {
  cjkBigrams: string[];
  exactSymbols: string[];
}

/**
 * Overlapping CJK Bigram + Exact Technical Symbol tokenizer:
 * - Splits CJK runs into overlapping 2-grams ("断线重连" -> ["断线","线重","重连"])
 *   so 2-character engineering terms ("死锁","红线","画布","重连") never miss like FTS5 trigram/unicode61.
 * - Preserves technical symbols (`C++`, `QGraphicsView`, `GitTracker::checkDrift`, `std::unique_ptr`)
 *   and splits camelCase / `::` sub-parts.
 */
export function tokenizeCjkBigram(text: string): DualTrackTokens {
  const normalized = toHalfWidth(text).toLowerCase();
  const cjkBigrams = new Set<string>();
  const exactSymbols = new Set<string>();

  // 1. Overlapping 2-grams for CJK runs
  const cjkRuns = normalized.match(/[\u4e00-\u9fff]+/g) || [];
  for (const run of cjkRuns) {
    if (run.length === 1) {
      cjkBigrams.add(run);
    } else {
      for (let i = 0; i < run.length - 1; i += 1) {
        cjkBigrams.add(run.slice(i, i + 2));
      }
    }
  }

  // 2. Technical ASCII tokens preserving C++, C#, ::, _, -, .
  const techMatches = normalized.match(/[a-z0-9_]+(?:\+\+|#|(?:(?:::|[./-])[a-z0-9_]+)*)/g) || [];
  for (const token of techMatches) {
    if (!token) continue;
    exactSymbols.add(token);
    if (token.includes('::')) {
      token.split('::').forEach((part) => {
        if (part.length >= 2) exactSymbols.add(part);
      });
    }
    if (token.includes('_')) {
      token.split('_').forEach((part) => {
        if (part.length >= 2) exactSymbols.add(part);
      });
    }
  }

  // Also preserve original camelCase sub-words from un-lowercased text
  const camelRuns = toHalfWidth(text).match(/[A-Za-z][A-Za-z0-9]*/g) || [];
  for (const word of camelRuns) {
    const parts = word.replace(/([a-z])([A-Z])/g, '$1 $2').toLowerCase().split(' ');
    if (parts.length > 1) {
      parts.forEach((p) => {
        if (p.length >= 2) exactSymbols.add(p);
      });
    }
  }

  return {
    cjkBigrams: Array.from(cjkBigrams),
    exactSymbols: Array.from(exactSymbols),
  };
}

export interface DualTrackSearchHit {
  entityType: 'symbol' | 'note' | 'file' | 'task' | 'inbox';
  entityId: string;
  projectId: string;
  title: string;
  snippet: string;
  role?: DocumentRole;
  score: number;
  matchTrack: 'exact_symbol' | 'cjk_bigram' | 'hybrid';
}

function scoreFieldMatch(
  queryRaw: string,
  queryTokens: DualTrackTokens,
  haystack: string
): { score: number; hitCjk: boolean; hitExact: boolean } {
  const hayLower = toHalfWidth(haystack).toLowerCase();
  const qLower = toHalfWidth(queryRaw).toLowerCase();
  let score = 0;
  let hitCjk = false;
  let hitExact = false;

  if (hayLower.includes(qLower)) {
    score += 40;
    if (/[\u4e00-\u9fff]/.test(qLower)) hitCjk = true;
    else hitExact = true;
  }

  const docTokens = tokenizeCjkBigram(haystack);
  const docCjkSet = new Set(docTokens.cjkBigrams);
  const docSymSet = new Set(docTokens.exactSymbols);

  if (queryTokens.cjkBigrams.length > 0) {
    let matched = 0;
    for (const bg of queryTokens.cjkBigrams) {
      if (docCjkSet.has(bg) || (bg.length === 1 && hayLower.includes(bg))) {
        matched += 1;
      }
    }
    if (matched > 0) {
      hitCjk = true;
      score += Math.round((matched / queryTokens.cjkBigrams.length) * 35);
    }
  }

  if (queryTokens.exactSymbols.length > 0) {
    let matched = 0;
    for (const sym of queryTokens.exactSymbols) {
      if (docSymSet.has(sym) || hayLower.includes(sym)) {
        matched += 1;
      }
    }
    if (matched > 0) {
      hitExact = true;
      score += Math.round((matched / queryTokens.exactSymbols.length) * 45);
    }
  }

  return { score, hitCjk, hitExact };
}

/**
 * Dual-track workspace search combining CJK Overlapping Bigram and Exact Technical Symbol matching.
 */
export function searchWorkspaceDualTrack(
  query: string,
  state: WorkspaceState,
  opts: { projectId?: string; roleFilter?: DocumentRole | 'all'; limit?: number } = {}
): DualTrackSearchHit[] {
  const trimmed = query.trim();
  if (!trimmed) return [];

  const qTokens = tokenizeCjkBigram(trimmed);
  const presetId = state.docRolePreset ?? 'personal_doc';
  const overrides = state.docRoleOverrides;
  const hits: DualTrackSearchHit[] = [];

  const resolveTrack = (hitCjk: boolean, hitExact: boolean): 'exact_symbol' | 'cjk_bigram' | 'hybrid' => {
    if (hitCjk && hitExact) return 'hybrid';
    return hitCjk ? 'cjk_bigram' : 'exact_symbol';
  };

  for (const sym of state.symbols) {
    if (opts.projectId && sym.projectId !== opts.projectId) continue;
    if (opts.roleFilter && opts.roleFilter !== 'all') continue;
    const text = `${sym.shortName} ${sym.qualifiedName} ${sym.signature} ${sym.bodyCode}`;
    const res = scoreFieldMatch(trimmed, qTokens, text);
    if (res.score >= 30) {
      hits.push({
        entityType: 'symbol',
        entityId: sym.id,
        projectId: sym.projectId,
        title: sym.shortName,
        snippet: sym.qualifiedName,
        score: res.score + (sym.qualifiedName.toLowerCase().includes(trimmed.toLowerCase()) ? 15 : 0),
        matchTrack: resolveTrack(res.hitCjk, res.hitExact),
      });
    }
  }

  for (const note of state.notes) {
    if (opts.projectId && note.projectId !== opts.projectId) continue;
    const resolved = resolveNoteRole(note, presetId, overrides);
    if (opts.roleFilter && opts.roleFilter !== 'all' && resolved.role !== opts.roleFilter) {
      continue;
    }
    const text = `${note.title} ${note.mdRelPath} ${note.tags.join(' ')} ${note.content}`;
    const res = scoreFieldMatch(trimmed, qTokens, text);
    if (res.score >= 30) {
      hits.push({
        entityType: 'note',
        entityId: note.id,
        projectId: note.projectId,
        title: note.title,
        snippet: note.mdRelPath,
        role: resolved.role,
        score: res.score + (resolved.role === 'hazard' || resolved.role === 'constraint' ? 5 : 0),
        matchTrack: resolveTrack(res.hitCjk, res.hitExact),
      });
    }
  }

  for (const file of state.sourceFiles) {
    if (opts.projectId && file.projectId !== opts.projectId) continue;
    if (opts.roleFilter && opts.roleFilter !== 'all') continue;
    const res = scoreFieldMatch(trimmed, qTokens, `${file.relPath} ${file.language}`);
    if (res.score >= 30) {
      hits.push({
        entityType: 'file',
        entityId: file.id,
        projectId: file.projectId,
        title: file.relPath,
        snippet: `${file.language.toUpperCase()} · ${file.commitChurn} 次提交`,
        score: res.score,
        matchTrack: resolveTrack(res.hitCjk, res.hitExact),
      });
    }
  }

  for (const task of state.tasks) {
    if (opts.projectId && task.projectId !== opts.projectId) continue;
    if (opts.roleFilter && opts.roleFilter !== 'all') continue;
    const res = scoreFieldMatch(trimmed, qTokens, `${task.title} ${task.gitBranch} ${task.gitTag || ''}`);
    if (res.score >= 30) {
      hits.push({
        entityType: 'task',
        entityId: task.id,
        projectId: task.projectId,
        title: task.title,
        snippet: `${task.status} · ${task.gitBranch}`,
        score: res.score,
        matchTrack: resolveTrack(res.hitCjk, res.hitExact),
      });
    }
  }

  for (const item of state.inboxItems) {
    if (opts.projectId && item.suggestedProjId !== opts.projectId) continue;
    if (opts.roleFilter && opts.roleFilter !== 'all') continue;
    const res = scoreFieldMatch(trimmed, qTokens, `${item.title} ${item.content}`);
    if (res.score >= 30) {
      hits.push({
        entityType: 'inbox',
        entityId: item.id,
        projectId: item.suggestedProjId,
        title: item.title,
        snippet: `案头收集箱 · ${item.itemType.toUpperCase()}`,
        score: res.score,
        matchTrack: resolveTrack(res.hitCjk, res.hitExact),
      });
    }
  }

  hits.sort((a, b) => b.score - a.score);
  return hits.slice(0, opts.limit ?? 14);
}

// ============================================================================
// Security-Hardened Local MCP Guard (Anti-DNS-Rebinding + Bearer Token + 2026 Annotations)
// ============================================================================

export interface McpToolAnnotations {
  readOnlyHint: boolean;
  destructiveHint: boolean;
  idempotentHint: boolean;
  openWorldHint: boolean;
}

export interface McpHttpSecurityRequest {
  host: string;
  origin?: string;
  authorization?: string;
  expectedPort: number;
  expectedToken: string;
}

export interface McpHttpSecurityDecision {
  ok: boolean;
  status: 200 | 401 | 403;
  code: 'OK' | 'DNS_REBINDING_BLOCKED' | 'ORIGIN_FORBIDDEN' | 'UNAUTHORIZED';
  reason: string;
}

function constantTimeEquals(a: string, b: string): boolean {
  if (a.length !== b.length) return false;
  let diff = 0;
  for (let i = 0; i < a.length; i += 1) {
    diff |= a.charCodeAt(i) ^ b.charCodeAt(i);
  }
  return diff === 0;
}

/**
 * Generate a high-entropy runtime session Bearer token (never hardcoded, never written to localStorage).
 */
export function generateSessionBearerToken(): string {
  const bytes = new Uint8Array(24);
  if (typeof globalThis.crypto !== 'undefined' && globalThis.crypto.getRandomValues) {
    globalThis.crypto.getRandomValues(bytes);
  } else {
    for (let i = 0; i < bytes.length; i += 1) {
      bytes[i] = Math.floor(Math.random() * 256);
    }
  }
  const hex = Array.from(bytes, (b) => b.toString(16).padStart(2, '0')).join('');
  return `clb_${hex}`;
}

/**
 * Validate inbound local Streamable HTTP MCP requests against:
 * 1. Fixed loopback Host allowlist (`127.0.0.1:<port>`, `localhost:<port>`, `[::1]:<port>`)
 *    - Explicitly defends against DNS Rebinding even when `Origin === Host`!
 * 2. Fixed loopback Origin allowlist whenever an Origin header is supplied.
 * 3. Constant-time `Authorization: Bearer <token>` verification.
 */
export function validateMcpHttpSecurity(req: McpHttpSecurityRequest): McpHttpSecurityDecision {
  const port = req.expectedPort;
  const allowedHosts = new Set([
    `127.0.0.1:${port}`,
    `localhost:${port}`,
    `[::1]:${port}`,
  ]);

  const normalizedHost = (req.host || '').trim().toLowerCase();
  if (!allowedHosts.has(normalizedHost)) {
    return {
      ok: false,
      status: 403,
      code: 'DNS_REBINDING_BLOCKED',
      reason: `HTTP 403 Forbidden: Host "${req.host || '(empty)'}" 不在固定本机回环白名单内，已拦截疑似 DNS 重绑定请求。`,
    };
  }

  const rawOrigin = (req.origin || '').trim();
  if (rawOrigin) {
    const allowedOrigins = new Set([
      `http://127.0.0.1:${port}`,
      `http://localhost:${port}`,
      `http://[::1]:${port}`,
    ]);
    if (!allowedOrigins.has(rawOrigin.toLowerCase())) {
      return {
        ok: false,
        status: 403,
        code: 'ORIGIN_FORBIDDEN',
        reason: `HTTP 403 Forbidden: Origin "${rawOrigin}" 不在允许的本机回环来源内，拒绝跨站访问。`,
      };
    }
  }

  const authHeader = (req.authorization || '').trim();
  const match = authHeader.match(/^Bearer\s+(.+)$/i);
  const providedToken = match ? match[1].trim() : '';
  if (!providedToken || !req.expectedToken || !constantTimeEquals(providedToken, req.expectedToken)) {
    return {
      ok: false,
      status: 401,
      code: 'UNAUTHORIZED',
      reason: 'HTTP 401 Unauthorized: 缺少或无效的本机高熵 Bearer 令牌。',
    };
  }

  return {
    ok: true,
    status: 200,
    code: 'OK',
    reason: '回环白名单 (Host/Origin) 与高熵 Bearer 令牌校验通过。',
  };
}
