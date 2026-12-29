import { useEffect, useRef, useState } from 'react';
import {
  AlertTriangle,
  ChevronDown,
  ChevronRight,
  Compass,
  Flame,
  GitCommitHorizontal,
  Link2,
  Maximize2,
  Menu,
  PanelRight,
  Plus,
  StickyNote,
  ZoomIn,
  ZoomOut,
} from 'lucide-react';
import { getDriftedAnchorForSymbol } from '../core/graphEngine';
import type {
  CanvasNode,
  SemanticZoomLevel,
  WorkspaceState,
} from '../core/models';

interface MindMapCanvasProps {
  state: WorkspaceState;
  selectedNodeId: string | null;
  activeTopic: string;
  zoomLevel: SemanticZoomLevel;
  heatmapMode: boolean;
  inspectorOpen: boolean;
  radialMenuOpen: boolean;
  onSelectNode: (nodeId: string) => void;
  onChangeZoomLevel: (level: SemanticZoomLevel) => void;
  onToggleHeatmap: () => void;
  onToggleInspector: () => void;
  onToggleRadialMenu: (open?: boolean) => void;
  onMoveNode: (nodeId: string, posX: number, posY: number) => void;
  onToggleCollapseNode: (nodeId: string) => void;
  onAddStickyNote: (nearNodeId?: string) => void;
  onCreateCustomLink: (srcNodeId: string, dstNodeId: string, label: string) => void;
  onSimulateCodeChange: () => void;
  onCreateNoteForNode: (nodeId: string) => void;
  onOpenMobileSidebar: () => void;
}

const NODE_WIDTH = 228;
const NODE_HEIGHT = 112;

