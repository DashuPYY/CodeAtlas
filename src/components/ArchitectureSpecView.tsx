import { useState } from 'react';
import {
  Database,
  Download,
  KeyRound,
  Lock,
  Play,
  RefreshCw,
  RotateCcw,
  Shield,
  ShieldAlert,
  ShieldCheck,
  Terminal,
} from 'lucide-react';
import {
  executeMcpTool,
  MCP_TOOL_CATALOG,
  type McpToolExecutionResult,
  type McpToolName,
} from '../core/graphEngine';
import { generateSessionBearerToken } from '../core/knowledgeEngine';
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

type SecurityScenarioId = 'valid_loopback' | 'dns_rebinding' | 'bad_token';

const MCP_PORT = 17320;

export function ArchitectureSpecView({
  state,
  onChangeMcpPermission,
  onApplyMcpWrite,
  onUndo,
  onResetWorkspace,
}: ArchitectureSpecViewProps) {
  const [selectedTool, setSelectedTool] = useState<McpToolName>('inspect_symbol_context');
  const [targetSymbol, setTargetSymbol] = useState(
    'codelabe::engine::GitTracker::checkDrift'
  );
  const [noteQuery, setNoteQuery] = useState('死锁');
  const [mdRelPath, setMdRelPath] = useState('BOUNDARY.md');
  const [noteContent, setNoteContent] = useState(
    '---\nrole: hazard\nbind_files:\n  - src/engine/GitTracker.cpp\n---\n\n# AI 巡检补充记录\n\n已核对 [checkDrift](code://codelabe::engine::GitTracker::checkDrift) 逻辑并记录交接要点。'
  );
  const [cardTitle, setCardTitle] = useState('AI 架构巡检：补充 Git rename 防抖测试');
  const [cardSummary, setCardSummary] = useState(
    '由本机 MCP 写入，建议在 GitTracker::checkDrift 增加跨目录 rename 单元测试。'
  );
  const [sessionToken, setSessionToken] = useState<string>(() =>
    generateSessionBearerToken()
  );
  const [securityScenario, setSecurityScenario] =
    useState<SecurityScenarioId>('valid_loopback');
  const [lastResult, setLastResult] = useState<McpToolExecutionResult | null>(null);

  const schemaTables = [
    { name: 'projects', desc: '项目/代码仓库元数据', count: state.projects.length },
    { name: 'source_files', desc: '物理源码文件与提交热度', count: state.sourceFiles.length },
    { name: 'symbols', desc: 'AST 代码符号与 body_hash', count: state.symbols.length },
    { name: 'symbol_edges', desc: '静态调用与时间耦合边', count: state.symbolEdges.length },
    { name: 'canvas_nodes', desc: '空间画布节点与坐标', count: state.canvasNodes.length },
    { name: 'canvas_links', desc: '画布自由关系连线', count: state.canvasLinks.length },
    { name: 'notes', desc: '本地 Markdown 笔记与抽象角色索引', count: state.notes.length },
    { name: 'note_anchors', desc: '笔记-符号语义锚点与过期标记', count: state.noteAnchors.length },
    {
      name: 'search_fts',
      desc: 'FTS5 双轨索引（CJK Bigram + 精确符号）',
      count: state.symbols.length + state.notes.length + state.sourceFiles.length,
    },
    { name: 'tasks', desc: '研发任务与 Git Branch/Tag', count: state.tasks.length },
    { name: 'task_dependencies', desc: '甘特图 FS 前后依赖表', count: state.taskDependencies.length },
    { name: 'inbox_items', desc: '案头排错收集箱暂存表', count: state.inboxItems.length },
  ];

  const buildHttpHeadersForScenario = () => {
    if (securityScenario === 'dns_rebinding') {
      return {
        host: `evil.attacker:${MCP_PORT}`,
        origin: `http://evil.attacker:${MCP_PORT}`,
        authorization: `Bearer ${sessionToken}`,
        expectedPort: MCP_PORT,
        expectedToken: sessionToken,
      };
    }
    if (securityScenario === 'bad_token') {
      return {
        host: `127.0.0.1:${MCP_PORT}`,
        origin: `http://127.0.0.1:${MCP_PORT}`,
        authorization: 'Bearer unauthorized_token_sample',
        expectedPort: MCP_PORT,
        expectedToken: sessionToken,
      };
    }
    return {
      host: `127.0.0.1:${MCP_PORT}`,
      origin: `http://127.0.0.1:${MCP_PORT}`,
      authorization: `Bearer ${sessionToken}`,
      expectedPort: MCP_PORT,
      expectedToken: sessionToken,
    };
  };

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
      state,
      buildHttpHeadersForScenario()
    );
    setLastResult(result);

    if (result.ok && (result.mutatedNode || result.mutatedNote)) {
      const label = result.mutatedNote
        ? `MCP 写入文档：${result.mutatedNote.mdRelPath}`
        : `MCP: ${cardTitle}`;
      onApplyMcpWrite(label, result);
    }
  };

  const maskedToken = `${sessionToken.slice(0, 8)}••••••••${sessionToken.slice(-4)}`;
  const activeScenarioHeaders = buildHttpHeadersForScenario();

  return (
    <main className="flex-1 overflow-y-auto bg-slate-50 dark:bg-slate-950">
      <div className="max-w-[1280px] mx-auto px-4 lg:px-8 py-6 space-y-6">
        <div className="flex flex-col md:flex-row md:items-end justify-between gap-4">
          <div className="space-y-1">
            <h1 className="text-xl font-bold tracking-tight text-slate-900 dark:text-slate-100">
              本机安全 MCP 沙盒与 SQLite Schema 规范
            </h1>
            <p className="text-sm text-slate-600 dark:text-slate-400">
              验证 Streamable HTTP 抗 DNS 重绑定（固定回环 Host/Origin 白名单）、高熵 Bearer 令牌、2026 ToolAnnotations 与 _meta 新鲜度信封。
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
                  Streamable HTTP MCP (127.0.0.1:{MCP_PORT})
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

            {/* Anti-DNS-Rebinding + Session Bearer Token Guard */}
            <div
              data-testid="mcp-security-guard"
              className="rounded-xl border border-slate-200 dark:border-slate-800 bg-slate-50/80 dark:bg-slate-950/60 p-3.5 space-y-3"
            >
              <div className="flex flex-wrap items-center justify-between gap-2">
                <div className="flex items-center gap-1.5 text-xs font-semibold text-slate-800 dark:text-slate-100">
                  <Lock className="w-3.5 h-3.5 text-emerald-600 dark:text-emerald-400" />
                  <span>本机安全防线（Host/Origin 固定回环白名单 + Bearer 令牌）</span>
                </div>
                <div className="flex items-center gap-2 text-[11px] font-mono text-slate-500 dark:text-slate-400">
                  <KeyRound className="w-3 h-3" />
                  <span>{maskedToken}</span>
                  <button
                    type="button"
                    onClick={() => setSessionToken(generateSessionBearerToken())}
                    className="text-blue-600 dark:text-blue-400 hover:underline inline-flex items-center gap-0.5 cursor-pointer font-sans"
                  >
                    <RefreshCw className="w-3 h-3" />
                    轮换令牌
                  </button>
                </div>
              </div>

              <div
                role="group"
                aria-label="安全验证场景切换"
                className="grid grid-cols-1 sm:grid-cols-3 gap-1.5"
              >
                <button
                  type="button"
                  onClick={() => setSecurityScenario('valid_loopback')}
                  className={`px-2.5 py-1.5 rounded-lg border text-left text-xs transition-colors cursor-pointer ${
                    securityScenario === 'valid_loopback'
                      ? 'border-emerald-500 bg-emerald-50/70 dark:bg-emerald-950/40 text-emerald-800 dark:text-emerald-300 font-medium'
                      : 'border-slate-200 dark:border-slate-800 bg-white dark:bg-slate-900 text-slate-600 dark:text-slate-400'
                  }`}
                >
                  <div className="flex items-center gap-1">
                    <ShieldCheck className="w-3.5 h-3.5 shrink-0" />
                    <span>正常本机请求</span>
                  </div>
                  <div className="text-[10px] font-mono opacity-80 mt-0.5">
                    127.0.0.1 + 有效令牌
                  </div>
                </button>

                <button
                  type="button"
                  onClick={() => setSecurityScenario('dns_rebinding')}
                  className={`px-2.5 py-1.5 rounded-lg border text-left text-xs transition-colors cursor-pointer ${
                    securityScenario === 'dns_rebinding'
                      ? 'border-red-500 bg-red-50/70 dark:bg-red-950/40 text-red-700 dark:text-red-300 font-medium'
                      : 'border-slate-200 dark:border-slate-800 bg-white dark:bg-slate-900 text-slate-600 dark:text-slate-400'
                  }`}
                >
                  <div className="flex items-center gap-1">
                    <ShieldAlert className="w-3.5 h-3.5 shrink-0" />
                    <span>模拟 DNS 重绑定</span>
                  </div>
                  <div className="text-[10px] font-mono opacity-80 mt-0.5">
                    evil.attacker → 403
                  </div>
                </button>

                <button
                  type="button"
                  onClick={() => setSecurityScenario('bad_token')}
                  className={`px-2.5 py-1.5 rounded-lg border text-left text-xs transition-colors cursor-pointer ${
                    securityScenario === 'bad_token'
                      ? 'border-amber-500 bg-amber-50/70 dark:bg-amber-950/40 text-amber-800 dark:text-amber-300 font-medium'
                      : 'border-slate-200 dark:border-slate-800 bg-white dark:bg-slate-900 text-slate-600 dark:text-slate-400'
                  }`}
                >
                  <div className="flex items-center gap-1">
                    <KeyRound className="w-3.5 h-3.5 shrink-0" />
                    <span>模拟无效令牌</span>
                  </div>
                  <div className="text-[10px] font-mono opacity-80 mt-0.5">
                    Bearer 校验失败 → 401
                  </div>
                </button>
              </div>

              <div className="text-[11px] font-mono text-slate-500 dark:text-slate-400 flex flex-wrap gap-x-3 gap-y-1">
                <span>Host: {activeScenarioHeaders.host}</span>
                <span>Origin: {activeScenarioHeaders.origin}</span>
              </div>
            </div>

            {/* Tool Selection with 2026 ToolAnnotations */}
            <div className="grid grid-cols-1 sm:grid-cols-2 gap-2.5">
              {MCP_TOOL_CATALOG.map((tool) => {
                const active = selectedTool === tool.name;
                const hiddenInReadonly =
                  tool.requiresWrite && state.mcpPermission !== 'readwrite';
                return (
                  <button
                    key={tool.name}
                    type="button"
                    onClick={() => setSelectedTool(tool.name)}
                    className={`text-left p-3 rounded-lg border transition-colors cursor-pointer ${
                      active
                        ? 'border-blue-600 dark:border-blue-400 bg-blue-50/50 dark:bg-blue-950/40'
                        : 'border-slate-200 dark:border-slate-800 hover:border-slate-300 dark:hover:border-slate-700'
                    }`}
                  >
                    <div className="flex items-center justify-between gap-2">
                      <span className="text-xs font-semibold font-mono text-slate-900 dark:text-slate-100 truncate">
                        {tool.name}
                      </span>
                      <span
                        className={`text-[11px] font-medium shrink-0 ${
                          tool.requiresWrite
                            ? hiddenInReadonly
                              ? 'text-slate-400 dark:text-slate-500'
                              : 'text-amber-600 dark:text-amber-400'
                            : 'text-emerald-600 dark:text-emerald-400'
                        }`}
                      >
                        {tool.requiresWrite
                          ? hiddenInReadonly
                            ? '写 · 只读隐藏'
                            : '可撤销写'
                          : '只读'}
                      </span>
                    </div>
                    <p className="text-[11px] text-slate-500 dark:text-slate-400 mt-1 leading-relaxed">
                      {tool.summary}
                    </p>
                    <div className="mt-1.5 text-[10px] font-mono text-slate-400 dark:text-slate-500">
                      readOnly:{String(tool.annotations.readOnlyHint)} · destructive:
                      {String(tool.annotations.destructiveHint)} · openWorld:
                      {String(tool.annotations.openWorldHint)}
                    </div>
                  </button>
                );
              })}
            </div>

            {/* Contextual Tool Arguments */}
            <div className="space-y-3 pt-1">
              {(selectedTool === 'inspect_symbol_context' ||
                selectedTool === 'get_symbol_impact' ||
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
                    双轨检索关键词（支持“死锁”“红线”等双字中文与 C++ 符号）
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
                    Markdown 写入正文（含 YAML role / bind_files）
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

            {/* JSON-RPC Response Viewer with _meta Freshness Envelope */}
            {lastResult && (
              <div
                data-testid="mcp-result-box"
                className={`rounded-xl border p-4 space-y-2.5 ${
                  lastResult.ok
                    ? 'border-emerald-200 dark:border-emerald-900 bg-emerald-50/40 dark:bg-emerald-950/20'
                    : 'border-red-200 dark:border-red-900 bg-red-50/40 dark:bg-red-950/20'
                }`}
              >
                <div className="flex items-center justify-between gap-2 text-xs font-medium">
                  <span className="flex items-center gap-1.5 text-slate-900 dark:text-slate-100">
                    <Terminal className="w-3.5 h-3.5 shrink-0" />
                    {lastResult.message}
                  </span>
                  <span className="font-mono tabular-nums text-slate-500 shrink-0">
                    HTTP {lastResult.code}
                  </span>
                </div>

                {lastResult._meta && (
                  <div className="text-[11px] font-mono text-slate-600 dark:text-slate-400 flex flex-wrap gap-x-3 gap-y-1">
                    <span>commit: {lastResult._meta.indexed_commit}</span>
                    <span>staleness: {lastResult._meta.staleness}</span>
                    <span>redline_violations: {lastResult._meta.redline_violations}</span>
                    <span>drifted_anchors: {lastResult._meta.drifted_anchors}</span>
                  </div>
                )}

                {lastResult.payload !== undefined && (
                  <pre className="p-3 rounded-lg bg-slate-900 text-slate-100 text-[11px] font-mono overflow-x-auto max-h-80 leading-relaxed">
                    {JSON.stringify(
                      {
                        _meta: lastResult._meta,
                        result: lastResult.payload,
                      },
                      null,
                      2
                    )}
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
                  schema_v1.sql 核心数据表 (WAL + CJK FTS5)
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
