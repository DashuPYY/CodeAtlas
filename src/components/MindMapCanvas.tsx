import { useEffect, useMemo, useRef, useState } from 'react';
import {
  AlertTriangle,
  ChevronDown,
  ChevronRight,
  ChevronUp,
  ClipboardCheck,
  Compass,
  Flame,
  FolderArchive,
  FolderOpen,
  GitCommitHorizontal,
  LayoutGrid,
  Link2,
  Maximize2,
  Menu,
  PanelRight,
  Plus,
  Search,
  ShieldAlert,
  ShieldCheck,
  ShieldOff,
  StickyNote,
  X,
  ZoomIn,
  ZoomOut,
} from 'lucide-react';
import { getDriftedAnchorForSymbol } from '../core/graphEngine';
import type {
  HazardScarInfo,
  RedlineViolation,
  VerificationShieldInfo,
} from '../core/knowledgeEngine';
import type {
  CanvasNode,
  SemanticZoomLevel,
  WorkspaceState,
} from '../core/models';

export interface ActiveDocScope {
  noteId: string;
  notePath: string;
  noteTitle: string;
  nodeIds: string[];
  filePaths: string[];
}

interface MindMapCanvasProps {
  state: WorkspaceState;
  selectedNodeId: string | null;
  activeTopic: string;
  zoomLevel: SemanticZoomLevel;
  heatmapMode: boolean;
  scarMode: boolean;
  redlineMode: boolean;
  redlineViolations: RedlineViolation[];
  verificationShields: Record<string, VerificationShieldInfo>;
  hazardScars: Record<string, HazardScarInfo>;
  inspectorOpen: boolean;
  radialMenuOpen: boolean;
  docScope: ActiveDocScope | null;
  collapsedClusterIds: number[];
  canvasSearchOpen: boolean;
  checklistIssueCount: number;
  onSelectNode: (nodeId: string) => void;
  onChangeZoomLevel: (level: SemanticZoomLevel) => void;
  onToggleHeatmap: () => void;
  onToggleScarMode: () => void;
  onToggleRedlineMode: () => void;
  onToggleInspector: () => void;
  onToggleRadialMenu: (open?: boolean) => void;
  onMoveNode: (nodeId: string, posX: number, posY: number) => void;
  onToggleCollapseNode: (nodeId: string) => void;
  onToggleCollapseCluster: (clusterId: number) => void;
  onCollapseAllClusters: () => void;
  onExpandAllClusters: () => void;
  onAutoLayout: () => void;
  onToggleCanvasSearch: (open?: boolean) => void;
  onClearDocScope: () => void;
  onOpenReleaseChecklist: () => void;
  onAddStickyNote: (nearNodeId?: string) => void;
  onCreateCustomLink: (srcNodeId: string, dstNodeId: string, label: string) => void;
  onSimulateCodeChange: () => void;
  onCreateNoteForNode: (nodeId: string) => void;
  onOpenMobileSidebar: () => void;
}

const NODE_WIDTH = 228;
const NODE_HEIGHT = 112;
const GROUP_WIDTH = 248;
const GROUP_HEIGHT = 114;

