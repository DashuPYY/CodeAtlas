import { useState, type FormEvent } from 'react';
import {
  Archive,
  Bug,
  CheckCircle2,
  Pin,
  Plus,
} from 'lucide-react';
import type { InboxItemType, WorkspaceState } from '../core/models';

interface InboxViewProps {
  state: WorkspaceState;
  onAddInboxItem: (payload: {
    itemType: InboxItemType;
    title: string;
    content: string;
    suggestedProjId: string;
    targetSymbolId?: string;
  }) => void;
  onPinToCanvas: (inboxId: string) => void;
  onToggleArchive: (inboxId: string) => void;
}

const TYPE_LABELS: Record<InboxItemType, string> = {
  asan: 'ASan 报告',
  crash: '崩溃堆栈',
  protocol: '协议抓包',
  note: '排错灵感',
};

export function InboxView({
  state,
  onAddInboxItem,
  onPinToCanvas,
  onToggleArchive,
}: InboxViewProps) {
  const [filter, setFilter] = useState<'active' | 'archived' | 'all'>('active');
  const [itemType, setItemType] = useState<InboxItemType>('asan');
  const [title, setTitle] = useState('');
  const [content, setContent] = useState('');
  const [projId, setProjId] = useState(state.activeProjectId);
  const [symbolId, setSymbolId] = useState('');
  const [error, setError] = useState('');

  const projectSymbols = state.symbols.filter((s) => s.projectId === projId);

  const visibleItems = state.inboxItems.filter((item) => {
    if (filter === 'active') return !item.isArchived;
    if (filter === 'archived') return item.isArchived;
    return true;
  });

  const handleSubmit = (e: FormEvent) => {
    e.preventDefault();
    if (!title.trim() || !content.trim()) {
      setError('请填写标题和堆栈/排错正文内容。');
      return;
    }
    setError('');
    onAddInboxItem({
      itemType,
      title: title.trim(),
      content: content.trim(),
      suggestedProjId: projId,
      targetSymbolId: symbolId || projectSymbols[0]?.id,
    });
    setTitle('');
    setContent('');
  };

  return (
    <main className="flex-1 overflow-y-auto bg-slate-50 dark:bg-slate-950">
      <div className="max-w-[1200px] mx-auto px-4 lg:px-8 py-6 space-y-6">
        <div className="flex flex-col sm:flex-row sm:items-end justify-between gap-4">
          <div className="space-y-1">
            <h1 className="text-xl font-bold tracking-tight text-slate-900 dark:text-slate-100">
              案头排错收集箱
            </h1>
            <p className="text-sm text-slate-600 dark:text-slate-400">
              随时暂存崩溃堆栈、ASan 报告与协议备忘；排错完成后一键整理为复盘卡片并钉在对应代码节点旁。
            </p>
          </div>

          <div
            role="tablist"
            aria-label="案头筛选"
            className="flex items-center gap-1 p-1 bg-slate-200/70 dark:bg-slate-800 rounded-lg self-start"
          >
            {(
              [
                { id: 'active', label: '待整理' },
                { id: 'archived', label: '已归档' },
                { id: 'all', label: '全部' },
              ] as const
            ).map((tab) => (
              <button
                key={tab.id}
                type="button"
                role="tab"
                aria-selected={filter === tab.id}
                onClick={() => setFilter(tab.id)}
                className={`px-3 py-1.5 text-xs font-medium rounded-md transition-colors whitespace-nowrap cursor-pointer ${
                  filter === tab.id
                    ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                    : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
                }`}
              >
                {tab.label}
              </button>
            ))}
          </div>
        </div>

        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6 items-start">
          {/* Quick Capture Form */}
          <form
            onSubmit={handleSubmit}
            noValidate
            className="lg:col-span-5 bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl p-5 space-y-4"
          >
            <h2 className="text-sm font-semibold text-slate-900 dark:text-slate-100 flex items-center gap-1.5">
              <Plus className="w-4 h-4 text-blue-600 dark:text-blue-400" />
              快速暂存排错现场
            </h2>

            <div className="grid grid-cols-2 gap-3">
              <div className="space-y-1">
                <label
                  htmlFor="inbox-type"
                  className="text-xs font-medium text-slate-600 dark:text-slate-400"
                >
                  记录类型
                </label>
                <select
                  id="inbox-type"
                  value={itemType}
                  onChange={(e) => setItemType(e.target.value as InboxItemType)}
                  className="w-full px-3 py-2 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                >
                  {Object.entries(TYPE_LABELS).map(([k, v]) => (
                    <option key={k} value={k}>
                      {v}
                    </option>
                  ))}
                </select>
              </div>

              <div className="space-y-1">
                <label
                  htmlFor="inbox-project"
                  className="text-xs font-medium text-slate-600 dark:text-slate-400"
                >
                  关联仓库
                </label>
                <select
                  id="inbox-project"
                  value={projId}
                  onChange={(e) => {
                    setProjId(e.target.value);
                    setSymbolId('');
                  }}
                  className="w-full px-3 py-2 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                >
                  {state.projects.map((p) => (
                    <option key={p.id} value={p.id}>
                      {p.name}
                    </option>
                  ))}
                </select>
              </div>
            </div>

            <div className="space-y-1">
              <label
                htmlFor="inbox-symbol"
                className="text-xs font-medium text-slate-600 dark:text-slate-400"
              >
                锚定目标代码符号（用于一键钉入导图）
              </label>
              <select
                id="inbox-symbol"
                value={symbolId || projectSymbols[0]?.id || ''}
                onChange={(e) => setSymbolId(e.target.value)}
                className="w-full px-3 py-2 text-xs font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
              >
                {projectSymbols.map((s) => (
                  <option key={s.id} value={s.id}>
                    {s.shortName}
                  </option>
                ))}
              </select>
            </div>

            <div className="space-y-1">
              <label
                htmlFor="inbox-title"
                className="text-xs font-medium text-slate-600 dark:text-slate-400"
              >
                问题标题
              </label>
              <input
                id="inbox-title"
                type="text"
                value={title}
                onChange={(e) => setTitle(e.target.value)}
                placeholder="例如：SQLite WAL 多线程锁冲突 SQLITE_BUSY"
                className="w-full px-3 py-2 text-sm bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
              />
            </div>

            <div className="space-y-1">
              <label
                htmlFor="inbox-content"
                className="text-xs font-medium text-slate-600 dark:text-slate-400"
              >
                堆栈 / 日志 / 复盘要点
              </label>
              <textarea
                id="inbox-content"
                rows={5}
                value={content}
                onChange={(e) => setContent(e.target.value)}
                placeholder="粘贴堆栈、ASan 片段或排查结论..."
                className="w-full p-3 text-xs font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
              />
            </div>

            {error && (
              <p role="alert" className="text-xs font-medium text-red-600 dark:text-red-400">
                {error}
              </p>
            )}

            <button
              type="submit"
              className="w-full py-2 text-xs font-semibold rounded-lg bg-blue-600 hover:bg-blue-700 text-white transition-colors cursor-pointer"
            >
              收入案头暂存
            </button>
          </form>

          {/* Inbox Stream */}
          <div className="lg:col-span-7 space-y-4">
            {visibleItems.length === 0 ? (
              <div className="bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl p-10 text-center space-y-2">
                <p className="text-sm font-medium text-slate-700 dark:text-slate-300">
                  当前分类下暂无案头记录
                </p>
                <p className="text-xs text-slate-500 dark:text-slate-400">
                  在左侧快速暂存崩溃堆栈或排查思路，修完 Bug 后即可一键转化为空间导图复盘卡。
                </p>
              </div>
            ) : (
              visibleItems.map((item) => {
                const proj = state.projects.find((p) => p.id === item.suggestedProjId);
                const sym = state.symbols.find((s) => s.id === item.targetSymbolId);

                return (
                  <article
                    key={item.id}
                    className="bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl p-5 space-y-3"
                  >
                    <div className="flex items-start justify-between gap-3">
                      <div className="space-y-1">
                        <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                          {item.title}
                        </h3>
                        <div className="flex items-center flex-wrap gap-x-2 gap-y-1 text-xs text-slate-500 dark:text-slate-400">
                          <span className="inline-flex items-center gap-1 font-medium text-slate-700 dark:text-slate-300">
                            <Bug className="w-3.5 h-3.5 text-amber-600 dark:text-amber-400" />
                            {TYPE_LABELS[item.itemType]}
                          </span>
                          <span aria-hidden="true">·</span>
                          <span>{proj?.name}</span>
                          {sym && (
                            <>
                              <span aria-hidden="true">·</span>
                              <span className="font-mono text-blue-600 dark:text-blue-400">
                                {sym.shortName}
                              </span>
                            </>
                          )}
                          <span aria-hidden="true">·</span>
                          <span className="font-mono tabular-nums">{item.createdAt}</span>
                        </div>
                      </div>

                      {item.isArchived && (
                        <span className="inline-flex items-center gap-1 text-xs text-emerald-600 dark:text-emerald-400 font-medium shrink-0">
                          <CheckCircle2 className="w-3.5 h-3.5" />
                          已整理
                        </span>
                      )}
                    </div>

                    <pre className="p-3 rounded-lg bg-slate-50 dark:bg-slate-950 border border-slate-200/80 dark:border-slate-800 text-xs font-mono leading-relaxed text-slate-700 dark:text-slate-300 whitespace-pre-wrap overflow-x-auto">
                      {item.content}
                    </pre>

                    <div className="flex items-center justify-end gap-2 pt-1">
                      <button
                        type="button"
                        onClick={() => onToggleArchive(item.id)}
                        className="px-3 py-1.5 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 text-slate-600 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 flex items-center gap-1.5 cursor-pointer"
                      >
                        <Archive className="w-3.5 h-3.5" />
                        {item.isArchived ? '移回待整理' : '标记归档'}
                      </button>

                      {!item.isArchived && (
                        <button
                          type="button"
                          onClick={() => onPinToCanvas(item.id)}
                          className="px-3.5 py-1.5 text-xs font-semibold rounded-lg bg-slate-900 dark:bg-blue-600 text-white hover:bg-slate-800 dark:hover:bg-blue-500 transition-colors flex items-center gap-1.5 cursor-pointer"
                        >
                          <Pin className="w-3.5 h-3.5" />
                          生成复盘卡并钉入导图
                        </button>
                      )}
                    </div>
                  </article>
                );
              })
            )}
          </div>
        </div>
      </div>
    </main>
  );
}
