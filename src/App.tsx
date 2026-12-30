import { useCallback, useEffect, useMemo, useState } from 'react';
import { TopBar } from './components/TopBar';
import { MindMapSidebar } from './components/MindMapSidebar';
import { MindMapCanvas, type ActiveDocScope } from './components/MindMapCanvas';
import { InspectorPanel } from './components/InspectorPanel';
import { ProjectManagementView } from './components/ProjectManagementView';
import { InboxView } from './components/InboxView';
import { ArchitectureSpecView } from './components/ArchitectureSpecView';
import { ReleaseChecklistModal } from './components/ReleaseChecklistModal';
import { NewNoteModal } from './components/NewNoteModal';
import {
  buildUndoSnapshot,
  computeBodyHash,
  type McpToolExecutionResult,
  type SearchHit,
} from './core/graphEngine';
import {
  computeAutoLayout,
  evaluateReleaseChecklist,
  resolveDocScope,
} from './core/releaseChecklist';
import {
  evaluateArchitectureRedlines,
  evaluateHazardScars,
  evaluateVerificationShields,
} from './core/knowledgeEngine';
import { resolveSuccessorConflict } from './core/ganttEngine';
import type {
  CanvasLink,
  CanvasNode,
  DocRolePresetId,
  DocumentRole,
  InboxItemType,
  McpPermission,
  Note,
  NoteAnchor,
  PmViewMode,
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
  const [pmPreferredView, setPmPreferredView] = useState<PmViewMode>('gantt');
  const [selectedNodeId, setSelectedNodeId] = useState<string | null>('node-git-drift');
  const [activeTopic, setActiveTopic] = useState<string>('ALL');
  const [zoomLevel, setZoomLevel] = useState<SemanticZoomLevel>('symbol');
  const [heatmapMode, setHeatmapMode] = useState<boolean>(false);
  const [scarMode, setScarMode] = useState<boolean>(false);
  const [redlineMode, setRedlineMode] = useState<boolean>(true);
  const [inspectorOpen, setInspectorOpen] = useState<boolean>(() =>
    typeof window !== 'undefined' ? window.innerWidth >= 1024 : true
  );
  const [activeInspectorTab, setActiveInspectorTab] = useState<'code' | 'note'>('code');
  const [activeNoteId, setActiveNoteId] = useState<string | null>('note-drift-design');
  const [docScope, setDocScope] = useState<ActiveDocScope | null>(null);
  const [collapsedClusterIds, setCollapsedClusterIds] = useState<number[]>([]);
  const [canvasSearchOpen, setCanvasSearchOpen] = useState<boolean>(false);
  const [checklistModalOpen, setChecklistModalOpen] = useState<boolean>(false);
  const [newNoteModalOpen, setNewNoteModalOpen] = useState<boolean>(false);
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

  const handleAutoLayout = useCallback(() => {
    pushUndoAndMutate('画布自动布局', 'user', (prev) => {
      const projNodes = prev.canvasNodes.filter(
        (n) => n.projectId === prev.activeProjectId
      );
      const projSymbols = prev.symbols.filter(
        (s) => s.projectId === prev.activeProjectId
      );
      const projEdges = prev.symbolEdges.filter(
        (e) => e.projectId === prev.activeProjectId
      );
      const coords = computeAutoLayout(projNodes, projSymbols, projEdges);
      return {
        ...prev,
        canvasNodes: prev.canvasNodes.map((n) =>
          coords[n.id] ? { ...n, posX: coords[n.id].posX, posY: coords[n.id].posY } : n
        ),
      };
    });
    setCollapsedClusterIds([]);
    showNotice('已按 DAG 拓扑与集群自动整理画布布局（支持撤销）');
  }, [pushUndoAndMutate, showNotice]);

  // Global keyboard shortcuts: Ctrl+F (canvas search), Ctrl+Shift+L (auto layout), Ctrl+Shift+C (checklist), Space, A, Ctrl+Z
  useEffect(() => {
    const handleKeyDown = (e: KeyboardEvent) => {
      const target = e.target as HTMLElement | null;
      const isEditing =
        target &&
        (target.tagName === 'INPUT' ||
          target.tagName === 'TEXTAREA' ||
          target.tagName === 'SELECT' ||
          target.isContentEditable);

      if ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === 'f' && activeTab === 'mindmap') {
        e.preventDefault();
        setCanvasSearchOpen(true);
        return;
      }

      if ((e.metaKey || e.ctrlKey) && e.shiftKey && e.key.toLowerCase() === 'c') {
        e.preventDefault();
        setChecklistModalOpen(true);
        return;
      }

      if (
        (e.metaKey || e.ctrlKey) &&
        e.shiftKey &&
        e.key.toLowerCase() === 'l' &&
        activeTab === 'mindmap'
      ) {
        e.preventDefault();
        handleAutoLayout();
        return;
      }

      if (e.key === 'Escape') {
        setRadialMenuOpen(false);
        setChecklistModalOpen(false);
        setNewNoteModalOpen(false);
        setCanvasSearchOpen(false);
        return;
      }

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
      }
    };

    window.addEventListener('keydown', handleKeyDown);
    return () => window.removeEventListener('keydown', handleKeyDown);
  }, [activeTab, handleAutoLayout, handleUndo]);

  const activeProject =
    state.projects.find((p) => p.id === state.activeProjectId) || state.projects[0];

  const activeNode =
    state.canvasNodes.find(
      (n) => n.projectId === state.activeProjectId && n.id === selectedNodeId
    ) || state.canvasNodes.find((n) => n.projectId === state.activeProjectId);
  const selectedSymbolId = activeNode?.targetSymbolId || null;
  const selectedSymbol =
    state.symbols.find((s) => s.id === selectedSymbolId) || null;
  const selectedFile = selectedSymbol
    ? state.sourceFiles.find((f) => f.id === selectedSymbol.fileId) || null
    : null;

  const checklistReport = useMemo(
    () => evaluateReleaseChecklist(state, state.activeProjectId),
    [state]
  );
  const checklistIssueCount =
    checklistReport.errorCount + checklistReport.warningCount;

  const redlineEval = useMemo(
    () => evaluateArchitectureRedlines(state, state.activeProjectId),
    [state]
  );
  const verificationShields = useMemo(
    () => evaluateVerificationShields(state, state.activeProjectId),
    [state]
  );
  const hazardScars = useMemo(
    () => evaluateHazardScars(state, state.activeProjectId),
    [state]
  );

  const handleChangeDocRolePreset = (preset: DocRolePresetId) => {
    setState((prev) => ({ ...prev, docRolePreset: preset }));
    showNotice(
      preset === 'personal_doc'
        ? '已切换为「个人工程流 doc/」角色映射预设（零侵入仓库）'
        : '已切换为「开源标准 docs/adr」角色映射预设（零侵入仓库）'
    );
  };

  const handleOverrideNoteRole = (noteId: string, role: DocumentRole | 'auto') => {
    setState((prev) => {
      const nextOverrides = { ...(prev.docRoleOverrides || {}) };
      if (role === 'auto') {
        delete nextOverrides[noteId];
      } else {
        nextOverrides[noteId] = role;
      }
      return { ...prev, docRoleOverrides: nextOverrides };
    });
    showNotice(
      role === 'auto'
        ? '已恢复按 Frontmatter / 项目预设自动识别文档角色'
        : '已本地指定文档角色（未改动 Markdown 原文）'
    );
  };

  const handleSelectProject = (projectId: string) => {
    setState((prev) => ({ ...prev, activeProjectId: projectId }));
    setActiveTopic('ALL');
    setDocScope(null);
    setCollapsedClusterIds([]);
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
      setCollapsedClusterIds((prev) => prev.filter((id) => id !== node.clusterId));
      setSelectedNodeId(node.id);
    }
    setActiveTab('mindmap');
    setInspectorOpen(true);
  };

  const handleSelectSymbolByQname = (qname: string) => {
    const sym = state.symbols.find(
      (s) => s.qualifiedName === qname || s.shortName === qname
    );
    if (sym) {
      handleSelectSymbol(sym.id);
      setActiveInspectorTab('code');
      showNotice(`已定位至 ${sym.shortName}`);
    }
  };

  const handleHighlightDocScope = useCallback(
    (noteId: string) => {
      const note = state.notes.find((n) => n.id === noteId);
      if (!note) return;
      if (note.projectId !== state.activeProjectId) {
        setState((prev) => ({ ...prev, activeProjectId: note.projectId }));
      }
      const resolved = resolveDocScope(note, state);

      // Auto-expand any collapsed clusters that contain scoped nodes
      const scopedClusterIds = new Set(
        state.canvasNodes
          .filter((n) => resolved.nodeIds.includes(n.id))
          .map((n) => n.clusterId)
      );
      if (scopedClusterIds.size > 0) {
        setCollapsedClusterIds((prev) =>
          prev.filter((cid) => !scopedClusterIds.has(cid))
        );
      }

      setDocScope({
        noteId: note.id,
        notePath: note.mdRelPath,
        noteTitle: note.title,
        nodeIds: resolved.nodeIds,
        filePaths: resolved.filePaths,
      });

      if (resolved.nodeIds.length > 0) {
        setSelectedNodeId(resolved.nodeIds[0]);
      }
      setActiveNoteId(note.id);
      setActiveInspectorTab('note');
      setInspectorOpen(true);
      setActiveTab('mindmap');
      showNotice(
        resolved.nodeIds.length > 0
          ? `已圈出《${note.title}》涉及的 ${resolved.nodeIds.length} 个画布节点与关联 Diff`
          : `已打开《${note.title}》（当前文档尚未绑定画布节点）`
      );
    },
    [showNotice, state]
  );

  const handleSelectSearchHit = (hit: SearchHit) => {
    if (hit.entityType === 'symbol') {
      handleSelectSymbol(hit.entityId);
      setActiveInspectorTab('code');
    } else if (hit.entityType === 'note') {
      handleHighlightDocScope(hit.entityId);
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

  const handleToggleCollapseCluster = (clusterId: number) => {
    setCollapsedClusterIds((prev) =>
      prev.includes(clusterId)
        ? prev.filter((id) => id !== clusterId)
        : [...prev, clusterId]
    );
  };

  const handleCollapseAllClusters = () => {
    const projectClusterIds = state.clusters
      .filter((c) => c.projectId === state.activeProjectId)
      .map((c) => c.id);
    setCollapsedClusterIds(projectClusterIds);
    showNotice(`已折叠全部 ${projectClusterIds.length} 个子系统集群`);
  };

  const handleExpandAllClusters = () => {
    setCollapsedClusterIds([]);
    showNotice('已展开全部集群节点');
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

  const handleCreateNoteFromModal = (payload: {
    folder: string;
    fileName: string;
    title: string;
    bindCurrentCode: boolean;
  }) => {
    const relPath = payload.folder
      ? `${payload.folder}/${payload.fileName}`
      : payload.fileName;
    const noteId = `note-${Date.now()}`;
    const shouldBind = payload.bindCurrentCode && selectedSymbol;
    const frontmatter =
      shouldBind && selectedFile
        ? `---\nbind_files:\n  - ${selectedFile.relPath}\n---\n\n`
        : '';
    const body = shouldBind
      ? `${frontmatter}# ${payload.title}\n\n已通过语义锚点绑定至 [${selectedSymbol.shortName}](code://${selectedSymbol.qualifiedName})。\n\n## 核心设计要点\n- `
      : `# ${payload.title}\n\n在此记录模块边界、协议契约或迭代复盘。`;

    const newNote: Note = {
      id: noteId,
      projectId: state.activeProjectId,
      mdRelPath: relPath,
      title: payload.title,
      tags: payload.folder ? [payload.folder] : ['文档'],
      updatedAt: '2026-12-29 18:30',
      content: body,
    };

    const newAnchor: NoteAnchor | null = shouldBind
      ? {
          id: `anchor-${Date.now()}`,
          noteId,
          symbolId: selectedSymbol.id,
          fileId: selectedSymbol.fileId,
          anchoredQname: selectedSymbol.qualifiedName,
          anchoredCommit: activeProject.lastIndexedOid || 'HEAD',
          anchoredBodyHash: selectedSymbol.bodyHash,
          isDrifted: false,
        }
      : null;

    pushUndoAndMutate(`新建知识库文档：${relPath}`, 'user', (prev) => ({
      ...prev,
      notes: [newNote, ...prev.notes],
      noteAnchors: newAnchor ? [...prev.noteAnchors, newAnchor] : prev.noteAnchors,
    }));

    setActiveNoteId(noteId);
    setActiveInspectorTab('note');
    setInspectorOpen(true);
    setActiveTab('mindmap');
    if (shouldBind && activeNode) {
      setDocScope({
        noteId,
        notePath: relPath,
        noteTitle: payload.title,
        nodeIds: [activeNode.id],
        filePaths: selectedFile ? [selectedFile.relPath] : [],
      });
    }
    showNotice(`已创建 ${relPath} 并同步至知识库`);
  };

  const handleExportNoteToVault = (
    relPath: string,
    markdown: string,
    append = false
  ) => {
    const existing = state.notes.find(
      (n) => n.projectId === state.activeProjectId && n.mdRelPath === relPath
    );
    const titleMatch = markdown.match(/^#\s+(.+)$/m);
    const targetId = existing?.id || `note-export-${Date.now()}`;

    pushUndoAndMutate(
      `${append && existing ? '追加' : '导出'}至 ${relPath}`,
      'user',
      (prev) => {
        if (existing) {
          return {
            ...prev,
            notes: prev.notes.map((n) =>
              n.id === existing.id
                ? {
                    ...n,
                    content: append ? `${n.content}\n\n---\n\n${markdown}` : markdown,
                    updatedAt: '2026-12-29 19:00',
                  }
                : n
            ),
          };
        }
        const created: Note = {
          id: targetId,
          projectId: prev.activeProjectId,
          mdRelPath: relPath,
          title: titleMatch ? titleMatch[1].trim() : relPath.replace(/\.md$/, ''),
          tags: relPath.includes('/') ? [relPath.split('/')[0]] : ['交接'],
          content: markdown,
          updatedAt: '2026-12-29 19:00',
        };
        return {
          ...prev,
          notes: [created, ...prev.notes],
        };
      }
    );

    setChecklistModalOpen(false);
    setActiveNoteId(targetId);
    setActiveInspectorTab('note');
    setInspectorOpen(true);
    setActiveTab('mindmap');
    showNotice(`已成功写入知识库：${relPath}`);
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
          a.symbolId === targetAnchor.symbolId && a.isDrifted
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
    showNotice('文档锚点与验证绿盾已同步至当前代码 body_hash');
  };

  const handleSimulateCodeChange = () => {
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
              updatedAt: '2026-12-29 19:05',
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
          createdAt: '2026-12-29 19:00',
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
    if (result.mutatedNode) {
      pushUndoAndMutate(label, 'mcp', (prev) => ({
        ...prev,
        canvasNodes: [...prev.canvasNodes, result.mutatedNode!],
        canvasLinks: result.mutatedLink
          ? [...prev.canvasLinks, result.mutatedLink]
          : prev.canvasLinks,
      }));
      showNotice('MCP 已写入画布（可随时撤销）');
      return;
    }

    if (result.mutatedNote) {
      const targetNote = result.mutatedNote;
      pushUndoAndMutate(label, 'mcp', (prev) => {
        const exists = prev.notes.some(
          (n) =>
            n.projectId === targetNote.projectId &&
            n.mdRelPath === targetNote.mdRelPath
        );
        return {
          ...prev,
          notes: exists
            ? prev.notes.map((n) =>
                n.projectId === targetNote.projectId &&
                n.mdRelPath === targetNote.mdRelPath
                  ? targetNote
                  : n
              )
            : [targetNote, ...prev.notes],
        };
      });
      showNotice(`MCP 已写入知识库文档：${targetNote.mdRelPath}（可撤销）`);
    }
  };

  const handleResetWorkspace = () => {
    const fresh = resetWorkspaceState();
    setState(fresh);
    setSelectedNodeId('node-git-drift');
    setActiveNoteId('note-drift-design');
    setDocScope(null);
    setCollapsedClusterIds([]);
    showNotice('已恢复默认本地示例数据');
  };

  return (
    <div className="h-screen flex flex-col bg-slate-50 dark:bg-slate-950 text-slate-900 dark:text-slate-100 overflow-hidden">
      <TopBar
        activeTab={activeTab}
        onSelectTab={setActiveTab}
        onCreateNote={() => setNewNoteModalOpen(true)}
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
              activeNoteId={activeNoteId}
              activeTopic={activeTopic}
              theme={theme}
              onSelectProject={handleSelectProject}
              onSelectSymbol={handleSelectSymbol}
              onSelectNoteFromTree={handleHighlightDocScope}
              onOpenNewNoteDialog={() => setNewNoteModalOpen(true)}
              onSelectTopic={setActiveTopic}
              onSelectSearchHit={handleSelectSearchHit}
              onChangeDocRolePreset={handleChangeDocRolePreset}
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
                  activeNoteId={activeNoteId}
                  activeTopic={activeTopic}
                  theme={theme}
                  onSelectProject={handleSelectProject}
                  onSelectSymbol={handleSelectSymbol}
                  onSelectNoteFromTree={handleHighlightDocScope}
                  onOpenNewNoteDialog={() => {
                    setMobileSidebarOpen(false);
                    setNewNoteModalOpen(true);
                  }}
                  onSelectTopic={setActiveTopic}
                  onSelectSearchHit={handleSelectSearchHit}
                  onChangeDocRolePreset={handleChangeDocRolePreset}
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
            scarMode={scarMode}
            redlineMode={redlineMode}
            redlineViolations={redlineEval.violations}
            verificationShields={verificationShields}
            hazardScars={hazardScars}
            inspectorOpen={inspectorOpen}
            radialMenuOpen={radialMenuOpen}
            docScope={docScope}
            collapsedClusterIds={collapsedClusterIds}
            canvasSearchOpen={canvasSearchOpen}
            checklistIssueCount={checklistIssueCount}
            onSelectNode={(id) => {
              setSelectedNodeId(id);
              setRadialMenuOpen(false);
            }}
            onChangeZoomLevel={setZoomLevel}
            onToggleHeatmap={() => setHeatmapMode((v) => !v)}
            onToggleScarMode={() => setScarMode((v) => !v)}
            onToggleRedlineMode={() => setRedlineMode((v) => !v)}
            onToggleInspector={() => setInspectorOpen((v) => !v)}
            onToggleRadialMenu={(open) =>
              setRadialMenuOpen((v) => (typeof open === 'boolean' ? open : !v))
            }
            onMoveNode={handleMoveNode}
            onToggleCollapseNode={handleToggleCollapseNode}
            onToggleCollapseCluster={handleToggleCollapseCluster}
            onCollapseAllClusters={handleCollapseAllClusters}
            onExpandAllClusters={handleExpandAllClusters}
            onAutoLayout={handleAutoLayout}
            onToggleCanvasSearch={(open) =>
              setCanvasSearchOpen((v) => (typeof open === 'boolean' ? open : !v))
            }
            onClearDocScope={() => setDocScope(null)}
            onOpenReleaseChecklist={() => setChecklistModalOpen(true)}
            onAddStickyNote={handleAddStickyNote}
            onCreateCustomLink={handleCreateCustomLink}
            onSimulateCodeChange={handleSimulateCodeChange}
            onCreateNoteForNode={(id) => {
              setSelectedNodeId(id);
              setNewNoteModalOpen(true);
            }}
            onOpenMobileSidebar={() => setMobileSidebarOpen(true)}
          />

          {/* Right Collapsible Inspector Drawer (Single Responsive Instance) */}
          {inspectorOpen && (
            <div className="fixed inset-x-0 bottom-0 top-14 z-30 bg-white dark:bg-slate-900 lg:static lg:inset-auto lg:z-auto lg:flex lg:h-full">
              <InspectorPanel
                state={state}
                selectedSymbolId={selectedSymbolId}
                activeNoteId={activeNoteId}
                activeInspectorTab={activeInspectorTab}
                redlineViolations={redlineEval.violations}
                verificationShields={verificationShields}
                hazardScars={hazardScars}
                onChangeInspectorTab={setActiveInspectorTab}
                onSelectSymbolByQname={handleSelectSymbolByQname}
                onSelectSymbolId={handleSelectSymbol}
                onSelectNote={setActiveNoteId}
                onHighlightDocScope={handleHighlightDocScope}
                onSyncDriftAnchor={handleSyncDriftAnchor}
                onUpdateNoteContent={handleUpdateNoteContent}
                onOverrideNoteRole={handleOverrideNoteRole}
                onClose={() => setInspectorOpen(false)}
              />
            </div>
          )}
        </div>
      )}

      {activeTab === 'pm' && (
        <ProjectManagementView
          state={state}
          initialViewMode={pmPreferredView}
          onOpenProjectMindMap={(projectId) => {
            handleSelectProject(projectId);
            setActiveTab('mindmap');
          }}
          onUpdateTaskStatus={handleUpdateTaskStatus}
          onCreateTask={handleCreateTask}
          onResolveGanttConflict={handleResolveGanttConflict}
          onOpenReleaseChecklist={() => setChecklistModalOpen(true)}
          onOpenNote={handleHighlightDocScope}
          onFocusSymbol={handleSelectSymbol}
          onExportWeeklyReport={(relPath, md) =>
            handleExportNoteToVault(relPath, md, false)
          }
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

      {/* Release / Handoff Checklist Modal */}
      {checklistModalOpen && (
        <ReleaseChecklistModal
          report={checklistReport}
          onClose={() => setChecklistModalOpen(false)}
          onRerun={() => showNotice('已完成最新一轮发布前巡检扫描')}
          onExportToNote={handleExportNoteToVault}
          onOpenNote={handleHighlightDocScope}
          onFocusSymbol={handleSelectSymbol}
          onOpenGantt={() => {
            setPmPreferredView('gantt');
            setActiveTab('pm');
          }}
          onOpenInbox={() => setActiveTab('inbox')}
        />
      )}

      {/* New Knowledge Base Note Modal */}
      {newNoteModalOpen && (
        <NewNoteModal
          projectName={activeProject.name}
          selectedSymbol={selectedSymbol}
          selectedFileRelPath={selectedFile?.relPath || null}
          onClose={() => setNewNoteModalOpen(false)}
          onCreate={handleCreateNoteFromModal}
        />
      )}
    </div>
  );
}

export default App;
