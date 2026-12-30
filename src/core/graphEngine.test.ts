import test from 'node:test';
import assert from 'node:assert/strict';
import {
  computeBodyHash,
  computeSymbolImpact,
  evaluateDocDrift,
  executeMcpTool,
  parseCodeLinks,
} from './graphEngine';
import {
  detectGanttConflicts,
  resolveSuccessorConflict,
} from './ganttEngine';
import type {
  NoteAnchor,
  SymbolEdge,
  SymbolItem,
  TaskDependency,
  TaskItem,
  WorkspaceState,
} from './models';

test('computeBodyHash ignores comment and whitespace formatting shifts', () => {
  const v1 = `
    // Leading comment
    int calc(int x) {
      return x * 2; /* inline */
    }
  `;
  const v2 = `int calc(int x) { return x * 2; }`;
  const v3 = `int calc(int x) { return x * 3; }`;

  assert.equal(computeBodyHash(v1), computeBodyHash(v2));
  assert.notEqual(computeBodyHash(v1), computeBodyHash(v3));
});

test('evaluateDocDrift flags only anchors whose symbol bodyHash changed', () => {
  const symbols: SymbolItem[] = [
    {
      id: 'sym-1',
      projectId: 'p1',
      fileId: 'f1',
      qualifiedName: 'codelabe::GitTracker::checkDrift',
      shortName: 'checkDrift',
      kind: 'method',
      signature: 'bool checkDrift()',
      startLine: 10,
      endLine: 30,
      bodyCode: 'return true;',
      bodyHash: 'aaaa1111',
      clusterId: 1,
      inDegree: 2,
      outDegree: 3,
    },
    {
      id: 'sym-2',
      projectId: 'p1',
      fileId: 'f1',
      qualifiedName: 'codelabe::GitTracker::headOid',
      shortName: 'headOid',
      kind: 'method',
      signature: 'std::string headOid()',
      startLine: 32,
      endLine: 40,
      bodyCode: 'return oid_;',
      bodyHash: 'bbbb2222',
      clusterId: 1,
      inDegree: 1,
      outDegree: 0,
    },
  ];

  const anchors: NoteAnchor[] = [
    {
      id: 'a1',
      noteId: 'n1',
      symbolId: 'sym-1',
      fileId: 'f1',
      anchoredQname: 'codelabe::GitTracker::checkDrift',
      anchoredCommit: '9f3c2a1',
      anchoredBodyHash: 'oldhash0',
      isDrifted: false,
    },
    {
      id: 'a2',
      noteId: 'n2',
      symbolId: 'sym-2',
      fileId: 'f1',
      anchoredQname: 'codelabe::GitTracker::headOid',
      anchoredCommit: '9f3c2a1',
      anchoredBodyHash: 'bbbb2222',
      isDrifted: false,
    },
  ];

  const results = evaluateDocDrift(anchors, symbols);
  assert.equal(results[0].isDrifted, true);
  assert.equal(results[1].isDrifted, false);
});

test('computeSymbolImpact classifies callers, callees, temporal couples, and God Node', () => {
  const symbols: SymbolItem[] = [
    {
      id: 's1',
      projectId: 'p1',
      fileId: 'f1',
      qualifiedName: 'core::Hub',
      shortName: 'Hub',
      kind: 'class',
      signature: 'class Hub',
      startLine: 1,
      endLine: 50,
      bodyCode: '',
      bodyHash: '11111111',
      clusterId: 1,
      inDegree: 3,
      outDegree: 3,
    },
    {
      id: 's2',
      projectId: 'p1',
      fileId: 'f2',
      qualifiedName: 'ui::Caller',
      shortName: 'Caller',
      kind: 'class',
      signature: 'class Caller',
      startLine: 1,
      endLine: 20,
      bodyCode: '',
      bodyHash: '22222222',
      clusterId: 2,
      inDegree: 0,
      outDegree: 1,
    },
    {
      id: 's3',
      projectId: 'p1',
      fileId: 'f3',
      qualifiedName: 'storage::Dao',
      shortName: 'Dao',
      kind: 'class',
      signature: 'class Dao',
      startLine: 1,
      endLine: 20,
      bodyCode: '',
      bodyHash: '33333333',
      clusterId: 2,
      inDegree: 1,
      outDegree: 0,
    },
  ];

  const edges: SymbolEdge[] = [
    {
      id: 'e1',
      projectId: 'p1',
      srcSymbolId: 's2',
      dstSymbolId: 's1',
      edgeKind: 'CALLS',
      confidence: 'EXTRACTED',
      label: 'calls',
      weight: 1,
    },
    {
      id: 'e2',
      projectId: 'p1',
      srcSymbolId: 's1',
      dstSymbolId: 's3',
      edgeKind: 'CALLS',
      confidence: 'EXTRACTED',
      label: 'writes',
      weight: 1,
    },
    {
      id: 'e3',
      projectId: 'p1',
      srcSymbolId: 's1',
      dstSymbolId: 's3',
      edgeKind: 'TEMPORAL_COUPLE',
      confidence: 'INFERRED',
      label: '82% co-change',
      weight: 0.82,
    },
  ];

  const impact = computeSymbolImpact('s1', edges, symbols);
  assert.ok(impact);
  assert.equal(impact.upstreamCallers.length, 1);
  assert.equal(impact.downstreamCallees.length, 1);
  assert.equal(impact.temporalCouples.length, 1);
  assert.equal(impact.isGodNode, true);
});

