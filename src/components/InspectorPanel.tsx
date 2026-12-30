import { useMemo, useState } from 'react';
import {
  AlertTriangle,
  CheckCircle2,
  Code2,
  Crosshair,
  Download,
  FileDiff,
  FileText,
  GitCommitHorizontal,
  Link2,
  ShieldAlert,
  ShieldCheck,
  ShieldOff,
  X,
} from 'lucide-react';
import {
  computeSymbolImpact,
  getDriftedAnchorForSymbol,
  getNotesForSymbol,
  parseCodeLinks,
} from '../core/graphEngine';
import {
  DOCUMENT_ROLE_META,
  resolveNoteRole,
  type HazardScarInfo,
  type RedlineViolation,
  type VerificationShieldInfo,
} from '../core/knowledgeEngine';
import { resolveDocScope } from '../core/releaseChecklist';
import type { DocumentRole, Note, WorkspaceState } from '../core/models';
import { downloadTextFile } from '../core/storage';

interface InspectorPanelProps {
  state: WorkspaceState;
  selectedSymbolId: string | null;
  activeNoteId: string | null;
  activeInspectorTab: 'code' | 'note';
  redlineViolations: RedlineViolation[];
  verificationShields: Record<string, VerificationShieldInfo>;
  hazardScars: Record<string, HazardScarInfo>;
  onChangeInspectorTab: (tab: 'code' | 'note') => void;
  onSelectSymbolByQname: (qname: string) => void;
  onSelectSymbolId: (symbolId: string) => void;
  onSelectNote: (noteId: string) => void;
  onHighlightDocScope: (noteId: string) => void;
  onSyncDriftAnchor: (anchorId: string) => void;
  onUpdateNoteContent: (noteId: string, title: string, content: string) => void;
  onOverrideNoteRole: (noteId: string, role: DocumentRole | 'auto') => void;
  onClose: () => void;
}

