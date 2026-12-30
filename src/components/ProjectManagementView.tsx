import { useEffect, useState, type FormEvent } from 'react';
import {
  AlertTriangle,
  ArrowRight,
  CalendarClock,
  ClipboardCheck,
  FolderGit2,
  GitBranch,
  History,
  KanbanSquare,
  LayoutGrid,
  List,
  Plus,
  Search,
  Tag,
} from 'lucide-react';
import {
  detectGanttConflicts,
  diffDays,
  parseIsoDate,
} from '../core/ganttEngine';
import type { PmViewMode, TaskItem, TaskStatus, WorkspaceState } from '../core/models';
import { ActivityTimelinePanel } from './ActivityTimelinePanel';

interface ProjectManagementViewProps {
  state: WorkspaceState;
  initialViewMode?: PmViewMode;
  onOpenProjectMindMap: (projectId: string) => void;
  onUpdateTaskStatus: (taskId: string, status: TaskStatus) => void;
  onCreateTask: (task: Omit<TaskItem, 'id' | 'sortOrder'>) => void;
  onResolveGanttConflict: (successorId: string) => void;
  onOpenReleaseChecklist: () => void;
  onOpenNote: (noteId: string) => void;
  onFocusSymbol: (symbolId: string) => void;
  onExportWeeklyReport: (relPath: string, markdown: string) => void;
}

const STATUS_LABELS: Record<TaskStatus, string> = {
  TODO: '待办',
  IN_PROGRESS: '开发中',
  REVIEW: '评审中',
  DONE: '已完成',
};

const STATUS_ORDER: TaskStatus[] = ['TODO', 'IN_PROGRESS', 'REVIEW', 'DONE'];

