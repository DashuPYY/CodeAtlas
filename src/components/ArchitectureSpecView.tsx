import { useState } from 'react';
import {
  Database,
  Download,
  Play,
  RotateCcw,
  Shield,
  Terminal,
} from 'lucide-react';
import {
  executeMcpTool,
  type McpToolExecutionResult,
  type McpToolName,
} from '../core/graphEngine';
import type { McpPermission, WorkspaceState } from '../core/models';
import { downloadTextFile } from '../core/storage';

interface ArchitectureSpecViewProps {
  state: WorkspaceState;
  onChangeMcpPermission: (permission: McpPermission) => void;
  onApplyMcpWrite: (
    toolTitle: string,
    result: McpToolExecutionResult
  ) => void;
  onUndo: () => void;
  onResetWorkspace: () => void;
}

const MCP_TOOLS: Array<{
  id: McpToolName;
  label: string;
  mode: '读操作' | '写操作';
  description: string;
}> = [
  {
    id: 'explore_architecture',
    label: 'explore_architecture',
    mode: '读操作',
    description: '返回 Leiden 子系统聚类、核心 God Nodes 与过期文档数量。',
  },
  {
    id: 'get_symbol_impact',
    label: 'get_symbol_impact',
    mode: '读操作',
    description: '计算指定代码符号的上游调用方、下游依赖与 90 天时间耦合。',
  },
  {
    id: 'query_personal_notes',
    label: 'query_personal_notes',
    mode: '读操作',
    description: '检索纯本地 Markdown Vault 笔记并提取 code:// 语义锚点。',
  },
  {
    id: 'list_notes',
    label: 'list_notes',
    mode: '读操作',
    description: '列出 doc/ 知识库全部文档路径、标题与最近更新时间。',
  },
  {
    id: 'read_note',
    label: 'read_note',
    mode: '读操作',
    description: '按相对路径读取知识库指定 .md 文档全文（含 YAML Frontmatter）。',
  },
  {
    id: 'get_doc_context',
    label: 'get_doc_context',
    mode: '读操作',
    description: '一键打包某篇文档绑定的源码文件范围、画布节点数与关联 Git Diff。',
  },
  {
    id: 'run_release_checklist',
    label: 'run_release_checklist',
    mode: '读操作',
    description: '运行发布/交接前巡检，返回文档漂移、漏改耦合、排期冲突与 Markdown 报告。',
  },
  {
    id: 'upsert_review_card',
    label: 'upsert_review_card',
    mode: '写操作',
    description: '向空间画布写入复盘卡片并压入 UndoStack（仅“可读写”模式允许）。',
  },
  {
    id: 'write_note',
    label: 'write_note',
    mode: '写操作',
    description: '向 doc/ 知识库安全写入或更新 .md 文档并自动同步语义锚点（仅“可读写”允许）。',
  },
];