export function MindMapCanvas({
  state,
  selectedNodeId,
  activeTopic,
  zoomLevel,
  heatmapMode,
  inspectorOpen,
  radialMenuOpen,
  onSelectNode,
  onChangeZoomLevel,
  onToggleHeatmap,
  onToggleInspector,
  onToggleRadialMenu,
  onMoveNode,
  onToggleCollapseNode,
  onAddStickyNote,
  onCreateCustomLink,
  onSimulateCodeChange,
  onCreateNoteForNode,
  onOpenMobileSidebar,
}: MindMapCanvasProps) {
  const [scale, setScale] = useState(0.76);
  const [pan, setPan] = useState({ x: 16, y: 24 });
  const [connectingFromId, setConnectingFromId] = useState<string | null>(null);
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

  const projectId = state.activeProjectId;
  const projectClusters = state.clusters.filter((c) => c.projectId === projectId);
  const projectSymbols = state.symbols.filter((s) => s.projectId === projectId);
  const projectFiles = state.sourceFiles.filter((f) => f.projectId === projectId);
  const symbolMap = new Map(projectSymbols.map((s) => [s.id, s]));
  const fileMap = new Map(projectFiles.map((f) => [f.id, f]));

  const allProjectNodes = state.canvasNodes.filter((n) => n.projectId === projectId);
  const visibleNodes =
    activeTopic === 'ALL'
      ? allProjectNodes
      : allProjectNodes.filter(
          (n) => n.topicGroup === activeTopic || n.nodeType !== 'symbol'
        );

  const visibleNodeMap = new Map(visibleNodes.map((n) => [n.id, n]));
  const symbolIdToNode = new Map<string, CanvasNode>();
  for (const n of visibleNodes) {
    if (n.targetSymbolId) symbolIdToNode.set(n.targetSymbolId, n);
  }

  const projectEdges = state.symbolEdges.filter((e) => e.projectId === projectId);
  const projectLinks = state.canvasLinks.filter((l) => l.projectId === projectId);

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
        ? projectClusters.map((c) => ({ x: c.posX, y: c.posY, w: 250, h: 160 }))
        : visibleNodes.map((n) => ({ x: n.posX, y: n.posY, w: NODE_WIDTH, h: 170 }));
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
      y: Math.max(16, Math.round((containerH - (maxY - minY) * nextScale) / 2 - minY * nextScale)),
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

  // Build renderable edges for SVG layer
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
      });
    }
  } else {
    for (const edge of projectEdges) {
      if (edge.edgeKind === 'TEMPORAL_COUPLE' && !heatmapMode) continue;
      const srcNode = symbolIdToNode.get(edge.srcSymbolId);
      const dstNode = symbolIdToNode.get(edge.dstSymbolId);
      if (!srcNode || !dstNode) continue;
      const x1 = srcNode.posX + NODE_WIDTH;
      const y1 = srcNode.posY + NODE_HEIGHT / 2;
      const x2 = dstNode.posX;
      const y2 = dstNode.posY + NODE_HEIGHT / 2;
      const isTemporal = edge.edgeKind === 'TEMPORAL_COUPLE';
      renderedEdges.push({
        id: edge.id,
        x1: srcNode.posX > dstNode.posX ? srcNode.posX : x1,
        y1,
        x2: srcNode.posX > dstNode.posX ? dstNode.posX + NODE_WIDTH : x2,
        y2,
        label: edge.label,
        isDashed: edge.confidence === 'INFERRED' || isTemporal,
        stroke: isTemporal
          ? '#DC2626'
          : edge.edgeKind === 'CONTRACT_BRIDGE'
          ? '#0F766E'
          : edge.confidence === 'EXTRACTED'
          ? '#2563EB'
          : '#64748B',
        isTemporal,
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
      });
    }
  }

  return (
    <section
      aria-label="空间代码导图工作区"
      className="flex-1 min-w-0 flex flex-col h-full bg-slate-50 dark:bg-slate-950 relative overflow-hidden"
    >
      {/* Workspace Toolbar — Single crisp row on desktop */}
      <div className="px-3 py-2 bg-white dark:bg-slate-900 border-b border-slate-200 dark:border-slate-800 flex items-center justify-between gap-2 z-10 overflow-x-auto">
        <div className="flex items-center gap-1.5 shrink-0">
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
                { id: 'architecture', label: '架构层' },
                { id: 'module', label: '模块层' },
                { id: 'symbol', label: '符号层' },
              ] as Array<{ id: SemanticZoomLevel; label: string }>
            ).map((lvl) => (
              <button
                key={lvl.id}
                type="button"
                onClick={() => {
                  onChangeZoomLevel(lvl.id);
                  if (lvl.id === 'architecture') {
                    setScale(0.7);
                    setPan({ x: 16, y: 40 });
                  }
                  if (lvl.id === 'module') {
                    setScale(0.76);
                    setPan({ x: 16, y: 24 });
                  }
                  if (lvl.id === 'symbol') {
                    setScale(0.76);
                    setPan({ x: 16, y: 24 });
                  }
                }}
                className={`px-2 py-1 text-xs font-medium rounded-md transition-colors whitespace-nowrap cursor-pointer ${
                  zoomLevel === lvl.id
                    ? 'bg-white dark:bg-slate-900 text-slate-900 dark:text-slate-100 shadow-xs'
                    : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-100'
                }`}
              >
                {lvl.label}
              </button>
            ))}
          </div>

          {/* Heatmap Mode Toggle */}
          <button
            type="button"
            onClick={onToggleHeatmap}
            aria-pressed={heatmapMode}
            className={`px-2.5 py-1.5 text-xs font-medium rounded-lg border transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer ${
              heatmapMode
                ? 'bg-red-50 dark:bg-red-950/50 border-red-300 dark:border-red-800 text-red-700 dark:text-red-300'
                : 'bg-white dark:bg-slate-900 border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800'
            }`}
          >
            <Flame className="w-3.5 h-3.5" />
            热力图
          </button>

          {/* Simulate Git Commit & Doc-Drift Check */}
          <button
            type="button"
            onClick={onSimulateCodeChange}
            className="px-2.5 py-1.5 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer"
          >
            <GitCommitHorizontal className="w-3.5 h-3.5" />
            模拟变更
          </button>
        </div>

        <div className="flex items-center gap-1.5 shrink-0">
          <button
            type="button"
            onClick={() => onToggleRadialMenu()}
            aria-pressed={radialMenuOpen}
            className={`px-2.5 py-1.5 text-xs font-medium rounded-lg border transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer ${
              radialMenuOpen
                ? 'bg-blue-50 dark:bg-blue-950/60 border-blue-300 dark:border-blue-700 text-blue-700 dark:text-blue-300'
                : 'bg-white dark:bg-slate-900 border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800'
            }`}
          >
            <Compass className="w-3.5 h-3.5" />
            圆盘 (A)
          </button>

          <div className="hidden xl:flex items-center border border-slate-200 dark:border-slate-700 rounded-lg bg-white dark:bg-slate-900 overflow-hidden shrink-0">
            <button
              type="button"
              onClick={() => handleZoom(-0.1)}
              aria-label="缩小画布"
              className="p-1.5 text-slate-600 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 cursor-pointer"
            >
              <ZoomOut className="w-3.5 h-3.5" />
            </button>
            <span className="px-1.5 text-xs font-mono tabular-nums text-slate-600 dark:text-slate-300">
              {Math.round(scale * 100)}%
            </span>
            <button
              type="button"
              onClick={() => handleZoom(0.1)}
              aria-label="放大画布"
              className="p-1.5 text-slate-600 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 cursor-pointer"
            >
              <ZoomIn className="w-3.5 h-3.5" />
            </button>
            <button
              type="button"
              onClick={handleFitView}
              aria-label="适应画布视角"
              className="p-1.5 border-l border-slate-200 dark:border-slate-700 text-slate-600 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 cursor-pointer"
            >
              <Maximize2 className="w-3.5 h-3.5" />
            </button>
          </div>

          <button
            type="button"
            onClick={onToggleInspector}
            aria-pressed={inspectorOpen}
            className="px-2.5 py-1.5 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-300 hover:bg-slate-50 dark:hover:bg-slate-800 transition-colors flex items-center gap-1 whitespace-nowrap shrink-0 cursor-pointer"
          >
            <PanelRight className="w-3.5 h-3.5" />
            预览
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
        <div
          style={{
            transform: `translate(${pan.x}px, ${pan.y}px) scale(${scale})`,
            transformOrigin: '0 0',
          }}
          className="absolute inset-0 transition-transform duration-75"
        >
          {/* Bundled Bezier SVG Edges */}
          <svg
            aria-hidden="true"
            className="absolute top-0 left-0 w-[1600px] h-[1000px] pointer-events-none overflow-visible"
          >
            <defs>
              <marker
                id="arrow-blue"
                viewBox="0 0 10 10"
                refX="9"
                refY="5"
                markerWidth="6"
                markerHeight="6"
                orient="auto-start-reverse"
              >
                <path d="M 0 1 L 10 5 L 0 9 z" fill="#2563EB" />
              </marker>
              <marker
                id="arrow-slate"
                viewBox="0 0 10 10"
                refX="9"
                refY="5"
                markerWidth="6"
                markerHeight="6"
                orient="auto-start-reverse"
              >
                <path d="M 0 1 L 10 5 L 0 9 z" fill="#64748B" />
              </marker>
              <marker
                id="arrow-red"
                viewBox="0 0 10 10"
                refX="9"
                refY="5"
                markerWidth="6"
                markerHeight="6"
                orient="auto-start-reverse"
              >
                <path d="M 0 1 L 10 5 L 0 9 z" fill="#DC2626" />
              </marker>
              <marker
                id="arrow-teal"
                viewBox="0 0 10 10"
                refX="9"
                refY="5"
                markerWidth="6"
                markerHeight="6"
                orient="auto-start-reverse"
              >
                <path d="M 0 1 L 10 5 L 0 9 z" fill="#0F766E" />
              </marker>
            </defs>

            {renderedEdges.map((edge) => {
              const dx = Math.abs(edge.x2 - edge.x1) * 0.45;
              const c1x = edge.x1 + (edge.x2 >= edge.x1 ? dx : -dx);
              const c2x = edge.x2 - (edge.x2 >= edge.x1 ? dx : -dx);
              const d = `M ${edge.x1} ${edge.y1} C ${c1x} ${edge.y1}, ${c2x} ${edge.y2}, ${edge.x2} ${edge.y2}`;
              const midX = (edge.x1 + edge.x2) / 2;
              const midY = (edge.y1 + edge.y2) / 2 - (edge.isTemporal ? 16 : 6);
              const marker =
                edge.stroke === '#DC2626'
                  ? 'url(#arrow-red)'
                  : edge.stroke === '#0F766E'
                  ? 'url(#arrow-teal)'
                  : edge.stroke === '#2563EB'
                  ? 'url(#arrow-blue)'
                  : 'url(#arrow-slate)';

              return (
                <g key={edge.id}>
                  <path
                    d={d}
                    fill="none"
                    stroke={edge.stroke}
                    strokeWidth={edge.isTemporal ? 2 : 1.75}
                    strokeDasharray={edge.isDashed ? '6 5' : undefined}
                    strokeOpacity={0.78}
                    markerEnd={marker}
                  />
                  <text
                    x={midX}
                    y={midY}
                    textAnchor="middle"
                    style={{ paintOrder: 'stroke' }}
                    className="fill-slate-600 dark:fill-slate-300 stroke-slate-50 dark:stroke-slate-950 stroke-[4px] text-[11px] font-medium font-sans"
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
            /* Module & Symbol Tier: Interactive Draggable MindNodeItems */
            visibleNodes.map((node) => {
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
              const isSelected = selectedNode?.id === node.id;
              const isGodNode = symbol
                ? symbol.inDegree + symbol.outDegree >= 5
                : false;
              const highChurn = heatmapMode && file && file.commitChurn >= 28;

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
                  className={`absolute rounded-xl border transition-shadow select-none ${
                    isSelected
                      ? 'border-blue-600 dark:border-blue-400 ring-2 ring-blue-600/20 bg-white dark:bg-slate-900 shadow-sm z-10'
                      : highChurn
                      ? 'border-red-400 dark:border-red-600 bg-red-50/40 dark:bg-red-950/30'
                      : driftedAnchor
                      ? 'border-amber-400 dark:border-amber-500 bg-white dark:bg-slate-900'
                      : 'border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 hover:border-slate-300 dark:hover:border-slate-600'
                  }`}
                >
                  <div className="p-3.5 space-y-2">
                    <div className="flex items-start justify-between gap-2">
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
                          className="p-1 text-slate-400 hover:text-slate-700 dark:hover:text-slate-200 rounded cursor-pointer shrink-0"
                        >
                          {node.isCollapsed ? (
                            <ChevronRight className="w-3.5 h-3.5" />
                          ) : (
                            <ChevronDown className="w-3.5 h-3.5" />
                          )}
                        </button>
                      )}
                    </div>

                    {/* Metadata line — zero-pill typography */}
                    <div className="flex items-center flex-wrap gap-x-2 gap-y-1 text-[11px] text-slate-500 dark:text-slate-400">
                      {symbol && (
                        <span className="font-mono tabular-nums">
                          #{symbol.bodyHash}
                        </span>
                      )}
                      {isGodNode && (
                        <>
                          <span aria-hidden="true">·</span>
                          <span className="text-blue-600 dark:text-blue-400 font-medium">
                            枢纽类
                          </span>
                        </>
                      )}
                      {file && heatmapMode && (
                        <>
                          <span aria-hidden="true">·</span>
                          <span className="text-red-600 dark:text-red-400 font-mono tabular-nums font-medium">
                            90天提交 {file.commitChurn}
                          </span>
                        </>
                      )}
                      {driftedAnchor && (
                        <>
                          <span aria-hidden="true">·</span>
                          <span className="inline-flex items-center gap-1 text-amber-600 dark:text-amber-400 font-medium">
                            <AlertTriangle className="w-3 h-3" />
                            文档过期
                          </span>
                        </>
                      )}
                    </div>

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
            })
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

                {/* Top: Add Sticky */}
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

                {/* Right: Connect Link */}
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

                {/* Bottom: Create Anchored Note */}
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

                {/* Left: Toggle Inspector */}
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
                  切换预览
                </button>
              </div>
            </div>
          )}
        </div>

        {/* Quiet legend in bottom-left */}
        <div className="absolute bottom-3 left-4 pointer-events-none flex items-center gap-4 text-[11px] text-slate-500 dark:text-slate-400 bg-white/90 dark:bg-slate-900/90 border border-slate-200/80 dark:border-slate-800 rounded-lg px-3 py-1.5">
          <span>实线：静态硬调用</span>
          <span aria-hidden="true">·</span>
          <span>虚线：业务/AI 推导</span>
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