export function ProjectManagementView({
  state,
  initialViewMode,
  onOpenProjectMindMap,
  onUpdateTaskStatus,
  onCreateTask,
  onResolveGanttConflict,
  onOpenReleaseChecklist,
  onOpenNote,
  onFocusSymbol,
  onExportWeeklyReport,
}: ProjectManagementViewProps) {
  const [viewMode, setViewMode] = useState<PmViewMode>(initialViewMode || 'gantt');
  const [filterProjectId, setFilterProjectId] = useState<string>('ALL');
  const [searchQuery, setSearchQuery] = useState('');
  const [showNewTaskForm, setShowNewTaskForm] = useState(false);

  useEffect(() => {
    if (initialViewMode) {
      setViewMode(initialViewMode);
    }
  }, [initialViewMode]);

  // New Task form state
  const [newTitle, setNewTitle] = useState('');
  const [newProjectId, setNewProjectId] = useState(state.activeProjectId);
  const [newBranch, setNewBranch] = useState('feat/new-module');
  const [newStartDate, setNewStartDate] = useState('2026-12-29');
  const [newDueDate, setNewDueDate] = useState('2027-01-05');
  const [formError, setFormError] = useState('');

  const filteredTasks = state.tasks.filter((task) => {
    if (filterProjectId !== 'ALL' && task.projectId !== filterProjectId) {
      return false;
    }
    if (searchQuery.trim()) {
      const q = searchQuery.trim().toLowerCase();
      return (
        task.title.toLowerCase().includes(q) ||
        task.gitBranch.toLowerCase().includes(q) ||
        (task.gitTag && task.gitTag.toLowerCase().includes(q))
      );
    }
    return true;
  });

  const conflicts = detectGanttConflicts(state.tasks, state.taskDependencies);
  const conflictBySuccessor = new Map(conflicts.map((c) => [c.successorId, c]));

  const handleSubmitTask = (e: FormEvent) => {
    e.preventDefault();
    if (!newTitle.trim()) {
      setFormError('请输入研发任务标题后再提交。');
      return;
    }
    if (parseIsoDate(newDueDate) < parseIsoDate(newStartDate)) {
      setFormError('截止日期不能早于开始日期。');
      return;
    }
    setFormError('');
    onCreateTask({
      projectId: newProjectId,
      title: newTitle.trim(),
      status: 'TODO',
      progress: 0,
      startDate: newStartDate,
      dueDate: newDueDate,
      gitBranch: newBranch.trim() || 'feat/unnamed',
    });
    setNewTitle('');
    setShowNewTaskForm(false);
  };

  // Gantt timeline window calculation
  const allDates = filteredTasks.flatMap((t) => [t.startDate, t.dueDate]).sort();
  const timelineStart = allDates[0] || '2026-12-18';
  const timelineEnd = allDates[allDates.length - 1] || '2027-01-12';
  const totalSpanDays = Math.max(14, diffDays(timelineStart, timelineEnd) + 2);

  return (
    <main className="flex-1 overflow-y-auto bg-slate-50 dark:bg-slate-950">
      <div className="max-w-[1320px] mx-auto px-4 lg:px-8 py-6 space-y-6">
        {/* Page Header & View Switcher */}
        <div className="flex flex-col md:flex-row md:items-end justify-between gap-4">
          <div className="space-y-1">
            <h1 className="text-xl font-bold tracking-tight text-slate-900 dark:text-slate-100">
              全栈研发项目管理五视图
            </h1>
            <p className="text-sm text-slate-600 dark:text-slate-400">
              统一追踪多仓库进度、Git 提交动态时间线、文档演进与甘特图依赖冲突，支持一键发布前巡检与周报导出。
            </p>
          </div>

          <div className="flex items-center flex-wrap gap-2">
            <div
              role="tablist"
              aria-label="项目管理视图切换"
              className="flex items-center gap-1 p-1 bg-slate-200/70 dark:bg-slate-800 rounded-lg"
            >
              {(
                [
                  { id: 'cards', label: '仓库卡片', icon: LayoutGrid },
                  { id: 'list', label: '任务列表', icon: List },
                  { id: 'kanban', label: '研发看板', icon: KanbanSquare },
                  { id: 'gantt', label: '甘特时间轴', icon: CalendarClock },
                  { id: 'timeline', label: '动态时间线', icon: History },
                ] as Array<{ id: PmViewMode; label: string; icon: typeof List }>
              ).map((tab) => {
                const Icon = tab.icon;
                const active = viewMode === tab.id;
                return (
                  <button
                    key={tab.id}
                    type="button"
                    role="tab"
                    aria-selected={active}
                    onClick={() => setViewMode(tab.id)}
                    className={`px-3 py-1.5 text-xs font-medium rounded-md transition-colors flex items-center gap-1.5 whitespace-nowrap cursor-pointer ${
                      active
                        ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                        : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
                    }`}
                  >
                    <Icon className="w-3.5 h-3.5" />
                    {tab.label}
                  </button>
                );
              })}
            </div>

            <button
              type="button"
              onClick={onOpenReleaseChecklist}
              className="px-3 py-2 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-200 hover:bg-slate-50 dark:hover:bg-slate-800 transition-colors flex items-center gap-1.5 whitespace-nowrap cursor-pointer"
            >
              <ClipboardCheck className="w-3.5 h-3.5 text-blue-600 dark:text-blue-400" />
              发布巡检
            </button>

            <button
              type="button"
              onClick={() => {
                setShowNewTaskForm((v) => !v);
                setFormError('');
              }}
              className="px-3.5 py-2 text-xs font-semibold rounded-lg bg-slate-900 dark:bg-blue-600 text-white hover:bg-slate-800 dark:hover:bg-blue-500 transition-colors flex items-center gap-1.5 whitespace-nowrap cursor-pointer"
            >
              <Plus className="w-3.5 h-3.5" />
              新建研发任务
            </button>
          </div>
        </div>

        {/* New Task Form */}
        {showNewTaskForm && (
          <form
            onSubmit={handleSubmitTask}
            noValidate
            className="bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl p-5 space-y-4"
          >
            <div className="flex items-center justify-between">
              <h2 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                新建研发任务与 Git 分支绑定
              </h2>
              <button
                type="button"
                onClick={() => setShowNewTaskForm(false)}
                className="text-xs text-slate-500 hover:text-slate-800 dark:hover:text-slate-200 cursor-pointer"
              >
                取消
              </button>
            </div>

            <div className="grid grid-cols-1 md:grid-cols-2 lg:grid-cols-5 gap-3">
              <div className="lg:col-span-2 space-y-1">
                <label
                  htmlFor="new-task-title"
                  className="text-xs font-medium text-slate-600 dark:text-slate-400"
                >
                  任务标题
                </label>
                <input
                  id="new-task-title"
                  type="text"
                  value={newTitle}
                  onChange={(e) => setNewTitle(e.target.value)}
                  placeholder="例如：接入 clangd 精确虚函数继承链"
                  className="w-full px-3 py-2 text-sm bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                />
              </div>

              <div className="space-y-1">
                <label
                  htmlFor="new-task-project"
                  className="text-xs font-medium text-slate-600 dark:text-slate-400"
                >
                  所属仓库
                </label>
                <select
                  id="new-task-project"
                  value={newProjectId}
                  onChange={(e) => setNewProjectId(e.target.value)}
                  className="w-full px-3 py-2 text-sm bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                >
                  {state.projects.map((p) => (
                    <option key={p.id} value={p.id}>
                      {p.name}
                    </option>
                  ))}
                </select>
              </div>

              <div className="space-y-1">
                <label
                  htmlFor="new-task-branch"
                  className="text-xs font-medium text-slate-600 dark:text-slate-400"
                >
                  关联 Git 分支
                </label>
                <input
                  id="new-task-branch"
                  type="text"
                  value={newBranch}
                  onChange={(e) => setNewBranch(e.target.value)}
                  className="w-full px-3 py-2 text-sm font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                />
              </div>

              <div className="grid grid-cols-2 gap-2">
                <div className="space-y-1">
                  <label
                    htmlFor="new-task-start"
                    className="text-xs font-medium text-slate-600 dark:text-slate-400"
                  >
                    开始
                  </label>
                  <input
                    id="new-task-start"
                    type="date"
                    value={newStartDate}
                    onChange={(e) => setNewStartDate(e.target.value)}
                    className="w-full px-2 py-2 text-xs font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                  />
                </div>
                <div className="space-y-1">
                  <label
                    htmlFor="new-task-due"
                    className="text-xs font-medium text-slate-600 dark:text-slate-400"
                  >
                    截止
                  </label>
                  <input
                    id="new-task-due"
                    type="date"
                    value={newDueDate}
                    onChange={(e) => setNewDueDate(e.target.value)}
                    className="w-full px-2 py-2 text-xs font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                  />
                </div>
              </div>
            </div>

            {formError && (
              <p role="alert" className="text-xs font-medium text-red-600 dark:text-red-400">
                {formError}
              </p>
            )}

            <div className="flex justify-end">
              <button
                type="submit"
                className="px-4 py-2 text-xs font-semibold rounded-lg bg-blue-600 hover:bg-blue-700 text-white transition-colors cursor-pointer"
              >
                保存研发任务
              </button>
            </div>
          </form>
        )}

        {/* Filter Bar (for task views) */}
        {viewMode !== 'cards' && viewMode !== 'timeline' && (
          <div className="flex flex-wrap items-center justify-between gap-3">
            <div className="flex items-center gap-3 flex-wrap">
              <div className="relative w-64">
                <Search
                  aria-hidden="true"
                  className="w-3.5 h-3.5 text-slate-400 absolute left-3 top-1/2 -translate-y-1/2 pointer-events-none"
                />
                <input
                  type="search"
                  value={searchQuery}
                  onChange={(e) => setSearchQuery(e.target.value)}
                  placeholder="筛选任务标题或 Git 分支..."
                  aria-label="筛选研发任务"
                  className="w-full pl-8 pr-3 py-1.5 text-xs bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
                />
              </div>

              <select
                aria-label="按仓库筛选任务"
                value={filterProjectId}
                onChange={(e) => setFilterProjectId(e.target.value)}
                className="px-3 py-1.5 text-xs bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-800 dark:text-slate-200 cursor-pointer"
              >
                <option value="ALL">全部代码仓库</option>
                {state.projects.map((p) => (
                  <option key={p.id} value={p.id}>
                    {p.name}
                  </option>
                ))}
              </select>
            </div>

            <div className="flex items-center gap-3 text-xs text-slate-500 dark:text-slate-400 tabular-nums">
              <span>共 {filteredTasks.length} 项任务</span>
              <span aria-hidden="true">·</span>
              <span
                className={
                  conflicts.length > 0
                    ? 'text-red-600 dark:text-red-400 font-medium'
                    : 'text-emerald-600 dark:text-emerald-400'
                }
              >
                {conflicts.length > 0
                  ? `${conflicts.length} 处甘特图依赖冲突`
                  : '无依赖冲突'}
              </span>
            </div>
          </div>
        )}

        {/* View 1: Multi-Repo Project Cards */}
        {viewMode === 'cards' && (
          <div className="grid grid-cols-1 md:grid-cols-2 gap-5">
            {state.projects.map((proj) => {
              const projFiles = state.sourceFiles.filter((f) => f.projectId === proj.id);
              const projSymbols = state.symbols.filter((s) => s.projectId === proj.id);
              const projNotes = state.notes.filter((n) => n.projectId === proj.id);
              const projDrifted = state.noteAnchors.filter(
                (a) => a.isDrifted && projSymbols.some((s) => s.id === a.symbolId)
              ).length;
              const totalChurn = projFiles.reduce((acc, f) => acc + f.commitChurn, 0);

              return (
                <article
                  key={proj.id}
                  className="bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl p-6 flex flex-col justify-between gap-5"
                >
                  <div className="space-y-3">
                    <div className="flex items-start justify-between gap-3">
                      <div>
                        <h2 className="text-base font-bold text-slate-900 dark:text-slate-100">
                          {proj.name}
                        </h2>
                        <div className="text-xs text-slate-500 dark:text-slate-400 mt-1 flex items-center gap-2 font-mono">
                          <FolderGit2 className="w-3.5 h-3.5" />
                          <span>{proj.repoRootPath}</span>
                          <span aria-hidden="true">·</span>
                          <span>HEAD {proj.lastIndexedOid}</span>
                        </div>
                      </div>
                      <span className="text-xs font-medium text-slate-600 dark:text-slate-300 shrink-0">
                        {proj.stage}
                      </span>
                    </div>

                    <div className="text-xs text-slate-500 dark:text-slate-400">
                      技术栈：{proj.languageStack} · 知识库目录：{proj.vaultSubdir}
                    </div>

                    <div className="space-y-1.5">
                      <div className="flex justify-between text-xs text-slate-600 dark:text-slate-400 tabular-nums">
                        <span>阶段完成度</span>
                        <span className="font-mono font-semibold text-slate-900 dark:text-slate-100">
                          {proj.progress}%
                        </span>
                      </div>
                      <div className="h-2 rounded-full bg-slate-100 dark:bg-slate-800 overflow-hidden">
                        <div
                          style={{ width: `${proj.progress}%` }}
                          className="h-full bg-blue-600 dark:bg-blue-500 rounded-full"
                        />
                      </div>
                    </div>

                    <div className="grid grid-cols-4 gap-3 pt-3 border-t border-slate-100 dark:border-slate-800">
                      <div>
                        <div className="text-[11px] text-slate-500 dark:text-slate-400">
                          AST 符号
                        </div>
                        <div className="text-base font-semibold font-mono tabular-nums text-slate-900 dark:text-slate-100 mt-0.5">
                          {projSymbols.length}
                        </div>
                      </div>
                      <div>
                        <div className="text-[11px] text-slate-500 dark:text-slate-400">
                          本地笔记
                        </div>
                        <div className="text-base font-semibold font-mono tabular-nums text-slate-900 dark:text-slate-100 mt-0.5">
                          {projNotes.length}
                        </div>
                      </div>
                      <div>
                        <div className="text-[11px] text-slate-500 dark:text-slate-400">
                          过期锚点
                        </div>
                        <div
                          className={`text-base font-semibold font-mono tabular-nums mt-0.5 ${
                            projDrifted > 0
                              ? 'text-amber-600 dark:text-amber-400'
                              : 'text-emerald-600 dark:text-emerald-400'
                          }`}
                        >
                          {projDrifted}
                        </div>
                      </div>
                      <div>
                        <div className="text-[11px] text-slate-500 dark:text-slate-400">
                          90天提交
                        </div>
                        <div className="text-base font-semibold font-mono tabular-nums text-slate-900 dark:text-slate-100 mt-0.5">
                          {totalChurn}
                        </div>
                      </div>
                    </div>
                  </div>

                  <div className="flex items-center justify-between pt-3 border-t border-slate-100 dark:border-slate-800">
                    <span className="text-xs text-slate-400 font-mono tabular-nums">
                      更新于 {proj.updatedAt}
                    </span>
                    <button
                      type="button"
                      onClick={() => onOpenProjectMindMap(proj.id)}
                      className="text-xs font-semibold text-blue-600 dark:text-blue-400 hover:underline flex items-center gap-1 cursor-pointer"
                    >
                      进入代码导图
                      <ArrowRight className="w-3.5 h-3.5" />
                    </button>
                  </div>
                </article>
              );
            })}
          </div>
        )}

        {/* View 2: Compact High-Density Task List */}
        {viewMode === 'list' && (
          <div className="bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl overflow-x-auto">
            {filteredTasks.length === 0 ? (
              <div className="p-10 text-center space-y-2">
                <p className="text-sm text-slate-500 dark:text-slate-400">
                  没有符合当前筛选条件的研发任务。
                </p>
              </div>
            ) : (
              <table className="w-full text-left border-collapse">
                <thead>
                  <tr className="border-b border-slate-200 dark:border-slate-800 text-xs text-slate-500 dark:text-slate-400">
                    <th className="py-3 px-4 font-medium">任务名称</th>
                    <th className="py-3 px-4 font-medium">仓库</th>
                    <th className="py-3 px-4 font-medium">状态</th>
                    <th className="py-3 px-4 font-medium">Git 分支 / Tag</th>
                    <th className="py-3 px-4 font-medium text-right">排期</th>
                  </tr>
                </thead>
                <tbody className="divide-y divide-slate-100 dark:divide-slate-800 text-xs">
                  {filteredTasks.map((task) => {
                    const project = state.projects.find((p) => p.id === task.projectId);
                    const conflict = conflictBySuccessor.get(task.id);
                    return (
                      <tr
                        key={task.id}
                        className="hover:bg-slate-50/80 dark:hover:bg-slate-800/40 transition-colors"
                      >
                        <td className="py-3 px-4 font-medium text-slate-900 dark:text-slate-100">
                          <div>{task.title}</div>
                          {conflict && (
                            <div className="text-[11px] text-red-600 dark:text-red-400 mt-0.5">
                              依赖冲突：早于前置任务“{conflict.predecessorTitle}”结束日期
                            </div>
                          )}
                        </td>
                        <td className="py-3 px-4 text-slate-600 dark:text-slate-400 whitespace-nowrap">
                          {project?.name}
                        </td>
                        <td className="py-3 px-4 whitespace-nowrap">
                          <select
                            aria-label={`修改 ${task.title} 状态`}
                            value={task.status}
                            onChange={(e) =>
                              onUpdateTaskStatus(task.id, e.target.value as TaskStatus)
                            }
                            className="px-2 py-1 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-950 text-slate-800 dark:text-slate-200 cursor-pointer"
                          >
                            {STATUS_ORDER.map((s) => (
                              <option key={s} value={s}>
                                {STATUS_LABELS[s]}
                              </option>
                            ))}
                          </select>
                        </td>
                        <td className="py-3 px-4 font-mono text-slate-600 dark:text-slate-400 whitespace-nowrap">
                          <span>{task.gitBranch}</span>
                          {task.gitTag && (
                            <span className="ml-2 text-blue-600 dark:text-blue-400">
                              {task.gitTag}
                            </span>
                          )}
                        </td>
                        <td className="py-3 px-4 text-right font-mono tabular-nums text-slate-500 dark:text-slate-400 whitespace-nowrap">
                          {task.startDate} ~ {task.dueDate}
                        </td>
                      </tr>
                    );
                  })}
                </tbody>
              </table>
            )}
          </div>
        )}

        {/* View 3: Kanban Board */}
        {viewMode === 'kanban' && (
          <div className="grid grid-cols-1 md:grid-cols-2 xl:grid-cols-4 gap-4">
            {STATUS_ORDER.map((status) => {
              const colTasks = filteredTasks.filter((t) => t.status === status);
              return (
                <section
                  key={status}
                  aria-label={`${STATUS_LABELS[status]}列`}
                  className="bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl p-4 space-y-3"
                >
                  <div className="flex items-center justify-between pb-2 border-b border-slate-100 dark:border-slate-800">
                    <h2 className="text-xs font-semibold text-slate-900 dark:text-slate-100">
                      {STATUS_LABELS[status]}
                    </h2>
                    <span className="text-xs font-mono tabular-nums text-slate-400">
                      {colTasks.length}
                    </span>
                  </div>

                  {colTasks.length === 0 ? (
                    <p className="text-xs text-slate-400 py-4 text-center">暂无任务</p>
                  ) : (
                    <div className="space-y-3">
                      {colTasks.map((task) => {
                        const nextIdx = (STATUS_ORDER.indexOf(task.status) + 1) % STATUS_ORDER.length;
                        const nextStatus = STATUS_ORDER[nextIdx];
                        return (
                          <div
                            key={task.id}
                            className="p-3.5 rounded-lg bg-slate-50 dark:bg-slate-950 border border-slate-200/80 dark:border-slate-800 space-y-2.5"
                          >
                            <div className="text-xs font-semibold text-slate-900 dark:text-slate-100 leading-snug">
                              {task.title}
                            </div>
                            <div className="flex items-center flex-wrap gap-x-2 gap-y-1 text-[11px] font-mono text-slate-500 dark:text-slate-400">
                              <span className="inline-flex items-center gap-1">
                                <GitBranch className="w-3 h-3" />
                                {task.gitBranch}
                              </span>
                              {task.gitTag && (
                                <span className="inline-flex items-center gap-1 text-blue-600 dark:text-blue-400">
                                  <Tag className="w-3 h-3" />
                                  {task.gitTag}
                                </span>
                              )}
                            </div>
                            <div className="flex items-center justify-between pt-1.5 border-t border-slate-200/70 dark:border-slate-800 text-[11px]">
                              <span className="font-mono tabular-nums text-slate-400">
                                截止 {task.dueDate}
                              </span>
                              <button
                                type="button"
                                onClick={() => onUpdateTaskStatus(task.id, nextStatus)}
                                className="text-blue-600 dark:text-blue-400 font-medium hover:underline cursor-pointer"
                              >
                                流转至{STATUS_LABELS[nextStatus]}
                              </button>
                            </div>
                          </div>
                        );
                      })}
                    </div>
                  )}
                </section>
              );
            })}
          </div>
        )}

        {/* View 4: Gantt Timeline with Dependency Conflict Detection */}
        {viewMode === 'gantt' && (
          <div className="bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-xl overflow-hidden">
            <div className="px-5 py-3.5 border-b border-slate-200 dark:border-slate-800 flex flex-wrap items-center justify-between gap-2">
              <div className="text-xs font-semibold text-slate-900 dark:text-slate-100">
                甘特时间轴与 Git 里程碑（FS 前后依赖实时校验）
              </div>
              <div className="text-xs font-mono tabular-nums text-slate-500 dark:text-slate-400">
                周期 {timelineStart} 至 {timelineEnd}
              </div>
            </div>

            {filteredTasks.length === 0 ? (
              <div className="p-10 text-center text-sm text-slate-500 dark:text-slate-400">
                当前筛选下暂无排期任务。
              </div>
            ) : (
              <div className="divide-y divide-slate-100 dark:divide-slate-800">
                {filteredTasks.map((task) => {
                  const conflict = conflictBySuccessor.get(task.id);
                  const offsetDays = Math.max(0, diffDays(timelineStart, task.startDate));
                  const durationDays = Math.max(1, diffDays(task.startDate, task.dueDate) + 1);
                  const leftPct = (offsetDays / totalSpanDays) * 100;
                  const widthPct = Math.min(
                    100 - leftPct,
                    Math.max(8, (durationDays / totalSpanDays) * 100)
                  );

                  return (
                    <div
                      key={task.id}
                      className={`px-5 py-4 grid grid-cols-1 lg:grid-cols-12 gap-4 items-center ${
                        conflict ? 'bg-red-50/40 dark:bg-red-950/20' : ''
                      }`}
                    >
                      <div className="lg:col-span-5 space-y-1">
                        <div className="flex items-center gap-2 flex-wrap">
                          <span className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                            {task.title}
                          </span>
                          {conflict && (
                            <span className="inline-flex items-center gap-1 text-xs font-semibold text-red-600 dark:text-red-400">
                              <AlertTriangle className="w-3.5 h-3.5" />
                              依赖冲突（重叠 {conflict.overlapDays} 天）
                            </span>
                          )}
                        </div>
                        <div className="flex items-center flex-wrap gap-x-2 gap-y-1 text-xs text-slate-500 dark:text-slate-400 font-mono tabular-nums">
                          <span>{STATUS_LABELS[task.status]}</span>
                          <span aria-hidden="true">·</span>
                          <span>{task.gitBranch}</span>
                          {task.gitTag && (
                            <>
                              <span aria-hidden="true">·</span>
                              <span className="text-blue-600 dark:text-blue-400">
                                {task.gitTag}
                              </span>
                            </>
                          )}
                          <span aria-hidden="true">·</span>
                          <span>
                            {task.startDate} ~ {task.dueDate}
                          </span>
                        </div>
                      </div>

                      <div className="lg:col-span-5">
                        <div className="relative h-8 rounded-lg bg-slate-100 dark:bg-slate-800/80 overflow-hidden">
                          <div
                            style={{ left: `${leftPct}%`, width: `${widthPct}%` }}
                            className={`absolute top-1 bottom-1 rounded-md px-2 flex items-center justify-between text-[11px] font-mono tabular-nums text-white ${
                              conflict
                                ? 'bg-red-600 dark:bg-red-500'
                                : task.status === 'DONE'
                                ? 'bg-emerald-600 dark:bg-emerald-500'
                                : 'bg-blue-600 dark:bg-blue-500'
                            }`}
                          >
                            <span className="truncate">{task.progress}%</span>
                          </div>
                        </div>
                      </div>

                      <div className="lg:col-span-2 flex lg:justify-end">
                        {conflict ? (
                          <button
                            type="button"
                            onClick={() => onResolveGanttConflict(task.id)}
                            className="px-3 py-1.5 text-xs font-semibold rounded-lg bg-red-600 hover:bg-red-700 text-white transition-colors whitespace-nowrap cursor-pointer"
                          >
                            顺延解决冲突
                          </button>
                        ) : (
                          <span className="text-xs text-slate-400 font-mono tabular-nums">
                            {durationDays} 天
                          </span>
                        )}
                      </div>
                    </div>
                  );
                })}
              </div>
            )}
          </div>
        )}

        {/* View 5: Activity Timeline + Weekly Report Export */}
        {viewMode === 'timeline' && (
          <ActivityTimelinePanel
            state={state}
            filterProjectId={filterProjectId}
            onOpenNote={onOpenNote}
            onFocusSymbol={onFocusSymbol}
            onExportWeeklyReport={onExportWeeklyReport}
          />
        )}
      </div>
    </main>
  );
}