export function ArchitectureSpecView({
  state,
  onChangeMcpPermission,
  onApplyMcpWrite,
  onUndo,
  onResetWorkspace,
}: ArchitectureSpecViewProps) {
  const [selectedTool, setSelectedTool] = useState<McpToolName>('explore_architecture');
  const [targetSymbol, setTargetSymbol] = useState(
    'codelabe::engine::GitTracker::checkDrift'
  );
  const [noteQuery, setNoteQuery] = useState('Git');
  const [mdRelPath, setMdRelPath] = useState('主题/Git语义锚点防过期机制.md');
  const [noteContent, setNoteContent] = useState(
    '---\nbind_files:\n  - src/engine/GitTracker.cpp\n---\n\n# AI 巡检补充记录\n\n已核对 [checkDrift](code://codelabe::engine::GitTracker::checkDrift) 逻辑并记录交接要点。'
  );
  const [cardTitle, setCardTitle] = useState('AI 架构巡检：补充 Git rename 防抖测试');
  const [cardSummary, setCardSummary] = useState(
    '由本机 MCP 写入，建议在 GitTracker::checkDrift 增加跨目录 rename 单元测试。'
  );
  const [lastResult, setLastResult] = useState<McpToolExecutionResult | null>(null);

  const schemaTables = [
    { name: 'projects', desc: '项目/代码仓库元数据', count: state.projects.length },
    { name: 'source_files', desc: '物理源码文件与提交热度', count: state.sourceFiles.length },
    { name: 'symbols', desc: 'AST 代码符号与 body_hash', count: state.symbols.length },
    { name: 'symbol_edges', desc: '静态调用与时间耦合边', count: state.symbolEdges.length },
    { name: 'canvas_nodes', desc: '空间画布节点与坐标', count: state.canvasNodes.length },
    { name: 'canvas_links', desc: '画布自由关系连线', count: state.canvasLinks.length },
    { name: 'notes', desc: '本地 Markdown 笔记索引', count: state.notes.length },
    { name: 'note_anchors', desc: '笔记-符号语义锚点与过期标记', count: state.noteAnchors.length },
    { name: 'search_fts', desc: 'FTS5 全局全文检索虚表', count: state.symbols.length + state.notes.length + state.sourceFiles.length },
    { name: 'tasks', desc: '研发任务与 Git Branch/Tag', count: state.tasks.length },
    { name: 'task_dependencies', desc: '甘特图 FS 前后依赖表', count: state.taskDependencies.length },
    { name: 'inbox_items', desc: '案头排错收集箱暂存表', count: state.inboxItems.length },
  ];

  const handleRunMcp = () => {
    const args: Record<string, string> = {
      projectId: state.activeProjectId,
      qualifiedName: targetSymbol,
      query: noteQuery,
      mdRelPath,
      content: noteContent,
      title: cardTitle,
      summary: cardSummary,
      targetSymbol,
    };

    const result = executeMcpTool(
      selectedTool,
      args,
      state.mcpPermission,
      state
    );
    setLastResult(result);

    if (result.ok && (result.mutatedNode || result.mutatedNote)) {
      const label = result.mutatedNote
        ? `MCP 写入文档：${result.mutatedNote.mdRelPath}`
        : `MCP: ${cardTitle}`;
      onApplyMcpWrite(label, result);
    }
  };

  return (
    <main className="flex-1 overflow-y-auto bg-slate-50 dark:bg-slate-950">
      <div className="max-w-[1280px] mx-auto px-4 lg:px-8 py-6 space-y-6">
        <div className="flex flex-col md:flex-row md:items-end justify-between gap-4">
          <div className="space-y-1">
            <h1 className="text-xl font-bold tracking-tight text-slate-900 dark:text-slate-100">
              本机 MCP 沙盒与 SQLite Schema 规范
            </h1>
            <p className="text-sm text-slate-600 dark:text-slate-400">
              验证 127.0.0.1 本机 JSON-RPC 2.0 三档权限隔离与 UndoStack 回退机制，并查看 12 张本地核心表实时状态。
            </p>
          </div>

          <div className="flex items-center gap-2">
            <button
              type="button"
              onClick={() =>
                downloadTextFile(
                  'codelabe-local-snapshot.json',
                  JSON.stringify(state, null, 2),
                  'application/json;charset=utf-8'
                )
              }
              className="px-3 py-2 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-200 hover:bg-slate-50 dark:hover:bg-slate-800 flex items-center gap-1.5 cursor-pointer"
            >
              <Download className="w-3.5 h-3.5" />
              导出本地快照
            </button>
            <button
              type="button"
              onClick={onResetWorkspace}
              className="px-3 py-2 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-200 hover:bg-slate-50 dark:hover:bg-slate-800 cursor-pointer"
            >
              重置示例数据
            </button>
          </div>
        </div>

        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6 items-start">
          {/* Local MCP Server Sandbox */}
          <section
            aria-label="本机 MCP Server 工具台"
            className="lg:col-span-7 bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl p-5 space-y-5"
          >
            <div className="flex flex-wrap items-center justify-between gap-3 pb-3 border-b border-slate-100 dark:border-slate-800">
              <div className="flex items-center gap-2">
                <Shield className="w-4 h-4 text-blue-600 dark:text-blue-400" />
                <h2 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                  本机 MCP Server (127.0.0.1 HTTP/SSE)
                </h2>
              </div>

              <div
                role="group"
                aria-label="沙盒 MCP 权限切换"
                className="flex items-center gap-1 p-1 bg-slate-100 dark:bg-slate-800 rounded-lg"
              >
                {(
                  [
                    { id: 'off', label: '关闭' },
                    { id: 'readonly', label: '只读' },
                    { id: 'readwrite', label: '可读写' },
                  ] as Array<{ id: McpPermission; label: string }>
                ).map((perm) => (
                  <button
                    key={perm.id}
                    type="button"
                    onClick={() => onChangeMcpPermission(perm.id)}
                    className={`px-3 py-1 text-xs font-medium rounded-md transition-colors cursor-pointer ${
                      state.mcpPermission === perm.id
                        ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                        : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
                    }`}
                  >
                    {perm.label}
                  </button>
                ))}
              </div>
            </div>

            {/* Tool Selection */}
            <div className="grid grid-cols-1 sm:grid-cols-2 gap-2.5">
              {MCP_TOOLS.map((tool) => {
                const active = selectedTool === tool.id;
                return (
                  <button
                    key={tool.id}
                    type="button"
                    onClick={() => setSelectedTool(tool.id)}
                    className={`text-left p-3 rounded-lg border transition-colors cursor-pointer ${
                      active
                        ? 'border-blue-600 dark:border-blue-400 bg-blue-50/50 dark:bg-blue-950/40'
                        : 'border-slate-200 dark:border-slate-800 hover:border-slate-300 dark:hover:border-slate-700'
                    }`}
                  >
                    <div className="flex items-center justify-between gap-2">
                      <span className="text-xs font-semibold font-mono text-slate-900 dark:text-slate-100">
                        {tool.label}
                      </span>
                      <span
                        className={`text-[11px] font-medium ${
                          tool.mode === '写操作'
                            ? 'text-amber-600 dark:text-amber-400'
                            : 'text-slate-500 dark:text-slate-400'
                        }`}
                      >
                        {tool.mode}
                      </span>
                    </div>
                    <p className="text-[11px] text-slate-500 dark:text-slate-400 mt-1 leading-relaxed">
                      {tool.description}
                    </p>
                  </button>
                );
              })}
            </div>

            {/* Contextual Tool Arguments */}
            <div className="space-y-3 pt-1">
              {(selectedTool === 'get_symbol_impact' ||
                selectedTool === 'upsert_review_card') && (
                <div className="space-y-1">
                  <label
                    htmlFor="mcp-symbol"
                    className="text-xs font-medium text-slate-600 dark:text-slate-400"
                  >
                    目标符号 (qualified_name)
                  </label>
                  <select
                    id="mcp-symbol"
                    value={targetSymbol}
                    onChange={(e) => setTargetSymbol(e.target.value)}
                    className="w-full px-3 py-2 text-xs font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                  >
                    {state.symbols
                      .filter((s) => s.projectId === state.activeProjectId)
                      .map((s) => (
                        <option key={s.id} value={s.qualifiedName}>
                          {s.qualifiedName}
                        </option>
                      ))}
                  </select>
                </div>
              )}

              {selectedTool === 'query_personal_notes' && (
                <div className="space-y-1">
                  <label
                    htmlFor="mcp-note-query"
                    className="text-xs font-medium text-slate-600 dark:text-slate-400"
                  >
                    检索关键词
                  </label>
                  <input
                    id="mcp-note-query"
                    type="text"
                    value={noteQuery}
                    onChange={(e) => setNoteQuery(e.target.value)}
                    className="w-full px-3 py-2 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                  />
                </div>
              )}

              {(selectedTool === 'read_note' ||
                selectedTool === 'get_doc_context' ||
                selectedTool === 'write_note') && (
                <div className="space-y-1">
                  <label
                    htmlFor="mcp-md-path"
                    className="text-xs font-medium text-slate-600 dark:text-slate-400"
                  >
                    知识库相对路径 (mdRelPath)
                  </label>
                  {selectedTool === 'write_note' ? (
                    <input
                      id="mcp-md-path"
                      type="text"
                      value={mdRelPath}
                      onChange={(e) => setMdRelPath(e.target.value)}
                      placeholder="例如：主题/AI巡检补充.md 或 交接.md"
                      className="w-full px-3 py-2 text-xs font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                    />
                  ) : (
                    <select
                      id="mcp-md-path"
                      value={mdRelPath}
                      onChange={(e) => setMdRelPath(e.target.value)}
                      className="w-full px-3 py-2 text-xs font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                    >
                      {state.notes
                        .filter((n) => n.projectId === state.activeProjectId)
                        .map((n) => (
                          <option key={n.id} value={n.mdRelPath}>
                            {n.mdRelPath} — {n.title}
                          </option>
                        ))}
                    </select>
                  )}
                </div>
              )}

              {selectedTool === 'write_note' && (
                <div className="space-y-1">
                  <label
                    htmlFor="mcp-note-content"
                    className="text-xs font-medium text-slate-600 dark:text-slate-400"
                  >
                    Markdown 写入正文（含 YAML bind_files）
                  </label>
                  <textarea
                    id="mcp-note-content"
                    rows={4}
                    value={noteContent}
                    onChange={(e) => setNoteContent(e.target.value)}
                    className="w-full px-3 py-2 text-xs font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                  />
                </div>
              )}

              {selectedTool === 'upsert_review_card' && (
                <div className="grid grid-cols-1 gap-3">
                  <div className="space-y-1">
                    <label
                      htmlFor="mcp-card-title"
                      className="text-xs font-medium text-slate-600 dark:text-slate-400"
                    >
                      复盘卡片标题
                    </label>
                    <input
                      id="mcp-card-title"
                      type="text"
                      value={cardTitle}
                      onChange={(e) => setCardTitle(e.target.value)}
                      className="w-full px-3 py-2 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                    />
                  </div>
                  <div className="space-y-1">
                    <label
                      htmlFor="mcp-card-summary"
                      className="text-xs font-medium text-slate-600 dark:text-slate-400"
                    >
                      复盘内容摘要
                    </label>
                    <textarea
                      id="mcp-card-summary"
                      rows={2}
                      value={cardSummary}
                      onChange={(e) => setCardSummary(e.target.value)}
                      className="w-full px-3 py-2 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                    />
                  </div>
                </div>
              )}

              <div className="flex items-center justify-between gap-2 pt-1">
                <button
                  type="button"
                  onClick={handleRunMcp}
                  className="px-4 py-2 text-xs font-semibold rounded-lg bg-blue-600 hover:bg-blue-700 text-white transition-colors flex items-center gap-1.5 cursor-pointer"
                >
                  <Play className="w-3.5 h-3.5" />
                  执行 MCP 调用
                </button>

                <button
                  type="button"
                  onClick={onUndo}
                  disabled={state.undoStack.length === 0}
                  className="px-3 py-2 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-200 hover:bg-slate-50 dark:hover:bg-slate-800 disabled:opacity-45 disabled:cursor-not-allowed flex items-center gap-1.5 cursor-pointer tabular-nums"
                >
                  <RotateCcw className="w-3.5 h-3.5" />
                  回退 UndoStack ({state.undoStack.length})
                </button>
              </div>
            </div>

            {/* JSON-RPC Response Viewer */}
            {lastResult && (
              <div
                data-testid="mcp-result-box"
                className={`rounded-xl border p-4 space-y-2 ${
                  lastResult.ok
                    ? 'border-emerald-200 dark:border-emerald-900 bg-emerald-50/40 dark:bg-emerald-950/20'
                    : 'border-red-200 dark:border-red-900 bg-red-50/40 dark:bg-red-950/20'
                }`}
              >
                <div className="flex items-center justify-between text-xs font-medium">
                  <span className="flex items-center gap-1.5 text-slate-900 dark:text-slate-100">
                    <Terminal className="w-3.5 h-3.5" />
                    {lastResult.message}
                  </span>
                  <span className="font-mono tabular-nums text-slate-500">
                    HTTP {lastResult.code}
                  </span>
                </div>
                {lastResult.payload !== undefined && (
                  <pre className="p-3 rounded-lg bg-slate-900 text-slate-100 text-[11px] font-mono overflow-x-auto leading-relaxed">
                    {JSON.stringify(lastResult.payload, null, 2)}
                  </pre>
                )}
              </div>
            )}
          </section>

          {/* SQLite schema_v1.sql 12 Tables Live Monitor */}
          <section
            aria-label="SQLite 核心表结构"
            className="lg:col-span-5 bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl overflow-hidden"
          >
            <div className="px-5 py-4 border-b border-slate-200 dark:border-slate-800 flex items-center justify-between">
              <div className="flex items-center gap-2">
                <Database className="w-4 h-4 text-blue-600 dark:text-blue-400" />
                <h2 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                  schema_v1.sql 核心数据表 (WAL + FTS5)
                </h2>
              </div>
              <span className="text-xs font-mono tabular-nums text-slate-500">
                12 张表
              </span>
            </div>

            <table className="w-full text-left border-collapse text-xs">
              <thead>
                <tr className="border-b border-slate-100 dark:border-slate-800 text-slate-500 dark:text-slate-400">
                  <th className="py-2.5 px-5 font-medium">表名</th>
                  <th className="py-2.5 px-3 font-medium">用途</th>
                  <th className="py-2.5 px-5 font-medium text-right">记录数</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-slate-100 dark:divide-slate-800">
                {schemaTables.map((tbl) => (
                  <tr key={tbl.name}>
                    <td className="py-2.5 px-5 font-mono text-slate-900 dark:text-slate-100">
                      {tbl.name}
                    </td>
                    <td className="py-2.5 px-3 text-slate-600 dark:text-slate-400">
                      {tbl.desc}
                    </td>
                    <td className="py-2.5 px-5 text-right font-mono tabular-nums font-medium text-slate-900 dark:text-slate-100">
                      {tbl.count}
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </section>
        </div>
      </div>
    </main>
  );
}
