import { useMemo, useState } from 'react';
import {
  ChevronDown,
  ChevronRight,
  FileCode2,
  FileText,
  Folder,
  FolderGit2,
  Moon,
  Plus,
  RotateCcw,
  Search,
  Sun,
  X,
} from 'lucide-react';
import {
  getDriftedAnchorForSymbol,
  searchWorkspace,
  type SearchHit,
} from '../core/graphEngine';
import { resolveDocScope } from '../core/releaseChecklist';
import {
  DOC_ROLE_PRESETS,
  DOCUMENT_ROLE_META,
  resolveNoteRole,
} from '../core/knowledgeEngine';
import type {
  DocRolePresetId,
  DocumentRole,
  McpPermission,
  Note,
  WorkspaceState,
} from '../core/models';

interface MindMapSidebarProps {
  state: WorkspaceState;
  selectedSymbolId: string | null;
  activeNoteId: string | null;
  activeTopic: string;
  theme: 'light' | 'dark';
  onSelectProject: (projectId: string) => void;
  onSelectSymbol: (symbolId: string) => void;
  onSelectNoteFromTree: (noteId: string) => void;
  onOpenNewNoteDialog: () => void;
  onSelectTopic: (topic: string) => void;
  onSelectSearchHit: (hit: SearchHit) => void;
  onChangeDocRolePreset: (preset: DocRolePresetId) => void;
  onChangeMcpPermission: (permission: McpPermission) => void;
  onUndo: () => void;
  onToggleTheme: () => void;
  onCloseMobile?: () => void;
}

const ROLE_TONE: Record<DocumentRole, string> = {
  constraint: 'text-red-600 dark:text-red-400 font-semibold',
  verification: 'text-emerald-600 dark:text-emerald-400 font-semibold',
  hazard: 'text-amber-600 dark:text-amber-400 font-semibold',
  task_source: 'text-indigo-600 dark:text-indigo-400 font-medium',
  topic_board: 'text-blue-600 dark:text-blue-400 font-medium',
  general: 'text-slate-400 dark:text-slate-500',
};

const MCP_OPTIONS: Array<{ id: McpPermission; label: string }> = [
  { id: 'off', label: '关闭' },
  { id: 'readonly', label: '只读' },
  { id: 'readwrite', label: '可读写' },
];

