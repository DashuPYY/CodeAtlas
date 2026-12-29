import { useState } from 'react';
import {
  AlertTriangle,
  CheckCircle2,
  Code2,
  Download,
  FileText,
  Link2,
  X,
} from 'lucide-react';
import {
  computeSymbolImpact,
  getDriftedAnchorForSymbol,
  getNotesForSymbol,
  parseCodeLinks,
} from '../core/graphEngine';
import type { Note, WorkspaceState } from '../core/models';
import { downloadTextFile } from '../core/storage';

interface InspectorPanelProps {
  state: WorkspaceState;
  selectedSymbolId: string | null;
  activeNoteId: string | null;
  activeInspectorTab: 'code' | 'note';
  onChangeInspectorTab: (tab: 'code' | 'note') => void;
  onSelectSymbolByQname: (qname: string) => void;
  onSelectSymbolId: (symbolId: string) => void;
  onSelectNote: (noteId: string) => void;
  onSyncDriftAnchor: (anchorId: string) => void;
  onUpdateNoteContent: (noteId: string, title: string, content: string) => void;
  onClose: () => void;
}

export function InspectorPanel({
  state,
  selectedSymbolId,
  activeNoteId,
  activeInspectorTab,
  onChangeInspectorTab,
  onSelectSymbolByQname,
  onSelectSymbolId,
  onSelectNote,
  onSyncDriftAnchor,
  onUpdateNoteContent,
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

  const codeLinksInNote = currentNote ? parseCodeLinks(currentNote.content) : [];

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
      aria-label="代码与笔记检查器"
      className="w-full lg:w-[400px] xl:w-[430px] shrink-0 bg-white dark:bg-slate-900 border-l border-slate-200 dark:border-slate-800 flex flex-col h-full overflow-hidden"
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
            Markdown 笔记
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
                  className="px-3 py-1.5 text-xs font-semibold rounded-lg bg-amber-600 hover:bg-amber-700 text-white transition-colors cursor-pointer"
                >
                  同步文档锚点
                </button>
                <button
                  type="button"
                  onClick={() => {
                    onSelectNote(driftedAnchor.noteId);
                    onChangeInspectorTab('note');
                  }}
                  className="px-3 py-1.5 text-xs font-medium rounded-lg border border-amber-300 dark:border-amber-700 text-amber-900 dark:text-amber-200 hover:bg-amber-100/60 dark:hover:bg-amber-900/40 transition-colors cursor-pointer"
                >
                  核对关联笔记
                </button>
              </div>
            </div>
          ) : (
            <div className="flex items-center gap-2 text-xs text-emerald-700 dark:text-emerald-400">
              <CheckCircle2 className="w-4 h-4 shrink-0" />
              <span>语义锚点与当前代码 body_hash 保持一致</span>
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
        /* Tab 2: Pure Local Markdown Vault Editor + code:// Links */
        <div className="flex-1 overflow-y-auto p-4 space-y-4">
          {/* Note selector */}
          <div className="space-y-2">
            <label
              htmlFor="note-selector"
              className="text-xs font-medium text-slate-500 dark:text-slate-400"
            >
              本地 Markdown 笔记 (.md Vault)
            </label>
            <select
              id="note-selector"
              value={currentNote?.id || ''}
              onChange={(e) => onSelectNote(e.target.value)}
              className="w-full px-3 py-2 text-xs font-medium bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100 cursor-pointer"
            >
              {projectNotes.map((n) => (
                <option key={n.id} value={n.id}>
                  {n.title}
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
                    className="text-blue-600 dark:text-blue-400 font-medium hover:underline cursor-pointer"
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

              {previewMarkdown ? (
                <div className="rounded-xl border border-slate-200 dark:border-slate-800 bg-slate-50/70 dark:bg-slate-950 p-4 space-y-3 text-sm leading-relaxed text-slate-800 dark:text-slate-200">
                  {currentNote.content.split('\n').map((line, i) => {
                    if (line.startsWith('# ')) {
                      return (
                        <h3
                          key={i}
                          className="text-base font-bold text-slate-900 dark:text-slate-100"
                        >
                          {line.slice(2)}
                        </h3>
                      );
                    }
                    if (!line.trim()) return <div key={i} className="h-1" />;

                    // Render inline [Label](code://qualifiedName) as clickable symbol jumpers
                    const parts = line.split(/(\[[^\]]+\]\(code:\/\/[^)]+\))/g);
                    return (
                      <p key={i} className="text-xs leading-relaxed">
                        {parts.map((part, pIdx) => {
                          const match = part.match(/^\[([^\]]+)\]\(code:\/\/([^)]+)\)$/);
                          if (match) {
                            return (
                              <button
                                key={pIdx}
                                type="button"
                                onClick={() => onSelectSymbolByQname(match[2])}
                                className="inline-flex items-center gap-1 mx-0.5 px-1.5 py-0.5 rounded bg-blue-50 dark:bg-blue-950/70 text-blue-700 dark:text-blue-300 font-mono text-[11px] hover:underline cursor-pointer"
                              >
                                <Link2 className="w-3 h-3" />
                                {match[1]}
                              </button>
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
                    aria-label="笔记标题"
                    className="w-full px-3 py-2 text-sm font-semibold bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                  />
                  <textarea
                    rows={12}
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

              <div className="flex items-center justify-between gap-2 pt-1">
                <button
                  type="button"
                  onClick={handleInsertAnchor}
                  className="px-3 py-1.5 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-200 hover:bg-slate-50 dark:hover:bg-slate-800 cursor-pointer"
                >
                  插入当前符号 code:// 锚点
                </button>
                <span className="text-[11px] text-slate-400 font-mono tabular-nums">
                  {codeLinksInNote.length} 个代码锚点
                </span>
              </div>

              {codeLinksInNote.length > 0 && (
                <div className="pt-2 border-t border-slate-200 dark:border-slate-800 space-y-1.5">
                  <div className="text-xs font-medium text-slate-500 dark:text-slate-400">
                    已提取的 code:// 语义锚点
                  </div>
                  {codeLinksInNote.map((qname) => (
                    <button
                      key={qname}
                      type="button"
                      onClick={() => onSelectSymbolByQname(qname)}
                      className="w-full text-left px-2.5 py-1.5 rounded-lg bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 hover:border-blue-400 text-[11px] font-mono text-blue-700 dark:text-blue-300 truncate cursor-pointer"
                    >
                      code://{qname}
                    </button>
                  ))}
                </div>
              )}
            </>
          ) : (
            <p className="text-xs text-slate-500 dark:text-slate-400">
              当前仓库暂无笔记，请点击右上角“新建笔记”创建第一篇本地 Markdown 文档。
            </p>
          )}
        </div>
      ) : null}
    </aside>
  );
}
