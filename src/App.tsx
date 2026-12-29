import { useCallback, useEffect, useState } from 'react';
import { TopBar } from './components/TopBar';
import { MindMapSidebar } from './components/MindMapSidebar';
import { MindMapCanvas } from './components/MindMapCanvas';
import { InspectorPanel } from './components/InspectorPanel';
import { ProjectManagementView } from './components/ProjectManagementView';
import { InboxView } from './components/InboxView';
import { ArchitectureSpecView } from './components/ArchitectureSpecView';
import {
  buildUndoSnapshot,
  computeBodyHash,
  type McpToolExecutionResult,
  type SearchHit,
} from './core/graphEngine';
import { resolveSuccessorConflict } from './core/ganttEngine';
import type {
  CanvasLink,
  CanvasNode,
  InboxItemType,
  McpPermission,
  Note,
  NoteAnchor,
  SemanticZoomLevel,
  TaskItem,
  TaskStatus,
  WorkspaceState,
  WorkspaceTab,
} from './core/models';
import {
  loadThemePreference,
  loadWorkspaceState,
  resetWorkspaceState,
  saveThemePreference,
  saveWorkspaceState,
} from './core/storage';

export function App() {
  const [state, setState] = useState<WorkspaceState>(() => loadWorkspaceState());
  const [theme, setTheme] = useState<'light' | 'dark'>(() => loadThemePreference());
  const [activeTab, setActiveTab] = useState<WorkspaceTab>('mindmap');
  const [selectedNodeId, setSelectedNodeId] = useState<string | null>('node-git-drift');
  const [activeTopic, setActiveTopic] = useState<string>('ALL');
  const [zoomLevel, setZoomLevel] = useState<SemanticZoomLevel>('symbol');
  const [heatmapMode, setHeatmapMode] = useState<boolean>(false);
  const [inspectorOpen, setInspectorOpen] = useState<boolean>(() =>
    typeof window !== 'undefined' ? window.innerWidth >= 1024 : true
  );
  const [activeInspectorTab, setActiveInspectorTab] = useState<'code' | 'note'>('code');
  const [activeNoteId, setActiveNoteId] = useState<string | null>('note-drift-design');
  const [radialMenuOpen, setRadialMenuOpen] = useState<boolean>(false);
  const [mobileSidebarOpen, setMobileSidebarOpen] = useState<boolean>(false);
  const [notice, setNotice] = useState<string | null>(null);

  // Persist workspace to localStorage
  useEffect(() => {
    saveWorkspaceState(state);
  }, [state]);

  // Sync dark class on <html>
  useEffect(() => {
    const root = document.documentElement;
    if (theme === 'dark') {
      root.classList.add('dark');
    } else {
      root.classList.remove('dark');
    }
    saveThemePreference(theme);
  }, [theme]);

  // Auto-dismiss quiet feedback notice
  useEffect(() => {
    if (!notice) return;
    const timer = window.setTimeout(() => setNotice(null), 3200);
    return () => window.clearTimeout(timer);
  }, [notice]);

  const showNotice = useCallback((msg: string) => {
    setNotice(msg);
  }, []);

  const pushUndoAndMutate = useCallback(
    (
      label: string,
      source: 'user' | 'mcp',
      updater: (prev: WorkspaceState) => WorkspaceState
    ) => {
      setState((prev) => {
        const snapshot = buildUndoSnapshot(prev);
        const next = updater(prev);
        return {
          ...next,
          undoStack: [
            ...prev.undoStack.slice(-19),
            {
              id: `undo-${Date.now()}`,
              label,
              source,
              timestamp: new Date().toLocaleTimeString('zh-CN', {
                hour: '2-digit',
                minute: '2-digit',
                second: '2-digit',
              }),
              snapshot,
            },
          ],
        };
      });
    },
    []
  );

  const handleUndo = useCallback(() => {
    setState((prev) => {
      if (prev.undoStack.length === 0) return prev;
      const last = prev.undoStack[prev.undoStack.length - 1];
      showNotice(`已撤销：${last.label}`);
      return {
        ...prev,
        canvasNodes: last.snapshot.canvasNodes,
        canvasLinks: last.snapshot.canvasLinks,
        notes: last.snapshot.notes,
        noteAnchors: last.snapshot.noteAnchors,
        inboxItems: last.snapshot.inboxItems,
        undoStack: prev.undoStack.slice(0, -1),
      };
    });
  }, [showNotice]);

  // Keyboard shortcuts: Space (toggle inspector), A (toggle radial menu), Ctrl/Cmd+Z (undo)
  useEffect(() => {
    const handleKeyDown = (e: KeyboardEvent) => {
      const target = e.target as HTMLElement | null;
      const isEditing =
        target &&
        (target.tagName === 'INPUT' ||
          target.tagName === 'TEXTAREA' ||
          target.tagName === 'SELECT' ||
          target.isContentEditable);
      if (isEditing) return;

      if ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === 'z') {
        e.preventDefault();
        handleUndo();
        return;
      }

      if (activeTab !== 'mindmap') return;

      if (e.code === 'Space') {
        e.preventDefault();
        setInspectorOpen((v) => !v);
      } else if (e.key.toLowerCase() === 'a') {
        e.preventDefault();
        setRadialMenuOpen((v) => !v);
      } else if (e.key === 'Escape') {
        setRadialMenuOpen(false);
      }
    };

    window.addEventListener('keydown', handleKeyDown);
    return () => window.removeEventListener('keydown', handleKeyDown);
  }, [activeTab, handleUndo]);

  const activeNode =
    state.canvasNodes.find(
      (n) => n.projectId === state.activeProjectId && n.id === selectedNodeId
    ) || state.canvasNodes.find((n) => n.projectId === state.activeProjectId);
  const selectedSymbolId = activeNode?.targetSymbolId || null;

  const handleSelectProject = (projectId: string) => {
    setState((prev) => ({ ...prev, activeProjectId: projectId }));
    setActiveTopic('ALL');
    const firstNode = state.canvasNodes.find((n) => n.projectId === projectId);
    setSelectedNodeId(firstNode?.id || null);
    const firstNote = state.notes.find((n) => n.projectId === projectId);
    setActiveNoteId(firstNote?.id || null);
  };

  const handleSelectSymbol = (symbolId: string) => {
    const node = state.canvasNodes.find((n) => n.targetSymbolId === symbolId);
    if (node) {
      if (node.projectId !== state.activeProjectId) {
        setState((prev) => ({ ...prev, activeProjectId: node.projectId }));
      }
      setSelectedNodeId(node.id);
    }
    setActiveTab('mindmap');
    setInspectorOpen(true);
  };

  const handleSelectSymbolByQname = (qname: string) => {
    const sym = state.symbols.find((s) => s.qualifiedName === qname);
    if (sym) {
      handleSelectSymbol(sym.id);
      setActiveInspectorTab('code');
      showNotice(`已定位至 ${sym.shortName}`);
    }
  };

  const handleSelectSearchHit = (hit: SearchHit) => {
    if (hit.entityType === 'symbol') {
      handleSelectSymbol(hit.entityId);
      setActiveInspectorTab('code');
    } else if (hit.entityType === 'note') {
      setState((prev) => ({ ...prev, activeProjectId: hit.projectId }));
      setActiveNoteId(hit.entityId);
      setActiveInspectorTab('note');
      setInspectorOpen(true);
      setActiveTab('mindmap');
    } else if (hit.entityType === 'file') {
      const sym = state.symbols.find((s) => s.fileId === hit.entityId);
      if (sym) handleSelectSymbol(sym.id);
    } else if (hit.entityType === 'task') {
      setActiveTab('pm');
    }
  };

  const handleMoveNode = useCallback((nodeId: string, posX: number, posY: number) => {
    setState((prev) => ({
      ...prev,
      canvasNodes: prev.canvasNodes.map((n) =>
        n.id === nodeId ? { ...n, posX, posY } : n
      ),
    }));
  }, []);

  const handleToggleCollapseNode = (nodeId: string) => {
    setState((prev) => ({
      ...prev,
      canvasNodes: prev.canvasNodes.map((n) =>
        n.id === nodeId ? { ...n, isCollapsed: !n.isCollapsed } : n
      ),
    }));
  };

  const handleAddStickyNote = (nearNodeId?: string) => {
    const anchor = state.canvasNodes.find((n) => n.id === nearNodeId) || activeNode;
    const newId = `sticky-${Date.now()}`;
    const newNode: CanvasNode = {
      id: newId,
      projectId: state.activeProjectId,
      boardName: 'main',
      nodeType: 'sticky',
      title: '架构批注卡片',
      subtitle: '自由批注 · 零侵入源码',
      clusterId: anchor?.clusterId ?? 1,
      stickyNote: '记录跨模块边界约定或待重构事项，可拖拽调整位置并连线。',
      posX: anchor ? anchor.posX + 270 : 320,
      posY: anchor ? anchor.posY + 40 : 220,
      isPinned: false,
      isCollapsed: false,
    };

    pushUndoAndMutate('新增画布批注卡片', 'user', (prev) => ({
      ...prev,
      canvasNodes: [...prev.canvasNodes, newNode],
      canvasLinks: anchor
        ? [
            ...prev.canvasLinks,
            {
              id: `clink-${Date.now()}`,
              projectId: prev.activeProjectId,
              boardName: 'main',
              srcNodeId: anchor.id,
              dstNodeId: newId,
              label: '批注关联',
              colorHex: '#64748B',
              isDashed: true,
            },
          ]
        : prev.canvasLinks,
    }));
    setSelectedNodeId(newId);
    showNotice('已添加画布批注卡（可撤销）');
  };

  const handleCreateCustomLink = (
    srcNodeId: string,
    dstNodeId: string,
    label: string
  ) => {
    const link: CanvasLink = {
      id: `clink-${Date.now()}`,
      projectId: state.activeProjectId,
      boardName: 'main',
      srcNodeId,
      dstNodeId,
      label,
      colorHex: '#2563EB',
      isDashed: true,
    };
    pushUndoAndMutate('创建画布关系连线', 'user', (prev) => ({
      ...prev,
      canvasLinks: [...prev.canvasLinks, link],
    }));
    showNotice('已创建自定义虚线关联');
  };

  const handleCreateNote = (forNodeId?: string) => {
    const targetNode =
      state.canvasNodes.find((n) => n.id === forNodeId) || activeNode;
    const targetSymbol = targetNode?.targetSymbolId
      ? state.symbols.find((s) => s.id === targetNode.targetSymbolId)
      : state.symbols.find((s) => s.projectId === state.activeProjectId);

    const activeProj = state.projects.find((p) => p.id === state.activeProjectId);
    const noteId = `note-${Date.now()}`;
    const slug = `note-${String(Date.now()).slice(-4)}.md`;
    const newNote: Note = {
      id: noteId,
      projectId: state.activeProjectId,
      mdRelPath: `${activeProj?.vaultSubdir || 'vault'}/${slug}`,
      title: targetSymbol
        ? `${targetSymbol.shortName} 实现笔记`
        : '新建架构思考笔记',
      tags: ['笔记'],
      updatedAt: new Date().toISOString().slice(0, 16).replace('T', ' '),
      content: targetSymbol
        ? `# ${targetSymbol.shortName} 实现要点\n\n已通过语义锚点绑定至 [${targetSymbol.shortName}](code://${targetSymbol.qualifiedName})。\n\n- 核心职责：\n- 边界条件与并发约束：`
        : `# 架构笔记\n\n在此记录模块边界、协议契约或踩坑复盘。`,
    };

    const newAnchor: NoteAnchor | null = targetSymbol
      ? {
          id: `anchor-${Date.now()}`,
          noteId,
          symbolId: targetSymbol.id,
          fileId: targetSymbol.fileId,
          anchoredQname: targetSymbol.qualifiedName,
          anchoredCommit: activeProj?.lastIndexedOid || 'HEAD',
          anchoredBodyHash: targetSymbol.bodyHash,
          isDrifted: false,
        }
      : null;

    pushUndoAndMutate(`新建笔记：${newNote.title}`, 'user', (prev) => ({
      ...prev,
      notes: [newNote, ...prev.notes],
      noteAnchors: newAnchor ? [...prev.noteAnchors, newAnchor] : prev.noteAnchors,
    }));

    setActiveNoteId(noteId);
    setActiveInspectorTab('note');
    setInspectorOpen(true);
    setActiveTab('mindmap');
    showNotice('已创建本地 Markdown 笔记并绑定语义锚点');
  };

  const handleSyncDriftAnchor = (anchorId: string) => {
    pushUndoAndMutate('同步过期文档锚点', 'user', (prev) => {
      const targetAnchor = prev.noteAnchors.find((a) => a.id === anchorId);
      if (!targetAnchor) return prev;
      const latestSym = prev.symbols.find((s) => s.id === targetAnchor.symbolId);
      const proj = prev.projects.find((p) => p.id === prev.activeProjectId);
      if (!latestSym) return prev;

      return {
        ...prev,
        noteAnchors: prev.noteAnchors.map((a) =>
          a.id === anchorId
            ? {
                ...a,
                anchoredBodyHash: latestSym.bodyHash,
                anchoredCommit: proj?.lastIndexedOid || 'HEAD',
                isDrifted: false,
                driftSummary: undefined,
              }
            : a
        ),
      };
    });
    showNotice('文档锚点已与当前代码 body_hash 同步');
  };

  const handleSimulateCodeChange = () => {
    // Pick a currently clean anchored symbol in active project and mutate its body_hash
    const projectSymbolIds = new Set(
      state.symbols
        .filter((s) => s.projectId === state.activeProjectId)
        .map((s) => s.id)
    );
    const cleanAnchor = state.noteAnchors.find(
      (a) => !a.isDrifted && projectSymbolIds.has(a.symbolId)
    );
    if (!cleanAnchor) {
      showNotice('当前仓库所有已锚定符号均已处于过期待核对状态');
      return;
    }

    const sym = state.symbols.find((s) => s.id === cleanAnchor.symbolId);
    if (!sym) return;

    const updatedBody = `${sym.bodyCode}\n// Git commit mutation check ${Date.now()}\nif (!tx.isReady()) return;`;
    const nextHash = computeBodyHash(updatedBody);
    const nextOid = nextHash.slice(0, 7);

    pushUndoAndMutate(`模拟提交变更：${sym.shortName}`, 'user', (prev) => ({
      ...prev,
      projects: prev.projects.map((p) =>
        p.id === prev.activeProjectId ? { ...p, lastIndexedOid: nextOid } : p
      ),
      symbols: prev.symbols.map((s) =>
        s.id === sym.id ? { ...s, bodyCode: updatedBody, bodyHash: nextHash } : s
      ),
      noteAnchors: prev.noteAnchors.map((a) =>
        a.id === cleanAnchor.id
          ? {
              ...a,
              isDrifted: true,
              driftSummary: `新提交 ${nextOid} 修改了函数体逻辑，body_hash 由 #${a.anchoredBodyHash} 变为 #${nextHash}`,
            }
          : a
      ),
    }));

    const targetNode = state.canvasNodes.find((n) => n.targetSymbolId === sym.id);
    if (targetNode) setSelectedNodeId(targetNode.id);
    setInspectorOpen(true);
    setActiveInspectorTab('code');
    showNotice(`检测到 ${sym.shortName} 实质改动，已亮起 Doc-Drift 提醒`);
  };

  const handleUpdateNoteContent = (noteId: string, title: string, content: string) => {
    setState((prev) => ({
      ...prev,
      notes: prev.notes.map((n) =>
        n.id === noteId
          ? {
              ...n,
              title,
              content,
              updatedAt: new Date().toISOString().slice(0, 16).replace('T', ' '),
            }
          : n
      ),
    }));
  };

  const handleUpdateTaskStatus = (taskId: string, status: TaskStatus) => {
    const progressByStatus: Record<TaskStatus, number> = {
      TODO: 10,
      IN_PROGRESS: 60,
      REVIEW: 85,
      DONE: 100,
    };
    setState((prev) => ({
      ...prev,
      tasks: prev.tasks.map((t) =>
        t.id === taskId
          ? { ...t, status, progress: progressByStatus[status] }
          : t
      ),
    }));
  };

  const handleCreateTask = (task: Omit<TaskItem, 'id' | 'sortOrder'>) => {
    setState((prev) => ({
      ...prev,
      tasks: [
        ...prev.tasks,
        {
          ...task,
          id: `task-${Date.now()}`,
          sortOrder: prev.tasks.length + 1,
        },
      ],
    }));
    showNotice(`已新建研发任务：${task.title}`);
  };

  const handleResolveGanttConflict = (successorId: string) => {
    setState((prev) => ({
      ...prev,
      tasks: resolveSuccessorConflict(
        successorId,
        prev.tasks,
        prev.taskDependencies
      ),
    }));
    showNotice('已自动顺延任务排期并消除 FS 依赖冲突');
  };

  const handleAddInboxItem = (payload: {
    itemType: InboxItemType;
    title: string;
    content: string;
    suggestedProjId: string;
    targetSymbolId?: string;
  }) => {
    setState((prev) => ({
      ...prev,
      inboxItems: [
        {
          id: `inbox-${Date.now()}`,
          ...payload,
          isArchived: false,
          createdAt: new Date().toISOString().slice(0, 16).replace('T', ' '),
        },
        ...prev.inboxItems,
      ],
    }));
    showNotice('已暂存至案头排错收集箱');
  };

  const handlePinInboxToCanvas = (inboxId: string) => {
    const item = state.inboxItems.find((i) => i.id === inboxId);
    if (!item) return;

    const anchorNode = state.canvasNodes.find(
      (n) =>
        n.projectId === item.suggestedProjId &&
        n.targetSymbolId === item.targetSymbolId
    );
    const newNodeId = `review-${Date.now()}`;
    const reviewNode: CanvasNode = {
      id: newNodeId,
      projectId: item.suggestedProjId,
      boardName: 'main',
      nodeType: 'review_card',
      title: `复盘：${item.title}`,
      subtitle: '来自案头收集箱',
      targetSymbolId: item.targetSymbolId,
      clusterId: anchorNode?.clusterId ?? 1,
      stickyNote: item.content,
      posX: anchorNode ? anchorNode.posX + 270 : 480,
      posY: anchorNode ? anchorNode.posY - 30 : 240,
      isPinned: true,
      isCollapsed: false,
    };

    pushUndoAndMutate(`案头归档复盘：${item.title}`, 'user', (prev) => ({
      ...prev,
      activeProjectId: item.suggestedProjId,
      canvasNodes: [...prev.canvasNodes, reviewNode],
      canvasLinks: anchorNode
        ? [
            ...prev.canvasLinks,
            {
              id: `clink-rev-${Date.now()}`,
              projectId: item.suggestedProjId,
              boardName: 'main',
              srcNodeId: anchorNode.id,
              dstNodeId: newNodeId,
              label: '排错复盘锚定',
              colorHex: '#D97706',
              isDashed: true,
            },
          ]
        : prev.canvasLinks,
      inboxItems: prev.inboxItems.map((i) =>
        i.id === inboxId ? { ...i, isArchived: true } : i
      ),
    }));

    setSelectedNodeId(newNodeId);
    setActiveTab('mindmap');
    showNotice('已生成排错复盘卡并钉在对应符号旁');
  };

  const handleToggleInboxArchive = (inboxId: string) => {
    setState((prev) => ({
      ...prev,
      inboxItems: prev.inboxItems.map((i) =>
        i.id === inboxId ? { ...i, isArchived: !i.isArchived } : i
      ),
    }));
  };

  const handleChangeMcpPermission = (permission: McpPermission) => {
    setState((prev) => ({ ...prev, mcpPermission: permission }));
  };

  const handleApplyMcpWrite = (
    label: string,
    result: McpToolExecutionResult
  ) => {
    if (!result.mutatedNode) return;
    pushUndoAndMutate(label, 'mcp', (prev) => ({
      ...prev,
      canvasNodes: [...prev.canvasNodes, result.mutatedNode!],
      canvasLinks: result.mutatedLink
        ? [...prev.canvasLinks, result.mutatedLink]
        : prev.canvasLinks,
    }));
    showNotice(`MCP 已写入画布（可随时撤销）`);
  };

  const handleResetWorkspace = () => {
    const fresh = resetWorkspaceState();
    setState(fresh);
    setSelectedNodeId('node-git-drift');
    setActiveNoteId('note-drift-design');
    showNotice('已恢复默认本地示例数据');
  };

  return (
    <div className="h-screen flex flex-col bg-slate-50 dark:bg-slate-950 text-slate-900 dark:text-slate-100 overflow-hidden">
      <TopBar
        activeTab={activeTab}
        onSelectTab={setActiveTab}
        onCreateNote={() => handleCreateNote()}
      />

      {/* Quiet Feedback Banner */}
      {notice && (
        <div
          role="status"
          aria-live="polite"
          className="fixed bottom-4 right-4 z-50 px-4 py-2.5 rounded-lg bg-slate-900 dark:bg-slate-100 text-white dark:text-slate-900 text-xs font-medium shadow-lg"
        >
          {notice}
        </div>
      )}

      {activeTab === 'mindmap' && (
        <div className="flex-1 min-h-0 flex relative overflow-hidden">
          {/* Desktop Sidebar */}
          <div className="hidden lg:flex h-full">
            <MindMapSidebar
              state={state}
              selectedSymbolId={selectedSymbolId}
              activeTopic={activeTopic}
              theme={theme}
              onSelectProject={handleSelectProject}
              onSelectSymbol={handleSelectSymbol}
              onSelectTopic={setActiveTopic}
              onSelectSearchHit={handleSelectSearchHit}
              onChangeMcpPermission={handleChangeMcpPermission}
              onUndo={handleUndo}
              onToggleTheme={() =>
                setTheme((t) => (t === 'dark' ? 'light' : 'dark'))
              }
            />
          </div>

          {/* Mobile Drawer Sidebar */}
          {mobileSidebarOpen && (
            <div className="fixed inset-0 z-40 lg:hidden flex">
              <div className="w-[290px] max-w-[85vw] h-full shadow-xl">
                <MindMapSidebar
                  state={state}
                  selectedSymbolId={selectedSymbolId}
                  activeTopic={activeTopic}
                  theme={theme}
                  onSelectProject={handleSelectProject}
                  onSelectSymbol={handleSelectSymbol}
                  onSelectTopic={setActiveTopic}
                  onSelectSearchHit={handleSelectSearchHit}
                  onChangeMcpPermission={handleChangeMcpPermission}
                  onUndo={handleUndo}
                  onToggleTheme={() =>
                    setTheme((t) => (t === 'dark' ? 'light' : 'dark'))
                  }
                  onCloseMobile={() => setMobileSidebarOpen(false)}
                />
              </div>
              <button
                type="button"
                aria-label="关闭遮罩"
                onClick={() => setMobileSidebarOpen(false)}
                className="flex-1 bg-slate-950/40"
              />
            </div>
          )}

          {/* Center Spatial MindMap Canvas */}
          <MindMapCanvas
            state={state}
            selectedNodeId={activeNode?.id || null}
            activeTopic={activeTopic}
            zoomLevel={zoomLevel}
            heatmapMode={heatmapMode}
            inspectorOpen={inspectorOpen}
            radialMenuOpen={radialMenuOpen}
            onSelectNode={(id) => {
              setSelectedNodeId(id);
              setRadialMenuOpen(false);
            }}
            onChangeZoomLevel={setZoomLevel}
            onToggleHeatmap={() => setHeatmapMode((v) => !v)}
            onToggleInspector={() => setInspectorOpen((v) => !v)}
            onToggleRadialMenu={(open) =>
              setRadialMenuOpen((v) => (typeof open === 'boolean' ? open : !v))
            }
            onMoveNode={handleMoveNode}
            onToggleCollapseNode={handleToggleCollapseNode}
            onAddStickyNote={handleAddStickyNote}
            onCreateCustomLink={handleCreateCustomLink}
            onSimulateCodeChange={handleSimulateCodeChange}
            onCreateNoteForNode={(id) => handleCreateNote(id)}
            onOpenMobileSidebar={() => setMobileSidebarOpen(true)}
          />

          {/* Right Collapsible Inspector Drawer */}
          {inspectorOpen && (
            <div className="hidden lg:flex h-full">
              <InspectorPanel
                state={state}
                selectedSymbolId={selectedSymbolId}
                activeNoteId={activeNoteId}
                activeInspectorTab={activeInspectorTab}
                onChangeInspectorTab={setActiveInspectorTab}
                onSelectSymbolByQname={handleSelectSymbolByQname}
                onSelectSymbolId={handleSelectSymbol}
                onSelectNote={setActiveNoteId}
                onSyncDriftAnchor={handleSyncDriftAnchor}
                onUpdateNoteContent={handleUpdateNoteContent}
                onClose={() => setInspectorOpen(false)}
              />
            </div>
          )}

          {/* Mobile Inspector Sheet */}
          {inspectorOpen && (
            <div className="lg:hidden fixed inset-x-0 bottom-0 top-14 z-30 bg-white dark:bg-slate-900">
              <InspectorPanel
                state={state}
                selectedSymbolId={selectedSymbolId}
                activeNoteId={activeNoteId}
                activeInspectorTab={activeInspectorTab}
                onChangeInspectorTab={setActiveInspectorTab}
                onSelectSymbolByQname={handleSelectSymbolByQname}
                onSelectSymbolId={handleSelectSymbol}
                onSelectNote={setActiveNoteId}
                onSyncDriftAnchor={handleSyncDriftAnchor}
                onUpdateNoteContent={handleUpdateNoteContent}
                onClose={() => setInspectorOpen(false)}
              />
            </div>
          )}
        </div>
      )}

      {activeTab === 'pm' && (
        <ProjectManagementView
          state={state}
          onOpenProjectMindMap={(projectId) => {
            handleSelectProject(projectId);
            setActiveTab('mindmap');
          }}
          onUpdateTaskStatus={handleUpdateTaskStatus}
          onCreateTask={handleCreateTask}
          onResolveGanttConflict={handleResolveGanttConflict}
        />
      )}

      {activeTab === 'inbox' && (
        <InboxView
          state={state}
          onAddInboxItem={handleAddInboxItem}
          onPinToCanvas={handlePinInboxToCanvas}
          onToggleArchive={handleToggleInboxArchive}
        />
      )}

      {activeTab === 'spec' && (
        <ArchitectureSpecView
          state={state}
          onChangeMcpPermission={handleChangeMcpPermission}
          onApplyMcpWrite={handleApplyMcpWrite}
          onUndo={handleUndo}
          onResetWorkspace={handleResetWorkspace}
        />
      )}
    </div>
  );
}

export default App;
