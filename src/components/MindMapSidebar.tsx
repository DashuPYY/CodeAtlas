import { useState } from 'react';
import {
  FileCode2,
  FolderGit2,
  Moon,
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
import type {
  McpPermission,
  WorkspaceState,
} from '../core/models';

interface MindMapSidebarProps {
  state: WorkspaceState;
  selectedSymbolId: string | null;
  activeTopic: string;
  theme: 'light' | 'dark';
  onSelectProject: (projectId: string) => void;
  onSelectSymbol: (symbolId: string) => void;
  onSelectTopic: (topic: string) => void;
  onSelectSearchHit: (hit: SearchHit) => void;
  onChangeMcpPermission: (permission: McpPermission) => void;
  onUndo: () => void;
  onToggleTheme: () => void;
  onCloseMobile?: () => void;
}

const MCP_OPTIONS: Array<{ id: McpPermission; label: string }> = [
  { id: 'off', label: '关闭' },
  { id: 'readonly', label: '只读' },
  { id: 'readwrite', label: '可读写' },
];

export function MindMapSidebar({
  state,
  selectedSymbolId,
  activeTopic,
  theme,
  onSelectProject,
  onSelectSymbol,
  onSelectTopic,
  onSelectSearchHit,
  onChangeMcpPermission,
  onUndo,
  onToggleTheme,
  onCloseMobile,
}: MindMapSidebarProps) {
  const [query, setQuery] = useState('');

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

  const topics = Array.from(
    new Set(projectNodes.map((n) => n.topicGroup).filter(Boolean) as string[])
  );

  const driftedCount = state.noteAnchors.filter(
    (a) => a.isDrifted && projectSymbols.some((s) => s.id === a.symbolId)
  ).length;

  const hits = query.trim() ? searchWorkspace(query, state) : [];

  return (
    <aside
      aria-label="项目与符号目录"
      className="w-full lg:w-[272px] shrink-0 bg-white dark:bg-slate-900 border-r border-slate-200 dark:border-slate-800 flex flex-col h-full overflow-hidden"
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
          <span>{projectSymbols.length} 符号</span>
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
            placeholder="全文检索符号、文件或笔记..."
            aria-label="全局全文检索"
            className="w-full pl-8 pr-3 py-1.5 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100 placeholder:text-slate-400"
          />
          {query.trim() && (
            <div className="absolute left-0 right-0 top-full mt-1 z-20 bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-700 rounded-lg shadow-lg max-h-60 overflow-y-auto divide-y divide-slate-100 dark:divide-slate-800">
              {hits.length === 0 ? (
                <p className="p-3 text-xs text-slate-500 dark:text-slate-400">
                  未匹配到相关符号或笔记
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
                    <div className="text-xs font-medium text-slate-900 dark:text-slate-100 truncate">
                      {hit.title}
                    </div>
                    <div className="text-[11px] text-slate-500 dark:text-slate-400 truncate font-mono">
                      {hit.snippet}
                    </div>
                  </button>
                ))
              )}
            </div>
          )}
        </div>
      </div>

      {/* Scrollable Topic & Source Tree */}
      <div className="flex-1 overflow-y-auto p-4 space-y-6">
        {/* Cross-directory logical topics */}
        <section aria-label="逻辑主题引用">
          <h2 className="text-xs font-semibold text-slate-500 dark:text-slate-400 mb-2">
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
          <h2 className="text-xs font-semibold text-slate-500 dark:text-slate-400 mb-2">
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