test('parseCodeLinks extracts unique code:// anchors from Markdown', () => {
  const md = `
    See [Drift](code://codelabe::engine::GitTracker::checkDrift) and
    code://codelabe::storage::GraphDao::upsertSymbols plus duplicate
    code://codelabe::engine::GitTracker::checkDrift.
  `;
  assert.deepEqual(parseCodeLinks(md), [
    'codelabe::engine::GitTracker::checkDrift',
    'codelabe::storage::GraphDao::upsertSymbols',
  ]);
});

test('detectGanttConflicts finds FS overlap and resolveSuccessorConflict clears it', () => {
  const tasks: TaskItem[] = [
    {
      id: 't1',
      projectId: 'p1',
      title: 'TreeSitter Parser',
      status: 'IN_PROGRESS',
      progress: 70,
      startDate: '2026-04-01',
      dueDate: '2026-04-12',
      gitBranch: 'feat/ts-parser',
      sortOrder: 1,
    },
    {
      id: 't2',
      projectId: 'p1',
      title: 'Git Doc-Drift Tracker',
      status: 'TODO',
      progress: 20,
      startDate: '2026-04-09',
      dueDate: '2026-04-18',
      gitBranch: 'feat/doc-drift',
      sortOrder: 2,
    },
  ];

  const deps: TaskDependency[] = [
    { predecessorId: 't1', successorId: 't2', depType: 'FS', lagDays: 0 },
  ];

  const conflicts = detectGanttConflicts(tasks, deps);
  assert.equal(conflicts.length, 1);
  assert.equal(conflicts[0].successorId, 't2');
  assert.equal(conflicts[0].requiredStartDate, '2026-04-13');

  const resolved = resolveSuccessorConflict('t2', tasks, deps);
  assert.equal(detectGanttConflicts(resolved, deps).length, 0);
  const t2 = resolved.find((t) => t.id === 't2')!;
  assert.equal(t2.startDate, '2026-04-13');
  assert.equal(t2.dueDate, '2026-04-22');
});

test('executeMcpTool enforces off / readonly / readwrite permission matrix', () => {
  const minimalState: WorkspaceState = {
    activeProjectId: 'p1',
    projects: [],
    clusters: [{ id: 1, projectId: 'p1', name: '引擎层', summary: 'AST', colorHex: '#2563EB', posX: 0, posY: 0 }],
    sourceFiles: [],
    symbols: [
      {
        id: 's1',
        projectId: 'p1',
        fileId: 'f1',
        qualifiedName: 'codelabe::McpServer::handleRpc',
        shortName: 'handleRpc',
        kind: 'method',
        signature: 'void handleRpc()',
        startLine: 1,
        endLine: 20,
        bodyCode: '',
        bodyHash: 'deadbeef',
        clusterId: 1,
        inDegree: 3,
        outDegree: 3,
      },
    ],
    symbolEdges: [],
    canvasNodes: [],
    canvasLinks: [],
    notes: [],
    noteAnchors: [],
    tasks: [],
    taskDependencies: [],
    inboxItems: [],
    gitCommits: [],
    fileDiffs: [],
    workingTreeFiles: {},
    mcpPermission: 'readonly',
    undoStack: [],
  };

  const offRes = executeMcpTool('explore_architecture', {}, 'off', minimalState);
  assert.equal(offRes.ok, false);
  assert.equal(offRes.code, 403);

  const readRes = executeMcpTool('explore_architecture', {}, 'readonly', minimalState);
  assert.equal(readRes.ok, true);

  const writeBlocked = executeMcpTool(
    'upsert_review_card',
    { title: 'Review', targetSymbol: 'codelabe::McpServer::handleRpc' },
    'readonly',
    minimalState
  );
  assert.equal(writeBlocked.ok, false);
  assert.equal(writeBlocked.code, 403);

  const writeOk = executeMcpTool(
    'upsert_review_card',
    { title: 'Review', targetSymbol: 'codelabe::McpServer::handleRpc' },
    'readwrite',
    minimalState
  );
  assert.equal(writeOk.ok, true);
  assert.ok(writeOk.mutatedNode);
});