export function InspectorPanel({
  state,
  selectedSymbolId,
  activeNoteId,
  activeInspectorTab,
  redlineViolations,
  verificationShields,
  hazardScars,
  onChangeInspectorTab,
  onSelectSymbolByQname,
  onSelectSymbolId,
  onSelectNote,
  onHighlightDocScope,
  onSyncDriftAnchor,
  onUpdateNoteContent,
  onOverrideNoteRole,
  onClose,
}: InspectorPanelProps) {
  const [previewMarkdown, setPreviewMarkdown] = useState(true);

  const projectSymbols = state.symbols.filter(
    (s) => s.projectId === state.activeProjectId
  );
  const symbol =
    projectSymbols.find((s) => s.id === selectedSymbolId) || projectSymbols[0];
  const file = symbol
    ? state.sourceFiles.find((f) => f.id === symbol.fileId)
    : undefined;
  const impact = symbol
    ? computeSymbolImpact(symbol.id, state.symbolEdges, state.symbols)
    : null;
  const driftedAnchor = getDriftedAnchorForSymbol(symbol?.id, state.noteAnchors);

  const projectNotes = state.notes.filter(
    (n) => n.projectId === state.activeProjectId
  );
  const symbolNotes = getNotesForSymbol(symbol?.id, state.notes, state.noteAnchors);
  const currentNote: Note | undefined =
    projectNotes.find((n) => n.id === activeNoteId) ||
    symbolNotes[0] ||
    projectNotes[0];

  const symbolShield = symbol ? verificationShields[symbol.id] : undefined;
  const symbolHazard = symbol ? hazardScars[symbol.id] : undefined;
  const symbolRedlines = symbol
    ? redlineViolations.filter(
        (v) => v.srcSymbolId === symbol.id || v.dstSymbolId === symbol.id
      )
    : [];
  const resolvedCurrentNoteRole = currentNote
    ? resolveNoteRole(
        currentNote,
        state.docRolePreset ?? 'personal_doc',
        state.docRoleOverrides
      )
    : null;
  const manualOverrideForNote = currentNote
    ? state.docRoleOverrides?.[currentNote.id]
    : undefined;

  const codeLinksInNote = currentNote ? parseCodeLinks(currentNote.content) : [];

  const docScope = useMemo(
    () => resolveDocScope(currentNote, state),
    [currentNote, state]
  );

  const matchedDiffs = useMemo(() => {
    if (!currentNote || docScope.filePaths.length === 0) return [];
    return state.fileDiffs.filter(
      (d) =>
        d.projectId === state.activeProjectId &&
        docScope.filePaths.includes(d.relPath)
    );
  }, [currentNote, docScope.filePaths, state.activeProjectId, state.fileDiffs]);

  const matchedCommits = useMemo(() => {
    if (!currentNote || docScope.filePaths.length === 0) return [];
    const scopeSet = new Set(docScope.filePaths);
    return state.gitCommits
      .filter(
        (c) =>
          c.projectId === state.activeProjectId &&
          c.changedFiles.some((f) => scopeSet.has(f))
      )
      .slice(0, 4);
  }, [currentNote, docScope.filePaths, state.activeProjectId, state.gitCommits]);

  const handleInsertAnchor = () => {
    if (!currentNote || !symbol) return;
    const anchorSnippet = `\n- 关联符号：[${symbol.shortName}](code://${symbol.qualifiedName})`;
    onUpdateNoteContent(
      currentNote.id,
      currentNote.title,
      `${currentNote.content}${anchorSnippet}`
    );
  };

  return (
    <aside
      aria-label="代码与知识库检查器"
      className="w-full lg:w-[368px] xl:w-[388px] shrink-0 bg-white dark:bg-slate-900 border-l border-slate-200 dark:border-slate-800 flex flex-col h-full overflow-hidden"
    >
      {/* Inspector Header & Tabs */}
      <div className="px-4 py-2.5 border-b border-slate-200 dark:border-slate-800 flex items-center justify-between gap-2">
        <div
          role="tablist"
          aria-label="检查器视图"
          className="flex items-center gap-1 p-1 bg-slate-100 dark:bg-slate-800 rounded-lg"
        >
          <button
            type="button"
            role="tab"
            aria-selected={activeInspectorTab === 'code'}
            onClick={() => onChangeInspectorTab('code')}
            className={`px-3 py-1 text-xs font-medium rounded-md transition-colors flex items-center gap-1.5 whitespace-nowrap cursor-pointer ${
              activeInspectorTab === 'code'
                ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
            }`}
          >
            <Code2 className="w-3.5 h-3.5" />
            源码定位
          </button>
          <button
            type="button"
            role="tab"
            aria-selected={activeInspectorTab === 'note'}
            onClick={() => onChangeInspectorTab('note')}
            className={`px-3 py-1 text-xs font-medium rounded-md transition-colors flex items-center gap-1.5 whitespace-nowrap cursor-pointer ${
              activeInspectorTab === 'note'
                ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
            }`}
          >
            <FileText className="w-3.5 h-3.5" />
            知识库与 Diff
          </button>
        </div>

        <button
          type="button"
          onClick={onClose}
          aria-label="折叠右侧检查器"
          className="p-1.5 text-slate-400 hover:text-slate-700 dark:hover:text-slate-200 rounded-md cursor-pointer"
        >
          <X className="w-4 h-4" />
        </button>
      </div>

      {/* Tab 1: Code Previewer & Impact Analysis */}
      {activeInspectorTab === 'code' && symbol && file ? (
        <div className="flex-1 overflow-y-auto p-4 space-y-5">
          {/* Symbol Meta */}
          <div className="space-y-1">
            <h2 className="text-sm font-semibold text-slate-900 dark:text-slate-100 font-mono break-all">
              {symbol.qualifiedName}
            </h2>
            <div className="flex items-center flex-wrap gap-x-2 gap-y-1 text-xs text-slate-500 dark:text-slate-400 font-mono tabular-nums">
              <span>{file.relPath}</span>
              <span aria-hidden="true">·</span>
              <span>
                L{symbol.startLine}–L{symbol.endLine}
              </span>
              <span aria-hidden="true">·</span>
              <span>body_hash #{symbol.bodyHash}</span>
            </div>
          </div>

          {/* Doc-Drift Alert & One-Click Sync */}
          {driftedAnchor ? (
            <div className="p-3.5 rounded-xl border border-amber-300 dark:border-amber-700 bg-amber-50/70 dark:bg-amber-950/30 space-y-2.5">
              <div className="flex items-start justify-between gap-2">
                <div className="flex items-center gap-1.5 text-xs font-semibold text-amber-800 dark:text-amber-300">
                  <AlertTriangle className="w-4 h-4 shrink-0" />
                  <span>检测到文档过期（Doc-Drift）</span>
                </div>
                <span className="text-[11px] font-mono text-amber-700 dark:text-amber-400 tabular-nums">
                  {driftedAnchor.anchoredCommit} → HEAD
                </span>
              </div>
              <p className="text-xs text-amber-900/90 dark:text-amber-200/90 leading-relaxed">
                {driftedAnchor.driftSummary ||
                  '关联代码符号的函数体哈希已发生变化，建议复核并同步笔记锚点。'}
              </p>
              <div className="flex items-center justify-between text-[11px] font-mono text-amber-800 dark:text-amber-300">
                <span>原哈希 #{driftedAnchor.anchoredBodyHash}</span>
                <span>新哈希 #{symbol.bodyHash}</span>
              </div>
              <div className="flex items-center gap-2 pt-1">
                <button
                  type="button"
                  onClick={() => onSyncDriftAnchor(driftedAnchor.id)}
                  className="px-3 py-1.5 text-xs font-semibold rounded-lg bg-amber-600 hover:bg-amber-700 text-white transition-colors cursor-pointer whitespace-nowrap"
                >
                  同步文档锚点
                </button>
                <button
                  type="button"
                  onClick={() => {
                    onSelectNote(driftedAnchor.noteId);
                    onHighlightDocScope(driftedAnchor.noteId);
                    onChangeInspectorTab('note');
                  }}
                  className="px-3 py-1.5 text-xs font-medium rounded-lg border border-amber-300 dark:border-amber-700 text-amber-900 dark:text-amber-200 hover:bg-amber-100/60 dark:hover:bg-amber-900/40 transition-colors cursor-pointer whitespace-nowrap"
                >
                  核对关联文档
                </button>
              </div>
            </div>
          ) : (
            <div className="flex items-center gap-2 text-xs text-emerald-700 dark:text-emerald-400">
              <CheckCircle2 className="w-4 h-4 shrink-0" />
              <span>语义锚点与当前代码 body_hash 保持一致</span>
            </div>
          )}

          {/* Live Knowledge Cards: Verification Shield, Architecture Redlines, Hazard Scars */}
          {(symbolShield || symbolRedlines.length > 0 || symbolHazard) && (
            <div className="space-y-2.5" data-testid="inspector-live-knowledge">
              {symbolShield && (
                <div
                  className={`p-3 rounded-xl border text-xs space-y-1.5 ${
                    symbolShield.status === 'verified'
                      ? 'border-emerald-200 dark:border-emerald-900 bg-emerald-50/50 dark:bg-emerald-950/20'
                      : 'border-amber-300 dark:border-amber-800 bg-amber-50/60 dark:bg-amber-950/25'
                  }`}
                >
                  <div className="flex items-center justify-between gap-2">
                    <span
                      className={`font-semibold inline-flex items-center gap-1.5 ${
                        symbolShield.status === 'verified'
                          ? 'text-emerald-700 dark:text-emerald-400'
                          : 'text-amber-700 dark:text-amber-300'
                      }`}
                    >
                      {symbolShield.status === 'verified' ? (
                        <ShieldCheck className="w-3.5 h-3.5 shrink-0" />
                      ) : (
                        <ShieldAlert className="w-3.5 h-3.5 shrink-0" />
                      )}
                      {symbolShield.status === 'verified' ? '验证绿盾有效' : '验证绿盾已被击穿'}
                    </span>
                    <button
                      type="button"
                      onClick={() => {
                        onSelectNote(symbolShield.noteIds[0]);
                        onHighlightDocScope(symbolShield.noteIds[0]);
                        onChangeInspectorTab('note');
                      }}
                      className="text-[11px] font-medium text-blue-600 dark:text-blue-400 hover:underline cursor-pointer whitespace-nowrap"
                    >
                      查看验证记录
                    </button>
                  </div>
                  <p className="text-slate-700 dark:text-slate-300 leading-relaxed">
                    {symbolShield.status === 'verified'
                      ? `已由「${symbolShield.noteTitles.join('、')}」实测验证且锚定哈希一致。`
                      : symbolShield.breachReason || '关联代码发生实质变更，原验证结论已失效。'}
                  </p>
                </div>
              )}

              {symbolRedlines.map((viol) => (
                <div
                  key={viol.id}
                  className="p-3 rounded-xl border border-red-300 dark:border-red-900 bg-red-50/60 dark:bg-red-950/25 text-xs space-y-1.5"
                >
                  <div className="flex items-center justify-between gap-2">
                    <span className="font-semibold text-red-700 dark:text-red-400 inline-flex items-center gap-1.5">
                      <ShieldOff className="w-3.5 h-3.5 shrink-0" />
                      架构红线越界 · {viol.ruleText}
                    </span>
                    <button
                      type="button"
                      onClick={() => {
                        onSelectNote(viol.sourceNoteId);
                        onHighlightDocScope(viol.sourceNoteId);
                        onChangeInspectorTab('note');
                      }}
                      className="text-[11px] font-medium text-red-700 dark:text-red-300 hover:underline cursor-pointer whitespace-nowrap"
                    >
                      查看 {viol.sourceNotePath}
                    </button>
                  </div>
                  <p className="text-red-900/90 dark:text-red-200/90 leading-relaxed">
                    {viol.rationale}
                  </p>
                </div>
              ))}

              {symbolHazard && (
                <div className="p-3 rounded-xl border border-amber-200 dark:border-amber-900/80 bg-amber-50/40 dark:bg-amber-950/20 text-xs space-y-1.5">
                  <div className="flex items-center justify-between gap-2">
                    <span className="font-semibold text-amber-800 dark:text-amber-300 inline-flex items-center gap-1.5">
                      <AlertTriangle className="w-3.5 h-3.5 shrink-0" />
                      历史踩坑雷区 ({symbolHazard.count})
                    </span>
                    <button
                      type="button"
                      onClick={() => {
                        onSelectNote(symbolHazard.notes[0].noteId);
                        onHighlightDocScope(symbolHazard.notes[0].noteId);
                        onChangeInspectorTab('note');
                      }}
                      className="text-[11px] font-medium text-blue-600 dark:text-blue-400 hover:underline cursor-pointer whitespace-nowrap"
                    >
                      打开雷区卡
                    </button>
                  </div>
                  {symbolHazard.notes.map((hn) => (
                    <p
                      key={hn.noteId}
                      className="text-slate-700 dark:text-slate-300 leading-relaxed"
                    >
                      · {hn.summary}
                    </p>
                  ))}
                </div>
              )}
            </div>
          )}

          {/* Read-only Syntax-Formatted Source Preview */}
          <div className="rounded-xl border border-slate-200 dark:border-slate-800 bg-slate-50 dark:bg-slate-950 overflow-hidden">
            <div className="px-3 py-2 border-b border-slate-200 dark:border-slate-800 flex items-center justify-between text-xs text-slate-500 dark:text-slate-400 font-mono">
              <span>{file.relPath}</span>
              <span>{file.language.toUpperCase()}</span>
            </div>
            <pre className="p-3 text-xs leading-relaxed font-mono overflow-x-auto text-slate-800 dark:text-slate-200">
              {file.sourceCode.split('\n').map((line, idx) => {
                const lineNum = idx + 1;
                const inRange =
                  lineNum >= symbol.startLine && lineNum <= symbol.endLine;
                return (
                  <div
                    key={lineNum}
                    className={`flex gap-3 px-1.5 -mx-1.5 rounded-xs ${
                      inRange ? 'bg-blue-500/10 dark:bg-blue-400/15' : ''
                    }`}
                  >
                    <span className="w-6 text-right text-slate-400 dark:text-slate-600 select-none shrink-0 tabular-nums">
                      {lineNum}
                    </span>
                    <span className="whitespace-pre">{line}</span>
                  </div>
                );
              })}
            </pre>
          </div>

          {/* Impact Analysis (Callers, Callees, Temporal Coupling) */}
          {impact && (
            <div className="space-y-3 pt-2 border-t border-slate-200 dark:border-slate-800">
              <div className="flex items-center justify-between">
                <h3 className="text-xs font-semibold text-slate-900 dark:text-slate-100">
                  影响面与度中心性
                </h3>
                <span className="text-xs font-mono tabular-nums text-slate-500 dark:text-slate-400">
                  总度 {impact.totalDegree} · {impact.isGodNode ? '核心枢纽类' : '普通节点'}
                </span>
              </div>

              <div className="grid grid-cols-1 gap-2.5">
                <div>
                  <div className="text-[11px] font-medium text-slate-500 dark:text-slate-400 mb-1">
                    上游调用方 ({impact.upstreamCallers.length})
                  </div>
                  {impact.upstreamCallers.length === 0 ? (
                    <p className="text-xs text-slate-400">无上游直接调用</p>
                  ) : (
                    <div className="space-y-1">
                      {impact.upstreamCallers.map(({ symbol: caller, edge }) => (
                        <button
                          key={edge.id}
                          type="button"
                          onClick={() => onSelectSymbolId(caller.id)}
                          className="w-full text-left px-2.5 py-1.5 rounded-lg border border-slate-200 dark:border-slate-800 hover:border-blue-400 text-xs flex items-center justify-between gap-2 cursor-pointer"
                        >
                          <span className="font-mono truncate text-slate-800 dark:text-slate-200">
                            {caller.shortName}
                          </span>
                          <span className="text-[11px] text-slate-500 shrink-0">
                            {edge.label}
                          </span>
                        </button>
                      ))}
                    </div>
                  )}
                </div>

                <div>
                  <div className="text-[11px] font-medium text-slate-500 dark:text-slate-400 mb-1">
                    下游依赖 ({impact.downstreamCallees.length})
                  </div>
                  {impact.downstreamCallees.length === 0 ? (
                    <p className="text-xs text-slate-400">无下游直接依赖</p>
                  ) : (
                    <div className="space-y-1">
                      {impact.downstreamCallees.map(({ symbol: callee, edge }) => (
                        <button
                          key={edge.id}
                          type="button"
                          onClick={() => onSelectSymbolId(callee.id)}
                          className="w-full text-left px-2.5 py-1.5 rounded-lg border border-slate-200 dark:border-slate-800 hover:border-blue-400 text-xs flex items-center justify-between gap-2 cursor-pointer"
                        >
                          <span className="font-mono truncate text-slate-800 dark:text-slate-200">
                            {callee.shortName}
                          </span>
                          <span className="text-[11px] text-slate-500 shrink-0">
                            {edge.label}
                          </span>
                        </button>
                      ))}
                    </div>
                  )}
                </div>

                {impact.temporalCouples.length > 0 && (
                  <div>
                    <div className="text-[11px] font-medium text-red-600 dark:text-red-400 mb-1">
                      近 90 天时间耦合 ({impact.temporalCouples.length})
                    </div>
                    <div className="space-y-1">
                      {impact.temporalCouples.map(({ symbol: peer, edge }) => (
                        <button
                          key={edge.id}
                          type="button"
                          onClick={() => onSelectSymbolId(peer.id)}
                          className="w-full text-left px-2.5 py-1.5 rounded-lg border border-red-200 dark:border-red-900/70 hover:border-red-400 text-xs flex items-center justify-between gap-2 cursor-pointer"
                        >
                          <span className="font-mono truncate text-slate-800 dark:text-slate-200">
                            {peer.shortName}
                          </span>
                          <span className="text-[11px] text-red-600 dark:text-red-400 font-mono tabular-nums shrink-0">
                            {Math.round(edge.weight * 100)}% 共变
                          </span>
                        </button>
                      ))}
                    </div>
                  </div>
                )}
              </div>
            </div>
          )}
        </div>
      ) : activeInspectorTab === 'note' ? (
        /* Tab 2: Markdown Vault + Bound Code Git Diff Split */
        <div className="flex-1 overflow-y-auto p-4 space-y-4">
          {/* Note selector + Doc-Scope Trigger */}
          <div className="space-y-2">
            <div className="flex items-center justify-between gap-2">
              <label
                htmlFor="note-selector"
                className="text-xs font-medium text-slate-500 dark:text-slate-400"
              >
                本地知识库文档 (.md Vault)
              </label>
              {currentNote && (
                <button
                  type="button"
                  onClick={() => onHighlightDocScope(currentNote.id)}
                  className="text-[11px] font-medium text-blue-600 dark:text-blue-400 hover:underline inline-flex items-center gap-1 whitespace-nowrap cursor-pointer"
                >
                  <Crosshair className="w-3 h-3" />
                  画布圈定范围
                </button>
              )}
            </div>
            <select
              id="note-selector"
              value={currentNote?.id || ''}
              onChange={(e) => {
                onSelectNote(e.target.value);
                onHighlightDocScope(e.target.value);
              }}
              className="w-full px-3 py-2 text-xs font-medium bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100 cursor-pointer"
            >
              {projectNotes.map((n) => (
                <option key={n.id} value={n.id}>
                  {n.mdRelPath} — {n.title}
                </option>
              ))}
            </select>
          </div>

          {currentNote ? (
            <>
              <div className="flex items-center justify-between gap-2 text-xs text-slate-500 dark:text-slate-400">
                <span className="font-mono truncate">{currentNote.mdRelPath}</span>
                <div className="flex items-center gap-2 shrink-0">
                  <button
                    type="button"
                    onClick={() => setPreviewMarkdown((v) => !v)}
                    className="text-blue-600 dark:text-blue-400 font-medium hover:underline cursor-pointer whitespace-nowrap"
                  >
                    {previewMarkdown ? '编辑源码' : '渲染预览'}
                  </button>
                  <button
                    type="button"
                    onClick={() =>
                      downloadTextFile(
                        currentNote.mdRelPath.split('/').pop() || 'note.md',
                        currentNote.content,
                        'text/markdown;charset=utf-8'
                      )
                    }
                    aria-label="导出 Markdown 文件"
                    className="p-1 text-slate-500 hover:text-slate-900 dark:hover:text-slate-100 cursor-pointer"
                  >
                    <Download className="w-3.5 h-3.5" />
                  </button>
                </div>
              </div>

              {/* Zero-invasive Abstract Document Role Selector */}
              {resolvedCurrentNoteRole && (
                <div className="flex items-center justify-between gap-2 px-3 py-2 rounded-lg bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 text-xs">
                  <div className="min-w-0">
                    <label
                      htmlFor="note-role-override"
                      className="font-medium text-slate-700 dark:text-slate-200"
                    >
                      文档角色
                    </label>
                    <span className="ml-1.5 text-[11px] text-slate-400">
                      {resolvedCurrentNoteRole.source === 'manual'
                        ? '本地手动指定'
                        : resolvedCurrentNoteRole.source === 'frontmatter'
                        ? 'Frontmatter/标签'
                        : resolvedCurrentNoteRole.source === 'preset'
                        ? '项目预设匹配'
                        : '默认'}
                    </span>
                  </div>
                  <select
                    id="note-role-override"
                    value={manualOverrideForNote || 'auto'}
                    onChange={(e) =>
                      onOverrideNoteRole(
                        currentNote.id,
                        e.target.value as DocumentRole | 'auto'
                      )
                    }
                    className="px-2 py-1 text-xs font-medium bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-700 rounded-md text-slate-800 dark:text-slate-100 cursor-pointer"
                  >
                    <option value="auto">
                      自动（{DOCUMENT_ROLE_META[resolvedCurrentNoteRole.role].label}）
                    </option>
                    {(Object.keys(DOCUMENT_ROLE_META) as DocumentRole[]).map((roleKey) => (
                      <option key={roleKey} value={roleKey}>
                        指定为：{DOCUMENT_ROLE_META[roleKey].label}
                      </option>
                    ))}
                  </select>
                </div>
              )}

              {/* Markdown Preview / Editor */}
              {previewMarkdown ? (
                <div className="rounded-xl border border-slate-200 dark:border-slate-800 bg-slate-50/70 dark:bg-slate-950 p-3.5 space-y-2 text-sm leading-relaxed text-slate-800 dark:text-slate-200 max-h-[290px] overflow-y-auto">
                  {currentNote.content.split('\n').map((line, i) => {
                    if (line.startsWith('# ')) {
                      return (
                        <h3
                          key={i}
                          className="text-sm font-bold text-slate-900 dark:text-slate-100 pt-0.5"
                        >
                          {line.slice(2)}
                        </h3>
                      );
                    }
                    if (line.startsWith('## ')) {
                      return (
                        <h4
                          key={i}
                          className="text-xs font-semibold text-slate-900 dark:text-slate-100 pt-1"
                        >
                          {line.slice(3)}
                        </h4>
                      );
                    }
                    if (line.trim() === '---') {
                      return (
                        <div
                          key={i}
                          className="border-t border-slate-200 dark:border-slate-800 my-1"
                        />
                      );
                    }
                    if (
                      line.startsWith('bind_files:') ||
                      line.startsWith('bind_symbols:') ||
                      line.startsWith('  - ')
                    ) {
                      return (
                        <div
                          key={i}
                          className="text-[11px] font-mono text-slate-500 dark:text-slate-400"
                        >
                          {line}
                        </div>
                      );
                    }
                    if (!line.trim()) return <div key={i} className="h-0.5" />;

                    const parts = line.split(/(\[[^\]]+\]\(code:\/\/[^)]+\)|\*\*[^*]+\*\*|`[^`]+`)/g);
                    return (
                      <p key={i} className="text-xs leading-relaxed">
                        {parts.map((part, pIdx) => {
                          const linkMatch = part.match(/^\[([^\]]+)\]\(code:\/\/([^)]+)\)$/);
                          if (linkMatch) {
                            return (
                              <button
                                key={pIdx}
                                type="button"
                                onClick={() => onSelectSymbolByQname(linkMatch[2])}
                                className="inline-flex items-center gap-1 mx-0.5 px-1.5 py-0.5 rounded bg-blue-50 dark:bg-blue-950/70 text-blue-700 dark:text-blue-300 font-mono text-[11px] hover:underline cursor-pointer"
                              >
                                <Link2 className="w-3 h-3" />
                                {linkMatch[1]}
                              </button>
                            );
                          }
                          const boldMatch = part.match(/^\*\*([^*]+)\*\*$/);
                          if (boldMatch) {
                            return (
                              <strong
                                key={pIdx}
                                className="font-semibold text-slate-900 dark:text-slate-100"
                              >
                                {boldMatch[1]}
                              </strong>
                            );
                          }
                          const codeMatch = part.match(/^`([^`]+)`$/);
                          if (codeMatch) {
                            return (
                              <code
                                key={pIdx}
                                className="px-1 py-0.5 rounded bg-slate-200/70 dark:bg-slate-800 font-mono text-[11px] text-slate-800 dark:text-slate-200"
                              >
                                {codeMatch[1]}
                              </code>
                            );
                          }
                          return <span key={pIdx}>{part}</span>;
                        })}
                      </p>
                    );
                  })}
                </div>
              ) : (
                <div className="space-y-2.5">
                  <input
                    type="text"
                    value={currentNote.title}
                    onChange={(e) =>
                      onUpdateNoteContent(
                        currentNote.id,
                        e.target.value,
                        currentNote.content
                      )
                    }
                    aria-label="文档标题"
                    className="w-full px-3 py-2 text-sm font-semibold bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                  />
                  <textarea
                    rows={10}
                    value={currentNote.content}
                    onChange={(e) =>
                      onUpdateNoteContent(
                        currentNote.id,
                        currentNote.title,
                        e.target.value
                      )
                    }
                    aria-label="Markdown 正文内容"
                    className="w-full p-3 text-xs font-mono leading-relaxed bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                  />
                </div>
              )}

              {/* Quick Anchor Insertion + Scope Metrics */}
              <div className="flex items-center justify-between gap-2">
                <button
                  type="button"
                  onClick={handleInsertAnchor}
                  className="px-2.5 py-1.5 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-200 hover:bg-slate-50 dark:hover:bg-slate-800 cursor-pointer whitespace-nowrap"
                >
                  插入当前符号锚点
                </button>
                <span className="text-[11px] text-slate-500 dark:text-slate-400 font-mono tabular-nums">
                  {docScope.filePaths.length} 文件 · {docScope.nodeIds.length} 节点 ·{' '}
                  {codeLinksInNote.length} 锚点
                </span>
              </div>

              {/* Bound Files & Document-Linked Git Diff Panel */}
              <section
                data-testid="doc-diff-panel"
                aria-label="文档关联代码 Git 变更"
                className="pt-3 border-t border-slate-200 dark:border-slate-800 space-y-3"
              >
                <div className="flex items-center justify-between gap-2">
                  <div className="flex items-center gap-1.5 text-xs font-semibold text-slate-900 dark:text-slate-100">
                    <FileDiff className="w-3.5 h-3.5 text-blue-600 dark:text-blue-400" />
                    <span>文档关联代码 Git 变更 (Unified Diff)</span>
                  </div>
                  <span className="text-[11px] font-mono tabular-nums text-slate-400">
                    {matchedDiffs.length} 个变更文件
                  </span>
                </div>

                {docScope.filePaths.length > 0 && (
                  <div className="text-[11px] font-mono text-slate-500 dark:text-slate-400 space-y-0.5">
                    {docScope.filePaths.map((fp) => (
                      <div key={fp} className="truncate">
                        · {fp}
                      </div>
                    ))}
                  </div>
                )}

                {matchedDiffs.length === 0 ? (
                  <div className="p-3 rounded-lg bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 text-xs text-slate-500 dark:text-slate-400">
                    当前文档绑定的源码文件在工作区暂无未提交 Diff。
                  </div>
                ) : (
                  <div className="space-y-3">
                    {matchedDiffs.map((diff) => (
                      <div
                        key={diff.relPath}
                        className="rounded-xl border border-slate-200 dark:border-slate-800 bg-slate-50 dark:bg-slate-950 overflow-hidden"
                      >
                        <div className="px-3 py-1.5 border-b border-slate-200 dark:border-slate-800 flex items-center justify-between gap-2 text-[11px] font-mono">
                          <span className="text-slate-800 dark:text-slate-200 truncate">
                            {diff.relPath}
                          </span>
                          <span className="shrink-0 tabular-nums space-x-1.5">
                            <span className="text-emerald-600 dark:text-emerald-400">
                              +{diff.additions}
                            </span>
                            <span className="text-red-600 dark:text-red-400">
                              -{diff.deletions}
                            </span>
                          </span>
                        </div>
                        <pre className="p-2.5 text-[11px] leading-relaxed font-mono overflow-x-auto">
                          {diff.unifiedPatch.split('\n').map((line, lIdx) => {
                            let cls = 'text-slate-700 dark:text-slate-300';
                            if (line.startsWith('+') && !line.startsWith('+++')) {
                              cls =
                                'bg-emerald-500/12 text-emerald-800 dark:text-emerald-300';
                            } else if (line.startsWith('-') && !line.startsWith('---')) {
                              cls = 'bg-red-500/12 text-red-800 dark:text-red-300';
                            } else if (line.startsWith('@@')) {
                              cls = 'bg-blue-500/10 text-blue-700 dark:text-blue-300';
                            }
                            return (
                              <div key={lIdx} className={`px-1 rounded-xs whitespace-pre ${cls}`}>
                                {line}
                              </div>
                            );
                          })}
                        </pre>
                      </div>
                    ))}
                  </div>
                )}

                {matchedCommits.length > 0 && (
                  <div className="space-y-1.5">
                    <div className="text-[11px] font-medium text-slate-500 dark:text-slate-400">
                      关联文件近期提交 ({matchedCommits.length})
                    </div>
                    <div className="space-y-1">
                      {matchedCommits.map((c) => (
                        <div
                          key={c.id}
                          className="px-2.5 py-2 rounded-lg border border-slate-200 dark:border-slate-800 bg-white dark:bg-slate-900 text-xs space-y-0.5"
                        >
                          <div className="flex items-center justify-between gap-2">
                            <span className="font-mono text-[11px] text-blue-600 dark:text-blue-400 inline-flex items-center gap-1">
                              <GitCommitHorizontal className="w-3 h-3" />
                              {c.shortOid}
                            </span>
                            <span className="font-mono text-[11px] text-slate-400 tabular-nums">
                              {c.dateStr}
                            </span>
                          </div>
                          <div className="text-slate-800 dark:text-slate-200 leading-snug">
                            {c.summary}
                          </div>
                        </div>
                      ))}
                    </div>
                  </div>
                )}
              </section>
            </>
          ) : (
            <p className="text-xs text-slate-500 dark:text-slate-400">
              当前仓库暂无知识库文档，请点击左侧「新建」或右上角「新建笔记」创建。
            </p>
          )}
        </div>
      ) : null}
    </aside>
  );
}
