export type WorkspaceTab = 'mindmap' | 'pm' | 'inbox' | 'spec';
export type PmViewMode = 'cards' | 'list' | 'kanban' | 'gantt' | 'timeline';
export type SemanticZoomLevel = 'architecture' | 'module' | 'symbol';
export type McpPermission = 'off' | 'readonly' | 'readwrite';

export type SymbolKind = 'namespace' | 'class' | 'struct' | 'function' | 'method' | 'interface';
export type EdgeKind = 'CALLS' | 'INHERITS' | 'IMPLEMENTS' | 'TEMPORAL_COUPLE' | 'CONTRACT_BRIDGE' | 'DEPENDS_ON';
export type EdgeConfidence = 'EXTRACTED' | 'INFERRED';
export type CanvasNodeType = 'symbol' | 'cluster' | 'review_card' | 'sticky' | 'topic';
export type TaskStatus = 'TODO' | 'IN_PROGRESS' | 'REVIEW' | 'DONE';
export type InboxItemType = 'crash' | 'asan' | 'note' | 'protocol';

export interface Project {
  id: string;
  name: string;
  repoRootPath: string;
  vaultSubdir: string;
  stage: string;
  progress: number;
  colorHex: string;
  lastIndexedOid: string;
  languageStack: string;
  updatedAt: string;
}

export interface SourceFile {
  id: string;
  projectId: string;
  relPath: string;
  language: 'cpp' | 'cmake' | 'ts';
  fileSize: number;
  commitChurn: number;
  lastModified: string;
  sourceCode: string;
}

export interface SubsystemCluster {
  id: number;
  projectId: string;
  name: string;
  summary: string;
  colorHex: string;
  posX: number;
  posY: number;
}

export interface SymbolItem {
  id: string;
  projectId: string;
  fileId: string;
  qualifiedName: string;
  shortName: string;
  kind: SymbolKind;
  signature: string;
  startLine: number;
  endLine: number;
  bodyCode: string;
  bodyHash: string;
  clusterId: number;
  inDegree: number;
  outDegree: number;
  members?: string[];
}

export interface SymbolEdge {
  id: string;
  projectId: string;
  srcSymbolId: string;
  dstSymbolId: string;
  edgeKind: EdgeKind;
  confidence: EdgeConfidence;
  label: string;
  weight: number;
}

export interface CanvasNode {
  id: string;
  projectId: string;
  boardName: string;
  nodeType: CanvasNodeType;
  title: string;
  subtitle?: string;
  targetFileId?: string;
  targetSymbolId?: string;
  noteId?: string;
  clusterId: number;
  stickyNote?: string;
  colorHex?: string;
  posX: number;
  posY: number;
  isPinned: boolean;
  isCollapsed: boolean;
  topicGroup?: string;
}

export interface CanvasLink {
  id: string;
  projectId: string;
  boardName: string;
  srcNodeId: string;
  dstNodeId: string;
  label: string;
  colorHex: string;
  isDashed: boolean;
}

export interface Note {
  id: string;
  projectId: string;
  mdRelPath: string;
  title: string;
  tags: string[];
  content: string;
  updatedAt: string;
}

export interface NoteAnchor {
  id: string;
  noteId: string;
  symbolId: string;
  fileId: string;
  anchoredQname: string;
  anchoredCommit: string;
  anchoredBodyHash: string;
  isDrifted: boolean;
  driftSummary?: string;
  previousSnippet?: string;
  currentSnippet?: string;
}

export interface TaskItem {
  id: string;
  projectId: string;
  title: string;
  status: TaskStatus;
  progress: number;
  startDate: string; // YYYY-MM-DD
  dueDate: string;   // YYYY-MM-DD
  gitBranch: string;
  gitTag?: string;
  sortOrder: number;
}

export interface TaskDependency {
  predecessorId: string;
  successorId: string;
  depType: 'FS';
  lagDays: number;
}

export interface InboxItem {
  id: string;
  itemType: InboxItemType;
  title: string;
  content: string;
  suggestedProjId: string;
  targetSymbolId?: string;
  isArchived: boolean;
  createdAt: string;
}

export interface GitActivityCommit {
  id: string;
  projectId: string;
  shortOid: string;
  dateStr: string; // YYYY-MM-DD
  author: string;
  summary: string;
  changedFiles: string[];
  additions: number;
  deletions: number;
}

export interface FileDiffEntry {
  projectId: string;
  relPath: string;
  status: 'modified' | 'added' | 'deleted';
  additions: number;
  deletions: number;
  unifiedPatch: string;
}

export interface UndoEntry {
  id: string;
  label: string;
  source: 'user' | 'mcp';
  timestamp: string;
  snapshot: {
    canvasNodes: CanvasNode[];
    canvasLinks: CanvasLink[];
    notes: Note[];
    noteAnchors: NoteAnchor[];
    inboxItems: InboxItem[];
  };
}

export type DocumentRole =
  | 'constraint'
  | 'verification'
  | 'hazard'
  | 'task_source'
  | 'topic_board'
  | 'general';

export type DocRolePresetId = 'personal_doc' | 'oss_adr';

export interface WorkspaceState {
  activeProjectId: string;
  projects: Project[];
  clusters: SubsystemCluster[];
  sourceFiles: SourceFile[];
  symbols: SymbolItem[];
  symbolEdges: SymbolEdge[];
  canvasNodes: CanvasNode[];
  canvasLinks: CanvasLink[];
  notes: Note[];
  noteAnchors: NoteAnchor[];
  tasks: TaskItem[];
  taskDependencies: TaskDependency[];
  inboxItems: InboxItem[];
  gitCommits: GitActivityCommit[];
  fileDiffs: FileDiffEntry[];
  workingTreeFiles: Record<string, string[]>;
  mcpPermission: McpPermission;
  docRolePreset?: DocRolePresetId;
  docRoleOverrides?: Record<string, DocumentRole>;
  undoStack: UndoEntry[];
}