export function MindMapSidebar({
  state,
  selectedSymbolId,
  activeNoteId,
  activeTopic,
  theme,
  onSelectProject,
  onSelectSymbol,
  onSelectNoteFromTree,
  onOpenNewNoteDialog,
  onSelectTopic,
  onSelectSearchHit,
  onChangeDocRolePreset,
  onChangeMcpPermission,
  onUndo,
  onToggleTheme,
  onCloseMobile,
}: MindMapSidebarProps) {
  const [sidebarTab, setSidebarTab] = useState<'docs' | 'symbols'>('docs');
  const [query, setQuery] = useState('');
  const [collapsedFolders, setCollapsedFolders] = useState<Record<string, boolean>>({});

  const activeProject =
    state.projects.find((p) => p.id === state.activeProjectId) || state.projects[0];
  const projectFiles = state.sourceFiles.filter(
    (f) => f.projectId === activeProject.id
  );
  const projectSymbols = state.symbols.filter(
    (s) => s.projectId === activeProject.id
  );
  const projectNodes = state.canvasNodes.filter(
    (n) => n.projectId === activeProject.id
  );
  const projectNotes = state.notes.filter(
    (n) => n.projectId === activeProject.id
  );

  // Build hierarchical folder tree for doc/ knowledge base (mirrors desktop docTree_)
  const docTree = useMemo(() => {
    const folders = new Map<string, Note[]>();
    const rootNotes: Note[] = [];
    for (const note of projectNotes) {
      const normalized = note.mdRelPath.replace(/\\/g, '/');
      const slashIdx = normalized.indexOf('/');
      if (slashIdx > 0) {
        const folder = normalized.slice(0, slashIdx);
        if (!folders.has(folder)) folders.set(folder, []);
        folders.get(folder)!.push(note);
      } else {
        rootNotes.push(note);
      }
    }
    const sortedFolders = Array.from(folders.entries()).sort((a, b) =>
      a[0].localeCompare(b[0], 'zh-CN')
    );
    return { folders: sortedFolders, rootNotes };
  }, [projectNotes]);

  const topics = Array.from(
    new Set(projectNodes.map((n) => n.topicGroup).filter(Boolean) as string[])
  );

  const driftedCount = state.noteAnchors.filter(
    (a) => a.isDrifted && projectSymbols.some((s) => s.id === a.symbolId)
  ).length;

  const hits = query.trim() ? searchWorkspace(query, state) : [];

  const presetId: DocRolePresetId = state.docRolePreset ?? 'personal_doc';

  const renderNoteRow = (note: Note, indented: boolean) => {
    const isSelected = activeNoteId === note.id;
    const scope = resolveDocScope(note, state);
    const hasDrift = state.noteAnchors.some(
      (a) => a.noteId === note.id && a.isDrifted
    );
    const resolvedRole = resolveNoteRole(note, presetId, state.docRoleOverrides);
    const displayName = note.mdRelPath.split('/').pop() || note.title;

    return (
      <button
        key={note.id}
        type="button"
        onClick={() => {
          onSelectNoteFromTree(note.id);
          onCloseMobile?.();
        }}
        className={`w-full flex items-center justify-between gap-1.5 py-1.5 rounded-md text-xs transition-colors cursor-pointer ${
          indented ? 'pl-5 pr-2' : 'px-2'
        } ${
          isSelected
            ? 'bg-blue-50 dark:bg-blue-950/60 text-blue-700 dark:text-blue-300 font-medium'
            : 'text-slate-700 dark:text-slate-300 hover:bg-slate-100 dark:hover:bg-slate-800'
        }`}
      >
        <span className="flex items-center gap-1.5 min-w-0">
          <FileText className="w-3.5 h-3.5 shrink-0 text-slate-400" />
          <span className="truncate">{displayName}</span>
        </span>
        <span className="flex items-center gap-1.5 shrink-0 text-[11px] font-mono tabular-nums">
          {resolvedRole.role !== 'general' && (
            <span className={`font-sans ${ROLE_TONE[resolvedRole.role]}`}>
              {DOCUMENT_ROLE_META[resolvedRole.role].shortLabel}
            </span>
          )}
          {scope.nodeIds.length > 0 && (
            <span className="text-slate-400 dark:text-slate-500">
              {scope.nodeIds.length}
            </span>
          )}
          {hasDrift && (
            <span className="text-amber-600 dark:text-amber-400 font-sans font-medium">
              过期
            </span>
          )}
        </span>
      </button>
    );
  };

  return (
    <aside
      aria-label="知识库与符号目录"
      className="w-full lg:w-[252px] shrink-0 bg-white dark:bg-slate-900 border-r border-slate-200 dark:border-slate-800 flex flex-col h-full overflow-hidden"
    >
      {/* Project Switcher & Search */}
      <div className="p-4 border-b border-slate-200 dark:border-slate-800 space-y-3">
        <div className="flex items-center justify-between gap-2">
          <label
            htmlFor="project-switcher"
            className="text-xs font-medium text-slate-500 dark:text-slate-400"
          >
            源码仓库
          </label>
          {onCloseMobile && (
            <button
              type="button"
              onClick={onCloseMobile}
              aria-label="关闭目录栏"
              className="lg:hidden p-1 text-slate-500 hover:text-slate-900 dark:hover:text-slate-100 rounded cursor-pointer"
            >
              <X className="w-4 h-4" />
            </button>
          )}
        </div>

        <div className="relative">
          <FolderGit2
            aria-hidden="true"
            className="w-4 h-4 text-slate-400 absolute left-3 top-1/2 -translate-y-1/2 pointer-events-none"
          />
          <select
            id="project-switcher"
            value={activeProject.id}
            onChange={(e) => onSelectProject(e.target.value)}
            className="w-full pl-9 pr-3 py-2 text-sm font-medium bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100 cursor-pointer"
          >
            {state.projects.map((p) => (
              <option key={p.id} value={p.id}>
                {p.name}
              </option>
            ))}
          </select>
        </div>

        <div className="flex items-center gap-2 text-xs text-slate-500 dark:text-slate-400 font-mono tabular-nums">
          <span>HEAD {activeProject.lastIndexedOid}</span>
          <span aria-hidden="true">·</span>
          <span>{projectNotes.length} 文档</span>
          {driftedCount > 0 && (
            <>
              <span aria-hidden="true">·</span>
              <span className="text-amber-600 dark:text-amber-400 font-sans font-medium">
                {driftedCount} 过期
              </span>
            </>
          )}
        </div>

        {/* FTS5 Search Input */}
        <div className="relative">
          <Search
            aria-hidden="true"
            className="w-3.5 h-3.5 text-slate-400 absolute left-3 top-1/2 -translate-y-1/2 pointer-events-none"
          />
          <input
            type="search"
            value={query}
            onChange={(e) => setQuery(e.target.value)}
            placeholder="双轨检索：死锁 / 红线 / C++ 符号..."
            aria-label="全局全文检索"
            className="w-full pl-8 pr-3 py-1.5 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100 placeholder:text-slate-400"
          />
          {query.trim() && (
            <div
              data-testid="dual-track-search-results"
              className="absolute left-0 right-0 top-full mt-1 z-20 bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-700 rounded-lg shadow-lg max-h-64 overflow-y-auto divide-y divide-slate-100 dark:divide-slate-800"
            >
              {hits.length === 0 ? (
                <p className="p-3 text-xs text-slate-500 dark:text-slate-400">
                  未匹配到相关符号或文档
                </p>
              ) : (
                hits.map((hit) => (
                  <button
                    key={`${hit.entityType}-${hit.entityId}`}
                    type="button"
                    onClick={() => {
                      onSelectSearchHit(hit);
                      setQuery('');
                      onCloseMobile?.();
                    }}
                    className="w-full text-left px-3 py-2 hover:bg-slate-50 dark:hover:bg-slate-800 transition-colors cursor-pointer"
                  >
                    <div className="flex items-center justify-between gap-2">
                      <span className="text-xs font-medium text-slate-900 dark:text-slate-100 truncate">
                        {hit.title}
                      </span>
                      <span className="text-[10px] font-mono text-slate-400 shrink-0">
                        {hit.matchTrack === 'cjk_bigram'
                          ? '双字'
                          : hit.matchTrack === 'hybrid'
                          ? '双轨'
                          : '符号'}
                      </span>
                    </div>
                    <div className="text-[11px] text-slate-500 dark:text-slate-400 truncate font-mono">
                      {hit.role && hit.role !== 'general'
                        ? `${DOCUMENT_ROLE_META[hit.role].shortLabel} · `
                        : ''}
                      {hit.snippet}
                    </div>
                  </button>
                ))
              )}
            </div>
          )}
        </div>

        {/* Left Tab Switcher: Knowledge Base (doc/) vs Symbol Tree */}
        <div
          role="tablist"
          aria-label="目录树切换"
          className="grid grid-cols-2 gap-1 p-1 bg-slate-100 dark:bg-slate-800 rounded-lg"
        >
          <button
            type="button"
            role="tab"
            aria-selected={sidebarTab === 'docs'}
            onClick={() => setSidebarTab('docs')}
            className={`py-1 text-xs font-medium rounded-md transition-colors whitespace-nowrap cursor-pointer ${
              sidebarTab === 'docs'
                ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
            }`}
          >
            知识库 ({activeProject.vaultSubdir}/)
          </button>
          <button
            type="button"
            role="tab"
            aria-selected={sidebarTab === 'symbols'}
            onClick={() => setSidebarTab('symbols')}
            className={`py-1 text-xs font-medium rounded-md transition-colors whitespace-nowrap cursor-pointer ${
              sidebarTab === 'symbols'
                ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
            }`}
          >
            符号目录 ({projectSymbols.length})
          </button>
        </div>
      </div>

      {/* Scrollable Content */}
      <div className="flex-1 overflow-y-auto p-3.5 space-y-5">
        {sidebarTab === 'docs' ? (
          <section aria-label="本地知识库目录树" className="space-y-2.5">
            {/* Project-level Glob Preset Switcher (Zero-invasive to repo) */}
            <div className="px-1 space-y-1">
              <div className="flex items-center justify-between gap-2">
                <label
                  htmlFor="doc-role-preset"
                  className="text-[11px] font-medium text-slate-500 dark:text-slate-400"
                >
                  角色映射预设
                </label>
                <button
                  type="button"
                  onClick={onOpenNewNoteDialog}
                  className="inline-flex items-center gap-0.5 text-xs font-medium text-blue-600 dark:text-blue-400 hover:underline cursor-pointer whitespace-nowrap"
                >
                  <Plus className="w-3.5 h-3.5" />
                  新建
                </button>
              </div>
              <select
                id="doc-role-preset"
                value={presetId}
                onChange={(e) => onChangeDocRolePreset(e.target.value as DocRolePresetId)}
                className="w-full px-2 py-1 text-[11px] font-medium bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-md text-slate-700 dark:text-slate-200 cursor-pointer"
              >
                {Object.values(DOC_ROLE_PRESETS).map((preset) => (
                  <option key={preset.id} value={preset.id}>
                    {preset.name}
                  </option>
                ))}
              </select>
            </div>

            <div className="space-y-1">
              {docTree.folders.map(([folderName, notes]) => {
                const isCollapsed = Boolean(collapsedFolders[folderName]);
                return (
                  <div key={folderName} className="space-y-0.5">
                    <button
                      type="button"
                      onClick={() =>
                        setCollapsedFolders((prev) => ({
                          ...prev,
                          [folderName]: !prev[folderName],
                        }))
                      }
                      aria-expanded={!isCollapsed}
                      className="w-full flex items-center justify-between gap-1.5 px-1.5 py-1 rounded-md text-xs font-medium text-slate-700 dark:text-slate-300 hover:bg-slate-100 dark:hover:bg-slate-800 cursor-pointer"
                    >
                      <span className="flex items-center gap-1.5 truncate">
                        {isCollapsed ? (
                          <ChevronRight className="w-3.5 h-3.5 text-slate-400 shrink-0" />
                        ) : (
                          <ChevronDown className="w-3.5 h-3.5 text-slate-400 shrink-0" />
                        )}
                        <Folder className="w-3.5 h-3.5 text-blue-600/80 dark:text-blue-400/80 shrink-0" />
                        <span className="truncate">{folderName}</span>
                      </span>
                      <span className="text-[11px] font-mono tabular-nums text-slate-400">
                        {notes.length}
                      </span>
                    </button>

                    {!isCollapsed && (
                      <div className="space-y-0.5">
                        {notes.map((n) => renderNoteRow(n, true))}
                      </div>
                    )}
                  </div>
                );
              })}

              {docTree.rootNotes.length > 0 && (
                <div className="pt-1 space-y-0.5">
                  {docTree.rootNotes.map((n) => renderNoteRow(n, false))}
                </div>
              )}
            </div>
          </section>
        ) : (
          <>
            {/* Cross-directory logical topics */}
            <section aria-label="逻辑主题引用">
              <h2 className="text-xs font-semibold text-slate-500 dark:text-slate-400 mb-2 px-1">
                逻辑主题引用
              </h2>
              <div className="space-y-1">
                <button
                  type="button"
                  onClick={() => onSelectTopic('ALL')}
                  className={`w-full text-left px-2.5 py-1.5 rounded-md text-xs font-medium transition-colors cursor-pointer ${
                    activeTopic === 'ALL'
                      ? 'bg-blue-50 dark:bg-blue-950/60 text-blue-700 dark:text-blue-300'
                      : 'text-slate-700 dark:text-slate-300 hover:bg-slate-100 dark:hover:bg-slate-800'
                  }`}
                >
                  全部业务链路 ({projectNodes.length})
                </button>
                {topics.map((topic) => (
                  <button
                    key={topic}
                    type="button"
                    onClick={() => onSelectTopic(topic)}
                    className={`w-full text-left px-2.5 py-1.5 rounded-md text-xs font-medium transition-colors truncate cursor-pointer ${
                      activeTopic === topic
                        ? 'bg-blue-50 dark:bg-blue-950/60 text-blue-700 dark:text-blue-300'
                        : 'text-slate-700 dark:text-slate-300 hover:bg-slate-100 dark:hover:bg-slate-800'
                    }`}
                  >
                    {topic}
                  </button>
                ))}
              </div>
            </section>

            {/* Source files & AST symbols */}
            <section aria-label="源码文件与符号">
              <h2 className="text-xs font-semibold text-slate-500 dark:text-slate-400 mb-2 px-1">
                源码文件与符号
              </h2>
              <div className="space-y-3">
                {projectFiles.map((file) => {
                  const fileSymbols = projectSymbols.filter((s) => s.fileId === file.id);
                  return (
                    <div key={file.id} className="space-y-1">
                      <div className="flex items-center justify-between gap-2 text-xs text-slate-600 dark:text-slate-400 px-1">
                        <span className="flex items-center gap-1.5 truncate font-mono text-[11px]">
                          <FileCode2 className="w-3.5 h-3.5 shrink-0 text-slate-400" />
                          <span className="truncate">{file.relPath.split('/').pop()}</span>
                        </span>
                        <span className="text-[11px] font-mono tabular-nums text-slate-400 shrink-0">
                          {file.commitChurn}次
                        </span>
                      </div>
                      <div className="pl-3 space-y-0.5">
                        {fileSymbols.map((sym) => {
                          const isSelected = selectedSymbolId === sym.id;
                          const drifted = Boolean(
                            getDriftedAnchorForSymbol(sym.id, state.noteAnchors)
                          );
                          return (
                            <button
                              key={sym.id}
                              type="button"
                              onClick={() => {
                                onSelectSymbol(sym.id);
                                onCloseMobile?.();
                              }}
                              className={`w-full flex items-center justify-between gap-2 px-2.5 py-1.5 rounded-md text-xs transition-colors cursor-pointer ${
                                isSelected
                                  ? 'bg-slate-900 text-white dark:bg-blue-600 dark:text-white font-medium'
                                  : 'text-slate-700 dark:text-slate-300 hover:bg-slate-100 dark:hover:bg-slate-800'
                              }`}
                            >
                              <span className="truncate font-mono text-[11px]">
                                {sym.shortName}
                              </span>
                              {drifted && (
                                <span
                                  className={`text-[11px] font-sans font-medium shrink-0 ${
                                    isSelected
                                      ? 'text-amber-300'
                                      : 'text-amber-600 dark:text-amber-400'
                                  }`}
                                >
                                  过期
                                </span>
                              )}
                            </button>
                          );
                        })}
                      </div>
                    </div>
                  );
                })}
              </div>
            </section>
          </>
        )}
      </div>

      {/* Bottom Workspace Utility Controls: MCP Gate, UndoStack, Theme */}
      <div className="p-4 border-t border-slate-200 dark:border-slate-800 space-y-3 bg-slate-50/70 dark:bg-slate-950/50">
        <div className="space-y-1.5">
          <div className="flex items-center justify-between text-xs text-slate-500 dark:text-slate-400">
            <span>本机 MCP 权限</span>
            <span className="font-mono text-[11px]">127.0.0.1</span>
          </div>
          <div
            role="group"
            aria-label="本机 MCP 权限档位"
            className="grid grid-cols-3 gap-1 p-1 bg-slate-200/70 dark:bg-slate-800 rounded-lg"
          >
            {MCP_OPTIONS.map((opt) => {
              const active = state.mcpPermission === opt.id;
              return (
                <button
                  key={opt.id}
                  type="button"
                  onClick={() => onChangeMcpPermission(opt.id)}
                  className={`py-1 text-xs font-medium rounded-md transition-colors whitespace-nowrap cursor-pointer ${
                    active
                      ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                      : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
                  }`}
                >
                  {opt.label}
                </button>
              );
            })}
          </div>
        </div>

        <div className="flex items-center gap-2">
          <button
            type="button"
            onClick={onUndo}
            disabled={state.undoStack.length === 0}
            className="flex-1 flex items-center justify-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-200 hover:bg-slate-50 dark:hover:bg-slate-800 disabled:opacity-45 disabled:cursor-not-allowed transition-colors whitespace-nowrap cursor-pointer tabular-nums"
          >
            <RotateCcw className="w-3.5 h-3.5" />
            撤销 ({state.undoStack.length})
          </button>

          <button
            type="button"
            onClick={onToggleTheme}
            aria-label={theme === 'dark' ? '切换浅色主题' : '切换深色主题'}
            className="px-3 py-1.5 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-200 hover:bg-slate-50 dark:hover:bg-slate-800 transition-colors cursor-pointer flex items-center gap-1.5 whitespace-nowrap"
          >
            {theme === 'dark' ? (
              <>
                <Sun className="w-3.5 h-3.5" />
                浅色
              </>
            ) : (
              <>
                <Moon className="w-3.5 h-3.5" />
                深色
              </>
            )}
          </button>
        </div>
      </div>
    </aside>
  );
}