export function MindMapCanvas({
  state,
  selectedNodeId,
  activeTopic,
  zoomLevel,
  heatmapMode,
  scarMode,
  redlineMode,
  redlineViolations,
  verificationShields,
  hazardScars,
  inspectorOpen,
  radialMenuOpen,
  docScope,
  collapsedClusterIds,
  canvasSearchOpen,
  checklistIssueCount,
  onSelectNode,
  onChangeZoomLevel,
  onToggleHeatmap,
  onToggleScarMode,
  onToggleRedlineMode,
  onToggleInspector,
  onToggleRadialMenu,
  onMoveNode,
  onToggleCollapseNode,
  onToggleCollapseCluster,
  onCollapseAllClusters,
  onExpandAllClusters,
  onAutoLayout,
  onToggleCanvasSearch,
  onClearDocScope,
  onOpenReleaseChecklist,
  onAddStickyNote,
  onCreateCustomLink,
  onSimulateCodeChange,
  onCreateNoteForNode,
  onOpenMobileSidebar,
}: MindMapCanvasProps) {
  const [scale, setScale] = useState(0.68);
  const [pan, setPan] = useState({ x: 14, y: 18 });
  const [connectingFromId, setConnectingFromId] = useState<string | null>(null);
  const [searchQuery, setSearchQuery] = useState('');
  const [searchIndex, setSearchIndex] = useState(0);
  const [draggingNode, setDraggingNode] = useState<{
    id: string;
    startClientX: number;
    startClientY: number;
    origX: number;
    origY: number;
  } | null>(null);
  const [panning, setPanning] = useState<{
    startClientX: number;
    startClientY: number;
    origPanX: number;
    origPanY: number;
  } | null>(null);
  const canvasRef = useRef<HTMLDivElement | null>(null);
  const searchInputRef = useRef<HTMLInputElement | null>(null);

  const projectId = state.activeProjectId;
  const projectClusters = state.clusters.filter((c) => c.projectId === projectId);
  const projectSymbols = state.symbols.filter((s) => s.projectId === projectId);
  const projectFiles = state.sourceFiles.filter((f) => f.projectId === projectId);
  const symbolMap = new Map(projectSymbols.map((s) => [s.id, s]));
  const fileMap = new Map(projectFiles.map((f) => [f.id, f]));
  const clusterMap = new Map(projectClusters.map((c) => [c.id, c]));

  const allProjectNodes = state.canvasNodes.filter((n) => n.projectId === projectId);
  const topicFilteredNodes =
    activeTopic === 'ALL'
      ? allProjectNodes
      : allProjectNodes.filter(
          (n) => n.topicGroup === activeTopic || n.nodeType !== 'symbol'
        );

  const collapsedSet = useMemo(() => new Set(collapsedClusterIds), [collapsedClusterIds]);

  // Build collapsed cluster proxy cards & visible uncollapsed nodes
  const collapsedGroups = useMemo(() => {
    const groups: Array<{
      clusterId: number;
      name: string;
      colorHex: string;
      memberNodes: CanvasNode[];
      posX: number;
      posY: number;
      driftedCount: number;
      godCount: number;
    }> = [];

    for (const cid of collapsedClusterIds) {
      const members = topicFilteredNodes.filter(
        (n) => n.nodeType === 'symbol' && n.clusterId === cid
      );
      if (members.length === 0) continue;
      const avgX = Math.round(
        members.reduce((acc, m) => acc + m.posX, 0) / members.length
      );
      const avgY = Math.round(
        members.reduce((acc, m) => acc + m.posY, 0) / members.length
      );
      let driftedCount = 0;
      let godCount = 0;
      for (const m of members) {
        if (getDriftedAnchorForSymbol(m.targetSymbolId, state.noteAnchors)) {
          driftedCount += 1;
        }
        const sym = m.targetSymbolId ? symbolMap.get(m.targetSymbolId) : undefined;
        if (sym && sym.inDegree + sym.outDegree >= 5) godCount += 1;
      }
      const cluster = clusterMap.get(cid);
      groups.push({
        clusterId: cid,
        name: cluster?.name || `子系统集群 #${cid}`,
        colorHex: cluster?.colorHex || '#2563EB',
        memberNodes: members,
        posX: avgX,
        posY: avgY,
        driftedCount,
        godCount,
      });
    }
    return groups;
  }, [collapsedClusterIds, topicFilteredNodes, state.noteAnchors, symbolMap, clusterMap]);

  const groupByClusterId = new Map(collapsedGroups.map((g) => [g.clusterId, g]));

  const visibleNodes = topicFilteredNodes.filter(
    (n) => !(n.nodeType === 'symbol' && collapsedSet.has(n.clusterId))
  );

  const visibleNodeMap = new Map(visibleNodes.map((n) => [n.id, n]));
  const symbolIdToNode = new Map<string, CanvasNode>();
  for (const n of topicFilteredNodes) {
    if (n.targetSymbolId) symbolIdToNode.set(n.targetSymbolId, n);
  }

  const projectEdges = state.symbolEdges.filter((e) => e.projectId === projectId);
  const projectLinks = state.canvasLinks.filter((l) => l.projectId === projectId);

  // Canvas Ctrl+F search matches (searches ALL topicFilteredNodes including collapsed ones)
  const searchMatches = useMemo(() => {
    const q = searchQuery.trim().toLowerCase();
    if (!q) return [];
    return topicFilteredNodes.filter((n) => {
      const sym = n.targetSymbolId ? symbolMap.get(n.targetSymbolId) : undefined;
      const file = n.targetFileId ? fileMap.get(n.targetFileId) : undefined;
      return (
        n.title.toLowerCase().includes(q) ||
        (n.subtitle && n.subtitle.toLowerCase().includes(q)) ||
        (sym && sym.qualifiedName.toLowerCase().includes(q)) ||
        (file && file.relPath.toLowerCase().includes(q))
      );
    });
  }, [searchQuery, topicFilteredNodes, symbolMap, fileMap]);

  const searchMatchIdSet = useMemo(
    () => new Set(searchMatches.map((m) => m.id)),
    [searchMatches]
  );

  useEffect(() => {
    if (canvasSearchOpen) {
      window.setTimeout(() => searchInputRef.current?.focus(), 20);
    }
  }, [canvasSearchOpen]);

  const focusNodeOnCanvas = (node: CanvasNode) => {
    if (node.nodeType === 'symbol' && collapsedSet.has(node.clusterId)) {
      onToggleCollapseCluster(node.clusterId);
    }
    onSelectNode(node.id);
    const cw = canvasRef.current?.clientWidth || 720;
    const ch = canvasRef.current?.clientHeight || 560;
    const targetScale = Math.max(scale, 0.8);
    setScale(targetScale);
    setPan({
      x: Math.round(cw / 2 - (node.posX + NODE_WIDTH / 2) * targetScale),
      y: Math.round(ch / 2 - (node.posY + NODE_HEIGHT / 2) * targetScale),
    });
  };

  const stepSearch = (delta: number) => {
    if (searchMatches.length === 0) return;
    const nextIdx = (searchIndex + delta + searchMatches.length) % searchMatches.length;
    setSearchIndex(nextIdx);
    focusNodeOnCanvas(searchMatches[nextIdx]);
  };

  // Global mouse move/up handlers for smooth dragging and panning
  useEffect(() => {
    if (!draggingNode && !panning) return;

    const handleMove = (e: MouseEvent) => {
      if (draggingNode) {
        const dx = (e.clientX - draggingNode.startClientX) / scale;
        const dy = (e.clientY - draggingNode.startClientY) / scale;
        onMoveNode(
          draggingNode.id,
          Math.round(draggingNode.origX + dx),
          Math.round(draggingNode.origY + dy)
        );
      } else if (panning) {
        setPan({
          x: Math.round(panning.origPanX + (e.clientX - panning.startClientX)),
          y: Math.round(panning.origPanY + (e.clientY - panning.startClientY)),
        });
      }
    };

    const handleUp = () => {
      setDraggingNode(null);
      setPanning(null);
    };

    window.addEventListener('mousemove', handleMove);
    window.addEventListener('mouseup', handleUp);
    return () => {
      window.removeEventListener('mousemove', handleMove);
      window.removeEventListener('mouseup', handleUp);
    };
  }, [draggingNode, panning, scale, onMoveNode]);

  const handleFitView = () => {
    const containerW = canvasRef.current?.clientWidth || 720;
    const containerH = canvasRef.current?.clientHeight || 640;
    const items =
      zoomLevel === 'architecture'
        ? projectClusters.map((c) => ({ x: c.posX, y: c.posY, w: 260, h: 160 }))
        : [
            ...visibleNodes.map((n) => ({ x: n.posX, y: n.posY, w: NODE_WIDTH, h: 160 })),
            ...collapsedGroups.map((g) => ({ x: g.posX, y: g.posY, w: GROUP_WIDTH, h: GROUP_HEIGHT })),
          ];
    if (items.length === 0) {
      setScale(0.8);
      setPan({ x: 16, y: 24 });
      return;
    }
    const minX = Math.min(...items.map((i) => i.x));
    const maxX = Math.max(...items.map((i) => i.x + i.w));
    const minY = Math.min(...items.map((i) => i.y));
    const maxY = Math.max(...items.map((i) => i.y + i.h));
    const spanW = Math.max(300, maxX - minX + 48);
    const spanH = Math.max(260, maxY - minY + 64);
    const nextScale = Number(
      Math.min(1.05, Math.max(0.48, Math.min(containerW / spanW, containerH / spanH))).toFixed(2)
    );
    setScale(nextScale);
    setPan({
      x: Math.round((containerW - (maxX - minX) * nextScale) / 2 - minX * nextScale),
      y: Math.max(20, Math.round((containerH - (maxY - minY) * nextScale) / 2 - minY * nextScale)),
    });
  };

  const handleZoom = (delta: number) => {
    setScale((prev) => {
      const next = Math.min(1.5, Math.max(0.45, Number((prev + delta).toFixed(2))));
      if (next < 0.58 && zoomLevel !== 'architecture') {
        onChangeZoomLevel('architecture');
      } else if (next >= 0.58 && next < 0.85 && zoomLevel !== 'module') {
        onChangeZoomLevel('module');
      } else if (next >= 0.85 && zoomLevel !== 'symbol') {
        onChangeZoomLevel('symbol');
      }
      return next;
    });
  };

  const handleNodeClick = (node: CanvasNode) => {
    if (connectingFromId && connectingFromId !== node.id) {
      onCreateCustomLink(connectingFromId, node.id, '业务关联流');
      setConnectingFromId(null);
      onSelectNode(node.id);
      return;
    }
    onSelectNode(node.id);
  };

  const selectedNode = visibleNodes.find((n) => n.id === selectedNodeId) || visibleNodes[0];

  // Upstream/downstream impact highlight set for selected symbol
  const impactHighlightSet = useMemo(() => {
    const related = new Set<string>();
    if (!selectedNode?.targetSymbolId) return related;
    related.add(selectedNode.targetSymbolId);
    for (const e of projectEdges) {
      if (e.srcSymbolId === selectedNode.targetSymbolId) related.add(e.dstSymbolId);
      if (e.dstSymbolId === selectedNode.targetSymbolId) related.add(e.srcSymbolId);
    }
    return related;
  }, [selectedNode, projectEdges]);

  const docScopeNodeSet = useMemo(
    () => new Set(docScope?.nodeIds || []),
    [docScope]
  );

  // Compute Doc-Scope dashed bounding rectangle when docScope is active
  const docScopeRect = useMemo(() => {
    if (!docScope || docScope.nodeIds.length === 0 || zoomLevel === 'architecture') return null;
    const scopedNodes = visibleNodes.filter((n) => docScopeNodeSet.has(n.id));
    if (scopedNodes.length === 0) return null;
    const minX = Math.min(...scopedNodes.map((n) => n.posX)) - 22;
    const minY = Math.min(...scopedNodes.map((n) => n.posY)) - 34;
    const maxX = Math.max(...scopedNodes.map((n) => n.posX + NODE_WIDTH)) + 22;
    const maxY = Math.max(...scopedNodes.map((n) => n.posY + NODE_HEIGHT + 44)) + 18;
    return { x: minX, y: minY, w: maxX - minX, h: maxY - minY };
  }, [docScope, docScopeNodeSet, visibleNodes, zoomLevel]);

  // Helper to resolve effective anchor box for a node (or its collapsed cluster proxy)
  const resolveEndpointBox = (node: CanvasNode) => {
    if (node.nodeType === 'symbol' && collapsedSet.has(node.clusterId)) {
      const grp = groupByClusterId.get(node.clusterId);
      if (grp) {
        return {
          key: `group-${grp.clusterId}`,
          x: grp.posX,
          y: grp.posY,
          w: GROUP_WIDTH,
          h: GROUP_HEIGHT,
        };
      }
    }
    return {
      key: node.id,
      x: node.posX,
      y: node.posY,
      w: NODE_WIDTH,
      h: NODE_HEIGHT,
    };
  };

  const redlineByEdgeId = useMemo(
    () => new Map(redlineViolations.map((v) => [v.edgeId, v])),
    [redlineViolations]
  );

  // Build renderable edges for SVG layer (with auto-rerouting across collapsed cluster groups!)
  const renderedEdges: Array<{
    id: string;
    x1: number;
    y1: number;
    x2: number;
    y2: number;
    label: string;
    isDashed: boolean;
    stroke: string;
    isTemporal: boolean;
    isRedline: boolean;
    isHighlighted: boolean;
    isDimmed: boolean;
  }> = [];

  if (zoomLevel === 'architecture') {
    for (let i = 0; i < projectClusters.length - 1; i += 1) {
      const a = projectClusters[i];
      const b = projectClusters[i + 1];
      renderedEdges.push({
        id: `cluster-edge-${a.id}-${b.id}`,
        x1: a.posX + 260,
        y1: a.posY + 72,
        x2: b.posX,
        y2: b.posY + 72,
        label: i === 0 ? 'AST 符号写入与查询' : '视图驱动与 MCP 路由',
        isDashed: false,
        stroke: '#64748B',
        isTemporal: false,
        isRedline: false,
        isHighlighted: false,
        isDimmed: false,
      });
    }
  } else {
    const dedupeCollapsedEdges = new Set<string>();
    for (const edge of projectEdges) {
      if (edge.edgeKind === 'TEMPORAL_COUPLE' && !heatmapMode) continue;
      const srcNode = symbolIdToNode.get(edge.srcSymbolId);
      const dstNode = symbolIdToNode.get(edge.dstSymbolId);
      if (!srcNode || !dstNode) continue;

      const srcBox = resolveEndpointBox(srcNode);
      const dstBox = resolveEndpointBox(dstNode);
      if (srcBox.key === dstBox.key) continue; // Internal edge hidden inside collapsed cluster

      const pairKey = `${srcBox.key}->${dstBox.key}:${edge.edgeKind}`;
      if (srcBox.key.startsWith('group-') || dstBox.key.startsWith('group-')) {
        if (dedupeCollapsedEdges.has(pairKey)) continue;
        dedupeCollapsedEdges.add(pairKey);
      }

      const x1 = srcBox.x > dstBox.x ? srcBox.x : srcBox.x + srcBox.w;
      const y1 = srcBox.y + srcBox.h / 2;
      const x2 = srcBox.x > dstBox.x ? dstBox.x + dstBox.w : dstBox.x;
      const y2 = dstBox.y + dstBox.h / 2;
      const isTemporal = edge.edgeKind === 'TEMPORAL_COUPLE';
      const violation = redlineMode ? redlineByEdgeId.get(edge.id) : undefined;
      const isRedline = Boolean(violation);
      const touchesSelected =
        Boolean(selectedNode?.targetSymbolId) &&
        (edge.srcSymbolId === selectedNode?.targetSymbolId ||
          edge.dstSymbolId === selectedNode?.targetSymbolId);

      renderedEdges.push({
        id: edge.id,
        x1,
        y1,
        x2,
        y2,
        label: violation ? `越界红线 · ${violation.ruleText}` : edge.label,
        isDashed: isRedline || edge.confidence === 'INFERRED' || isTemporal,
        stroke: isRedline
          ? '#DC2626'
          : isTemporal
          ? '#DC2626'
          : edge.edgeKind === 'CONTRACT_BRIDGE'
          ? '#0F766E'
          : edge.confidence === 'EXTRACTED'
          ? '#2563EB'
          : '#64748B',
        isTemporal,
        isRedline,
        isHighlighted: isRedline || touchesSelected,
        isDimmed:
          (scarMode && !isRedline) ||
          Boolean(
            docScope &&
              docScope.nodeIds.length > 0 &&
              !(docScopeNodeSet.has(srcNode.id) && docScopeNodeSet.has(dstNode.id))
          ),
      });
    }

    for (const link of projectLinks) {
      const src = visibleNodeMap.get(link.srcNodeId);
      const dst = visibleNodeMap.get(link.dstNodeId);
      if (!src || !dst) continue;
      renderedEdges.push({
        id: link.id,
        x1: src.posX + NODE_WIDTH / 2,
        y1: src.posY + NODE_HEIGHT / 2,
        x2: dst.posX + NODE_WIDTH / 2,
        y2: dst.posY + NODE_HEIGHT / 2,
        label: link.label,
        isDashed: link.isDashed,
        stroke: link.colorHex || '#64748B',
        isTemporal: false,
        isRedline: false,
        isHighlighted: false,
        isDimmed: scarMode,
      });
    }
  }

  const hasCollapsedClusters = collapsedClusterIds.length > 0;

  return (
    <section
      aria-label="空间代码导图工作区"
      className="flex-1 min-w-0 flex flex-col h-full bg-slate-50 dark:bg-slate-950 relative overflow-hidden"
    >
      {/* Workspace Toolbar — Single-row compact controls at desktop width */}
      <div className="px-2.5 py-2 bg-white dark:bg-slate-900 border-b border-slate-200 dark:border-slate-800 flex flex-wrap items-center justify-between gap-1 z-10">
        <div className="flex flex-wrap items-center gap-1">
          <button
            type="button"
            onClick={onOpenMobileSidebar}
            aria-label="打开项目目录"
            className="lg:hidden p-1.5 rounded-lg border border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-200 cursor-pointer shrink-0"
          >
            <Menu className="w-4 h-4" />
          </button>

          {/* Semantic Zoom Segmented Control */}
          <div
            role="group"
            aria-label="语义缩放层级"
            className="flex items-center gap-0.5 p-0.5 bg-slate-100 dark:bg-slate-800 rounded-lg shrink-0"
          >
            {(
              [
                { id: 'architecture', label: '架构' },
                { id: 'module', label: '模块' },
                { id: 'symbol', label: '符号' },
              ] as Array<{ id: SemanticZoomLevel; label: string }>
            ).map((lvl) => (
              <button
                key={lvl.id}
                type="button"
                onClick={() => {
                  onChangeZoomLevel(lvl.id);
                  if (lvl.id === 'architecture') {
                    setScale(0.68);
                    setPan({ x: 16, y: 36 });
                  } else {
                    setScale(0.68);
                    setPan({ x: 14, y: 18 });
                  }
                }}
                className={`px-2 py-1 text-[11px] font-medium rounded-md transition-colors whitespace-nowrap cursor-pointer ${
                  zoomLevel === lvl.id
                    ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                    : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
                }`}
              >
                {lvl.label}
              </button>
            ))}
          </div>

          {/* Auto Layout */}
          <button
            type="button"
            onClick={onAutoLayout}
            title="按集群分层拓扑自动整理节点位置 (Ctrl+Shift+L)"
            className="px-2 py-1 text-[11px] font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer"
          >
            <LayoutGrid className="w-3.5 h-3.5" />
            布局
          </button>

          {/* Collapse / Expand Clusters */}
          <button
            type="button"
            onClick={hasCollapsedClusters ? onExpandAllClusters : onCollapseAllClusters}
            title={hasCollapsedClusters ? '展开所有已折叠集群' : '按集群折叠画布节点'}
            className={`px-2 py-1 text-[11px] font-medium rounded-lg border transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer ${
              hasCollapsedClusters
                ? 'bg-blue-50 dark:bg-blue-950/60 border-blue-300 dark:border-blue-700 text-blue-700 dark:text-blue-300'
                : 'bg-white dark:bg-slate-900 border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800'
            }`}
          >
            {hasCollapsedClusters ? (
              <>
                <FolderOpen className="w-3.5 h-3.5" />
                展开
              </>
            ) : (
              <>
                <FolderArchive className="w-3.5 h-3.5" />
                折叠
              </>
            )}
          </button>

          {/* Heatmap Mode Toggle */}
          <button
            type="button"
            onClick={onToggleHeatmap}
            aria-pressed={heatmapMode}
            title="切换 90 天 Git 提交热力图"
            className={`px-2 py-1 text-[11px] font-medium rounded-lg border transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer ${
              heatmapMode
                ? 'bg-red-50 dark:bg-red-950/50 border-red-300 dark:border-red-800 text-red-700 dark:text-red-300'
                : 'bg-white dark:bg-slate-900 border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800'
            }`}
          >
            <Flame className="w-3.5 h-3.5" />
            热力
          </button>

          {/* Scar Mode (雷区滤镜) Toggle */}
          <button
            type="button"
            onClick={onToggleScarMode}
            aria-pressed={scarMode}
            aria-label="雷区滤镜"
            title="雷区滤镜（Scar Mode）：淡化常规调用，高亮挂载历史踩坑卡的核心节点"
            className={`px-2 py-1 text-[11px] font-medium rounded-lg border transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer ${
              scarMode
                ? 'bg-amber-50 dark:bg-amber-950/60 border-amber-400 dark:border-amber-700 text-amber-800 dark:text-amber-300'
                : 'bg-white dark:bg-slate-900 border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800'
            }`}
          >
            <ShieldAlert className="w-3.5 h-3.5" />
            雷区
          </button>

          {/* Executable Architecture Redline Toggle */}
          <button
            type="button"
            onClick={onToggleRedlineMode}
            aria-pressed={redlineMode}
            aria-label="架构红线"
            title="可执行架构红线：将 BOUNDARY.md 边界约束与画布依赖边实时碰撞"
            className={`px-2 py-1 text-[11px] font-medium rounded-lg border transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer tabular-nums ${
              redlineMode && redlineViolations.length > 0
                ? 'bg-red-50 dark:bg-red-950/50 border-red-300 dark:border-red-800 text-red-700 dark:text-red-300'
                : redlineMode
                ? 'bg-blue-50 dark:bg-blue-950/50 border-blue-300 dark:border-blue-800 text-blue-700 dark:text-blue-300'
                : 'bg-white dark:bg-slate-900 border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800'
            }`}
          >
            <ShieldOff className="w-3.5 h-3.5" />
            红线
            {redlineViolations.length > 0 && (
              <span className="font-mono">({redlineViolations.length})</span>
            )}
          </button>

          {/* Simulate Git Commit & Doc-Drift Check */}
          <button
            type="button"
            onClick={onSimulateCodeChange}
            title="模拟 Git 提交变更并触发语义漂移检测"
            className="px-2 py-1 text-[11px] font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer"
          >
            <GitCommitHorizontal className="w-3.5 h-3.5" />
            模拟变更
          </button>
        </div>

        <div className="flex items-center gap-1 shrink-0">
          {/* Canvas Ctrl+F Search Trigger */}
          <button
            type="button"
            onClick={() => onToggleCanvasSearch()}
            aria-pressed={canvasSearchOpen}
            title="画布内快捷定位 (Ctrl+F)"
            className={`px-2 py-1 text-[11px] font-medium rounded-lg border transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer ${
              canvasSearchOpen
                ? 'bg-blue-50 dark:bg-blue-950/60 border-blue-300 dark:border-blue-700 text-blue-700 dark:text-blue-300'
                : 'bg-white dark:bg-slate-900 border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800'
            }`}
          >
            <Search className="w-3.5 h-3.5" />
            定位
          </button>

          {/* Pre-release Checklist Button */}
          <button
            type="button"
            onClick={onOpenReleaseChecklist}
            aria-label="发布巡检"
            title="发布 / 交接前自动巡检清单 (Ctrl+Shift+C)"
            className="px-2 py-1 text-[11px] font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-800 dark:text-slate-200 hover:border-blue-400 hover:text-blue-600 dark:hover:text-blue-400 transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer tabular-nums"
          >
            <ClipboardCheck className="w-3.5 h-3.5 text-blue-600 dark:text-blue-400" />
            巡检
            {checklistIssueCount > 0 && (
              <span className="text-amber-600 dark:text-amber-400 font-mono">
                ({checklistIssueCount})
              </span>
            )}
          </button>

          <button
            type="button"
            onClick={() => onToggleRadialMenu()}
            aria-pressed={radialMenuOpen}
            className={`px-2 py-1 text-[11px] font-medium rounded-lg border transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer ${
              radialMenuOpen
                ? 'bg-blue-50 dark:bg-blue-950/60 border-blue-300 dark:border-blue-700 text-blue-700 dark:text-blue-300'
                : 'bg-white dark:bg-slate-900 border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800'
            }`}
          >
            <Compass className="w-3.5 h-3.5" />
            圆盘
          </button>

          <div className="hidden 2xl:flex items-center border border-slate-200 dark:border-slate-700 rounded-lg bg-white dark:bg-slate-900 overflow-hidden shrink-0">
            <button
              type="button"
              onClick={() => handleZoom(-0.1)}
              aria-label="缩小画布"
              className="p-1 text-slate-600 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 cursor-pointer"
            >
              <ZoomOut className="w-3.5 h-3.5" />
            </button>
            <span className="px-1.5 text-[11px] font-mono tabular-nums text-slate-600 dark:text-slate-300">
              {Math.round(scale * 100)}%
            </span>
            <button
              type="button"
              onClick={() => handleZoom(0.1)}
              aria-label="放大画布"
              className="p-1 text-slate-600 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 cursor-pointer"
            >
              <ZoomIn className="w-3.5 h-3.5" />
            </button>
            <button
              type="button"
              onClick={handleFitView}
              aria-label="适应画布视角"
              className="p-1 border-l border-slate-200 dark:border-slate-700 text-slate-600 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 cursor-pointer"
            >
              <Maximize2 className="w-3.5 h-3.5" />
            </button>
          </div>

          <button
            type="button"
            onClick={onToggleInspector}
            aria-pressed={inspectorOpen}
            className="px-2 py-1 text-[11px] font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer"
          >
            <PanelRight className="w-3.5 h-3.5" />
            检查器
          </button>
        </div>
      </div>

      {/* Connecting banner */}
      {connectingFromId && (
        <div className="px-4 py-2 bg-blue-50 dark:bg-blue-950/60 border-b border-blue-200 dark:border-blue-800 flex items-center justify-between text-xs text-blue-800 dark:text-blue-200">
          <span>连线模式已开启：请点击目标节点创建自定义关系连线</span>
          <button
            type="button"
            onClick={() => setConnectingFromId(null)}
            className="font-medium underline cursor-pointer"
          >
            取消连线
          </button>
        </div>
      )}

      {/* Doc-Scope Active Banner */}
      {docScope && (
        <div className="px-4 py-1.5 bg-blue-50/80 dark:bg-blue-950/40 border-b border-blue-200/80 dark:border-blue-900 flex items-center justify-between gap-3 text-xs">
          <div className="flex items-center gap-2 min-w-0 text-blue-900 dark:text-blue-200">
            <span className="font-semibold shrink-0">文档范围圈定</span>
            <span aria-hidden="true">·</span>
            <span className="font-mono truncate">{docScope.notePath}</span>
            <span aria-hidden="true">·</span>
            <span className="font-mono tabular-nums shrink-0">
              {docScope.nodeIds.length} 符号节点 / {docScope.filePaths.length} 文件
            </span>
          </div>
          <button
            type="button"
            onClick={onClearDocScope}
            className="text-blue-700 dark:text-blue-300 hover:underline font-medium shrink-0 cursor-pointer"
          >
            取消圈定
          </button>
        </div>
      )}

      {/* Interactive Spatial Canvas Viewport */}
      <div
        ref={canvasRef}
        data-testid="mindmap-canvas"
        onMouseDown={(e) => {
          if (e.target === e.currentTarget) {
            onToggleRadialMenu(false);
            setPanning({
              startClientX: e.clientX,
              startClientY: e.clientY,
              origPanX: pan.x,
              origPanY: pan.y,
            });
          }
        }}
        className="flex-1 relative overflow-hidden canvas-grid cursor-grab active:cursor-grabbing select-none"
      >
        {/* Floating Ctrl+F Canvas Search Bar */}
        {canvasSearchOpen && (
          <div
            role="search"
            aria-label="画布内快捷定位"
            className="absolute top-3 right-4 z-30 flex items-center gap-1.5 px-3 py-2 rounded-xl bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-700 shadow-lg w-[340px] max-w-[calc(100%-2rem)]"
          >
            <Search className="w-3.5 h-3.5 text-slate-400 shrink-0" />
            <input
              ref={searchInputRef}
              type="text"
              value={searchQuery}
              onChange={(e) => {
                const next = e.target.value;
                setSearchQuery(next);
                setSearchIndex(0);
                if (next.trim()) {
                  const q = next.trim().toLowerCase();
                  const first = topicFilteredNodes.find((n) => {
                    const sym = n.targetSymbolId ? symbolMap.get(n.targetSymbolId) : undefined;
                    return (
                      n.title.toLowerCase().includes(q) ||
                      (n.subtitle && n.subtitle.toLowerCase().includes(q)) ||
                      (sym && sym.qualifiedName.toLowerCase().includes(q))
                    );
                  });
                  if (first) focusNodeOnCanvas(first);
                }
              }}
              onKeyDown={(e) => {
                if (e.key === 'Enter') {
                  e.preventDefault();
                  stepSearch(e.shiftKey ? -1 : 1);
                } else if (e.key === 'Escape') {
                  e.preventDefault();
                  onToggleCanvasSearch(false);
                }
              }}
              placeholder="定位画布符号或文件 (Enter 下一个)..."
              aria-label="画布内搜索关键词"
              className="flex-1 min-w-0 bg-transparent text-xs text-slate-900 dark:text-slate-100 placeholder:text-slate-400 focus:outline-none"
            />
            <span className="text-[11px] font-mono tabular-nums text-slate-500 dark:text-slate-400 shrink-0">
              {searchMatches.length > 0 ? `${searchIndex + 1}/${searchMatches.length}` : '0/0'}
            </span>
            <button
              type="button"
              onClick={() => stepSearch(-1)}
              disabled={searchMatches.length === 0}
              aria-label="上一个匹配节点"
              className="p-1 rounded text-slate-500 hover:text-slate-900 dark:hover:text-slate-100 disabled:opacity-35 cursor-pointer"
            >
              <ChevronUp className="w-3.5 h-3.5" />
            </button>
            <button
              type="button"
              onClick={() => stepSearch(1)}
              disabled={searchMatches.length === 0}
              aria-label="下一个匹配节点"
              className="p-1 rounded text-slate-500 hover:text-slate-900 dark:hover:text-slate-100 disabled:opacity-35 cursor-pointer"
            >
              <ChevronDown className="w-3.5 h-3.5" />
            </button>
            <button
              type="button"
              onClick={() => {
                setSearchQuery('');
                onToggleCanvasSearch(false);
              }}
              aria-label="关闭画布搜索条"
              className="p-1 rounded text-slate-500 hover:text-slate-900 dark:hover:text-slate-100 cursor-pointer"
            >
              <X className="w-3.5 h-3.5" />
            </button>
          </div>
        )}

        <div
          style={{
            transform: `translate(${pan.x}px, ${pan.y}px) scale(${scale})`,
            transformOrigin: '0 0',
          }}
          className="absolute inset-0 transition-transform duration-75"
        >
          {/* Doc-Scope Dashed Bounding Box */}
          {docScopeRect && docScope && (
            <div
              data-testid="doc-scope-box"
              style={{
                left: docScopeRect.x,
                top: docScopeRect.y,
                width: docScopeRect.w,
                height: docScopeRect.h,
              }}
              className="absolute rounded-2xl border-2 border-dashed border-blue-500/75 dark:border-blue-400/75 bg-blue-500/[0.04] dark:bg-blue-400/[0.06] pointer-events-none"
            >
              <div className="px-3 py-1 text-[11px] font-medium text-blue-700 dark:text-blue-300 font-mono">
                文档代码范围 · {docScope.notePath}
              </div>
            </div>
          )}

          {/* Bundled Bezier SVG Edges */}
          <svg
            aria-hidden="true"
            className="absolute top-0 left-0 w-[1600px] h-[1000px] pointer-events-none overflow-visible"
          >
            <defs>
              <marker id="arrow-blue" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
                <path d="M 0 1 L 10 5 L 0 9 z" fill="#2563EB" />
              </marker>
              <marker id="arrow-slate" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
                <path d="M 0 1 L 10 5 L 0 9 z" fill="#64748B" />
              </marker>
              <marker id="arrow-red" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
                <path d="M 0 1 L 10 5 L 0 9 z" fill="#DC2626" />
              </marker>
              <marker id="arrow-teal" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
                <path d="M 0 1 L 10 5 L 0 9 z" fill="#0F766E" />
              </marker>
            </defs>

            {renderedEdges.map((edge) => {
              const dx = Math.abs(edge.x2 - edge.x1) * 0.45;
              const c1x = edge.x1 + (edge.x2 >= edge.x1 ? dx : -dx);
              const c2x = edge.x2 - (edge.x2 >= edge.x1 ? dx : -dx);
              const c1y = edge.isRedline ? Math.max(edge.y1, edge.y2) + 88 : edge.y1;
              const c2y = edge.isRedline ? Math.max(edge.y1, edge.y2) + 88 : edge.y2;
              const d = `M ${edge.x1} ${edge.y1} C ${c1x} ${c1y}, ${c2x} ${c2y}, ${edge.x2} ${edge.y2}`;
              const midX = (edge.x1 + edge.x2) / 2;
              const midY = edge.isRedline
                ? 0.125 * edge.y1 + 0.375 * c1y + 0.375 * c2y + 0.125 * edge.y2 - 8
                : (edge.y1 + edge.y2) / 2 - (edge.isTemporal ? 16 : 6);
              const marker =
                edge.stroke === '#DC2626'
                  ? 'url(#arrow-red)'
                  : edge.stroke === '#0F766E'
                  ? 'url(#arrow-teal)'
                  : edge.stroke === '#2563EB'
                  ? 'url(#arrow-blue)'
                  : 'url(#arrow-slate)';

              return (
                <g
                  key={edge.id}
                  data-testid={edge.isRedline ? `redline-edge-${edge.id}` : undefined}
                  opacity={edge.isDimmed ? 0.2 : 1}
                >
                  <path
                    d={d}
                    fill="none"
                    stroke={edge.stroke}
                    strokeWidth={edge.isRedline ? 2.8 : edge.isHighlighted ? 2.5 : edge.isTemporal ? 2 : 1.75}
                    strokeDasharray={edge.isDashed ? '6 5' : undefined}
                    strokeOpacity={edge.isRedline || edge.isHighlighted ? 0.96 : 0.72}
                    markerEnd={marker}
                  />
                  <text
                    x={midX}
                    y={midY}
                    textAnchor="middle"
                    style={{ paintOrder: 'stroke' }}
                    className={`${
                      edge.isRedline
                        ? 'fill-red-600 dark:fill-red-400 font-semibold'
                        : 'fill-slate-600 dark:fill-slate-300 font-medium'
                    } stroke-slate-50 dark:stroke-slate-950 stroke-[4px] text-[11px] font-sans`}
                  >
                    {edge.label}
                  </text>
                </g>
              );
            })}
          </svg>

          {/* Architecture Tier: Leiden Subsystem Clusters */}
          {zoomLevel === 'architecture' ? (
            projectClusters.map((cluster) => {
              const clusterSymbols = projectSymbols.filter(
                (s) => s.clusterId === cluster.id
              );
              const godCount = clusterSymbols.filter(
                (s) => s.inDegree + s.outDegree >= 5
              ).length;
              const driftedInCluster = state.noteAnchors.filter(
                (a) =>
                  a.isDrifted && clusterSymbols.some((s) => s.id === a.symbolId)
              ).length;

              return (
                <div
                  key={cluster.id}
                  style={{ left: cluster.posX, top: cluster.posY, width: 260 }}
                  className="absolute bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-700 rounded-xl p-4 shadow-xs"
                >
                  <div className="flex items-center justify-between gap-2 mb-1.5">
                    <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                      {cluster.name}
                    </h3>
                    {driftedInCluster > 0 && (
                      <span className="text-xs font-medium text-amber-600 dark:text-amber-400">
                        {driftedInCluster} 过期
                      </span>
                    )}
                  </div>
                  <p className="text-xs text-slate-600 dark:text-slate-400 leading-relaxed mb-3">
                    {cluster.summary}
                  </p>
                  <div className="flex items-center justify-between text-xs text-slate-500 dark:text-slate-400 pt-2.5 border-t border-slate-100 dark:border-slate-800">
                    <span className="font-mono tabular-nums">
                      {clusterSymbols.length} 符号 · {godCount} 枢纽
                    </span>
                    <button
                      type="button"
                      onClick={() => {
                        onChangeZoomLevel('symbol');
                        const firstNode = allProjectNodes.find(
                          (n) => n.clusterId === cluster.id
                        );
                        if (firstNode) onSelectNode(firstNode.id);
                      }}
                      className="text-blue-600 dark:text-blue-400 font-medium hover:underline cursor-pointer"
                    >
                      下钻查看
                    </button>
                  </div>
                </div>
              );
            })
          ) : (
            <>
              {/* Collapsed Cluster Stacked Proxy Cards */}
              {collapsedGroups.map((group) => (
                <div
                  key={`collapsed-cluster-${group.clusterId}`}
                  data-testid={`collapsed-cluster-${group.clusterId}`}
                  style={{ left: group.posX, top: group.posY, width: GROUP_WIDTH }}
                  onDoubleClick={() => onToggleCollapseCluster(group.clusterId)}
                  className="absolute z-10 cursor-pointer"
                >
                  {/* Stacked back card visual */}
                  <div
                    aria-hidden="true"
                    className="absolute inset-0 translate-x-1.5 translate-y-1.5 rounded-xl border border-slate-200 dark:border-slate-700 bg-slate-100 dark:bg-slate-800/80"
                  />
                  <div
                    className={`relative rounded-xl border p-4 bg-white dark:bg-slate-900 shadow-xs space-y-2 ${
                      group.driftedCount > 0
                        ? 'border-amber-400 dark:border-amber-500'
                        : 'border-blue-300 dark:border-blue-700'
                    }`}
                  >
                    <div className="flex items-start justify-between gap-2">
                      <div className="min-w-0">
                        <div className="text-xs font-semibold text-slate-900 dark:text-slate-100 truncate">
                          {group.name}
                        </div>
                        <div className="text-[11px] text-slate-500 dark:text-slate-400 font-mono tabular-nums mt-0.5">
                          已折叠 {group.memberNodes.length} 个节点
                          {group.godCount > 0 ? ` · ${group.godCount} 枢纽` : ''}
                        </div>
                      </div>
                      <button
                        type="button"
                        onClick={() => onToggleCollapseCluster(group.clusterId)}
                        aria-label={`展开集群 ${group.name}`}
                        className="px-2 py-1 text-[11px] font-semibold rounded-md bg-blue-50 dark:bg-blue-950/70 text-blue-700 dark:text-blue-300 hover:bg-blue-100 dark:hover:bg-blue-900 cursor-pointer shrink-0"
                      >
                        + 展开
                      </button>
                    </div>
                    <div className="flex items-center justify-between text-[11px] text-slate-500 dark:text-slate-400 pt-1.5 border-t border-slate-100 dark:border-slate-800">
                      <span className="truncate font-mono">
                        {group.memberNodes.map((m) => m.title.split('::').pop()).join(', ')}
                      </span>
                      {group.driftedCount > 0 && (
                        <span className="text-amber-600 dark:text-amber-400 font-medium shrink-0 ml-2">
                          {group.driftedCount} 过期
                        </span>
                      )}
                    </div>
                  </div>
                </div>
              ))}

              {/* Visible Draggable MindNodeItems */}
              {visibleNodes.map((node) => {
                const symbol = node.targetSymbolId
                  ? symbolMap.get(node.targetSymbolId)
                  : undefined;
                const file = node.targetFileId
                  ? fileMap.get(node.targetFileId)
                  : undefined;
                const driftedAnchor = getDriftedAnchorForSymbol(
                  node.targetSymbolId,
                  state.noteAnchors
                );
                const shield = node.targetSymbolId
                  ? verificationShields[node.targetSymbolId]
                  : undefined;
                const hazard = node.targetSymbolId
                  ? hazardScars[node.targetSymbolId]
                  : undefined;
                const isSelected = selectedNode?.id === node.id;
                const isGodNode = symbol
                  ? symbol.inDegree + symbol.outDegree >= 5
                  : false;
                const highChurn = heatmapMode && file && file.commitChurn >= 28;
                const inDocScope = docScope ? docScopeNodeSet.has(node.id) : false;
                const dimmedByDocScope = Boolean(docScope && docScope.nodeIds.length > 0 && !inDocScope);
                const dimmedByScarMode = scarMode && !hazard;
                const isSearchHit = searchMatchIdSet.has(node.id);
                const isImpactRelated =
                  Boolean(symbol && impactHighlightSet.has(symbol.id)) && !isSelected;

                return (
                  <div
                    key={node.id}
                    data-testid={`canvas-node-${node.id}`}
                    style={{ left: node.posX, top: node.posY, width: NODE_WIDTH }}
                    onMouseDown={(e) => {
                      e.stopPropagation();
                      setDraggingNode({
                        id: node.id,
                        startClientX: e.clientX,
                        startClientY: e.clientY,
                        origX: node.posX,
                        origY: node.posY,
                      });
                    }}
                    className={`absolute rounded-xl border transition-all select-none ${
                      dimmedByDocScope || dimmedByScarMode ? 'opacity-30' : 'opacity-100'
                    } ${
                      scarMode && hazard
                        ? 'border-red-500 dark:border-red-400 ring-2 ring-red-500/25 bg-amber-50/40 dark:bg-red-950/30 shadow-md z-20'
                        : isSearchHit
                        ? 'border-blue-600 dark:border-blue-400 ring-2 ring-blue-500/35 bg-white dark:bg-slate-900 shadow-md z-20'
                        : isSelected
                        ? 'border-blue-600 dark:border-blue-400 ring-2 ring-blue-600/20 bg-white dark:bg-slate-900 shadow-sm z-10'
                        : inDocScope
                        ? 'border-blue-500 dark:border-blue-400 bg-white dark:bg-slate-900 shadow-xs z-10'
                        : highChurn
                        ? 'border-red-400 dark:border-red-600 bg-red-50/40 dark:bg-red-950/30'
                        : driftedAnchor
                        ? 'border-amber-400 dark:border-amber-500 bg-white dark:bg-slate-900'
                        : isImpactRelated
                        ? 'border-teal-400 dark:border-teal-500 bg-white dark:bg-slate-900'
                        : 'border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 hover:border-slate-300 dark:hover:border-slate-600'
                    }`}
                  >
                    <div className="p-3.5 space-y-2">
                      <div className="flex items-start justify-between gap-1.5">
                        <button
                          type="button"
                          onClick={() => handleNodeClick(node)}
                          className="text-left flex-1 min-w-0 cursor-pointer"
                        >
                          <div className="text-xs font-semibold text-slate-900 dark:text-slate-100 truncate font-mono">
                            {node.title}
                          </div>
                          {node.subtitle && (
                            <div className="text-[11px] text-slate-500 dark:text-slate-400 truncate mt-0.5 font-mono">
                              {node.subtitle}
                            </div>
                          )}
                        </button>

                        <div className="flex items-center gap-0.5 shrink-0">
                          {node.nodeType === 'symbol' && (
                            <button
                              type="button"
                              onClick={(e) => {
                                e.stopPropagation();
                                onToggleCollapseCluster(node.clusterId);
                              }}
                              title="折叠所属子系统集群"
                              aria-label={`折叠 ${node.title} 所属集群`}
                              className="p-1 text-slate-400 hover:text-blue-600 dark:hover:text-blue-400 rounded cursor-pointer"
                            >
                              <FolderArchive className="w-3 h-3" />
                            </button>
                          )}
                          {symbol && symbol.members && symbol.members.length > 0 && zoomLevel === 'symbol' && (
                            <button
                              type="button"
                              onClick={(e) => {
                                e.stopPropagation();
                                onToggleCollapseNode(node.id);
                              }}
                              aria-label={
                                node.isCollapsed
                                  ? `展开 ${node.title} 成员`
                                  : `折叠 ${node.title} 成员`
                              }
                              aria-expanded={!node.isCollapsed}
                              className="p-1 text-slate-400 hover:text-slate-700 dark:hover:text-slate-200 rounded cursor-pointer"
                            >
                              {node.isCollapsed ? (
                                <ChevronRight className="w-3.5 h-3.5" />
                              ) : (
                                <ChevronDown className="w-3.5 h-3.5" />
                              )}
                            </button>
                          )}
                        </div>
                      </div>

                      {/* Metadata line — zero-pill typography without dangling middots */}
                      <div className="flex items-center flex-wrap gap-x-2.5 gap-y-0.5 text-[11px] text-slate-500 dark:text-slate-400">
                        {symbol && (
                          <span className="font-mono tabular-nums">
                            #{symbol.bodyHash}
                          </span>
                        )}
                        {isGodNode && (
                          <span className="text-blue-600 dark:text-blue-400 font-medium">
                            枢纽类
                          </span>
                        )}
                        {file && heatmapMode && (
                          <span className="text-red-600 dark:text-red-400 font-mono tabular-nums font-medium">
                            提交 {file.commitChurn}
                          </span>
                        )}
                        {shield &&
                          (shield.status === 'verified' ? (
                            <span
                              data-testid={`shield-verified-${node.id}`}
                              className="inline-flex items-center gap-0.5 text-emerald-600 dark:text-emerald-400 font-medium"
                            >
                              <ShieldCheck className="w-3 h-3" />
                              已验证
                            </span>
                          ) : (
                            <span
                              data-testid={`shield-breached-${node.id}`}
                              className="inline-flex items-center gap-0.5 text-amber-600 dark:text-amber-400 font-semibold"
                            >
                              <ShieldAlert className="w-3 h-3" />
                              验证击穿
                            </span>
                          ))}
                        {driftedAnchor && !shield && (
                          <span className="inline-flex items-center gap-1 text-amber-600 dark:text-amber-400 font-medium">
                            <AlertTriangle className="w-3 h-3" />
                            文档过期
                          </span>
                        )}
                        {hazard && (
                          <span className="text-red-600 dark:text-red-400 font-semibold tabular-nums">
                            雷区 {hazard.count}
                          </span>
                        )}
                      </div>

                      {/* Inline Hazard Pitfall Callout in Scar Mode */}
                      {scarMode && hazard && (
                        <div
                          data-testid={`scar-warning-${node.id}`}
                          className="pt-1.5 border-t border-red-200/80 dark:border-red-900/60 text-[11px] text-red-700 dark:text-red-300 leading-snug line-clamp-1"
                        >
                          {hazard.notes[0]?.summary}
                        </div>
                      )}

                      {/* Review card or sticky note text */}
                      {node.stickyNote && (
                        <p className="text-xs text-slate-600 dark:text-slate-300 leading-relaxed pt-1.5 border-t border-slate-100 dark:border-slate-800 line-clamp-3">
                          {node.stickyNote}
                        </p>
                      )}

                      {/* Symbol members when expanded in Symbol tier */}
                      {zoomLevel === 'symbol' &&
                        symbol?.members &&
                        symbol.members.length > 0 &&
                        !node.isCollapsed && (
                          <ul className="pt-2 border-t border-slate-100 dark:border-slate-800 space-y-1">
                            {symbol.members.map((m) => (
                              <li
                                key={m}
                                className="text-[11px] font-mono text-slate-600 dark:text-slate-400 truncate"
                              >
                                {m}
                              </li>
                            ))}
                          </ul>
                        )}
                    </div>
                  </div>
                );
              })}
            </>
          )}

          {/* Frameless Polar Radial Menu anchored near selected node */}
          {radialMenuOpen && selectedNode && zoomLevel !== 'architecture' && (
            <div
              role="menu"
              aria-label="极坐标圆盘菜单"
              style={{
                left: selectedNode.posX + NODE_WIDTH / 2,
                top: selectedNode.posY + NODE_HEIGHT / 2,
              }}
              className="absolute z-30 -translate-x-1/2 -translate-y-1/2 pointer-events-none"
            >
              <div className="relative w-56 h-56 flex items-center justify-center">
                <div className="w-16 h-16 rounded-full bg-slate-900/90 dark:bg-blue-600/90 text-white text-[11px] font-medium flex items-center justify-center shadow-lg pointer-events-auto">
                  星盘菜单
                </div>

                <button
                  type="button"
                  role="menuitem"
                  onClick={() => {
                    onAddStickyNote(selectedNode.id);
                    onToggleRadialMenu(false);
                  }}
                  className="pointer-events-auto absolute top-0 left-1/2 -translate-x-1/2 px-3 py-1.5 rounded-full bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-700 shadow-md text-xs font-medium text-slate-800 dark:text-slate-100 hover:border-blue-500 flex items-center gap-1 whitespace-nowrap cursor-pointer"
                >
                  <StickyNote className="w-3.5 h-3.5 text-blue-600 dark:text-blue-400" />
                  新增批注卡
                </button>

                <button
                  type="button"
                  role="menuitem"
                  onClick={() => {
                    setConnectingFromId(selectedNode.id);
                    onToggleRadialMenu(false);
                  }}
                  className="pointer-events-auto absolute right-0 top-1/2 -translate-y-1/2 translate-x-6 px-3 py-1.5 rounded-full bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-700 shadow-md text-xs font-medium text-slate-800 dark:text-slate-100 hover:border-blue-500 flex items-center gap-1 whitespace-nowrap cursor-pointer"
                >
                  <Link2 className="w-3.5 h-3.5 text-blue-600 dark:text-blue-400" />
                  关联连线
                </button>

                <button
                  type="button"
                  role="menuitem"
                  onClick={() => {
                    onCreateNoteForNode(selectedNode.id);
                    onToggleRadialMenu(false);
                  }}
                  className="pointer-events-auto absolute bottom-0 left-1/2 -translate-x-1/2 px-3 py-1.5 rounded-full bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-700 shadow-md text-xs font-medium text-slate-800 dark:text-slate-100 hover:border-blue-500 flex items-center gap-1 whitespace-nowrap cursor-pointer"
                >
                  <Plus className="w-3.5 h-3.5 text-blue-600 dark:text-blue-400" />
                  锚定新笔记
                </button>

                <button
                  type="button"
                  role="menuitem"
                  onClick={() => {
                    onToggleInspector();
                    onToggleRadialMenu(false);
                  }}
                  className="pointer-events-auto absolute left-0 top-1/2 -translate-y-1/2 -translate-x-6 px-3 py-1.5 rounded-full bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-700 shadow-md text-xs font-medium text-slate-800 dark:text-slate-100 hover:border-blue-500 flex items-center gap-1 whitespace-nowrap cursor-pointer"
                >
                  <PanelRight className="w-3.5 h-3.5 text-blue-600 dark:text-blue-400" />
                  切换检查器
                </button>
              </div>
            </div>
          )}
        </div>

        {/* Quiet legend in bottom-left */}
        <div className="absolute bottom-3 left-4 pointer-events-none flex items-center gap-3 text-[11px] text-slate-500 dark:text-slate-400 bg-white/90 dark:bg-slate-900/90 border border-slate-200/80 dark:border-slate-800 rounded-lg px-3 py-1.5">
          <span>实线：静态硬调用</span>
          <span aria-hidden="true">·</span>
          <span>虚线：业务/AI 推导</span>
          {redlineMode && redlineViolations.length > 0 && (
            <>
              <span aria-hidden="true">·</span>
              <span className="text-red-600 dark:text-red-400 font-medium">红虚线：架构红线越界</span>
            </>
          )}
          {scarMode && (
            <>
              <span aria-hidden="true">·</span>
              <span className="text-amber-700 dark:text-amber-400 font-medium">雷区滤镜已开启</span>
            </>
          )}
          {heatmapMode && (
            <>
              <span aria-hidden="true">·</span>
              <span className="text-red-600 dark:text-red-400">红虚线：时间耦合</span>
            </>
          )}
        </div>
      </div>
    </section>
  );
}
