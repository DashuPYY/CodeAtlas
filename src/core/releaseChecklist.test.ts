import test from 'node:test';
import assert from 'node:assert/strict';
import {
  computeAutoLayout,
  evaluateReleaseChecklist,
  extractDocBindings,
  renderChecklistMarkdown,
  resolveDocScope,
} from './releaseChecklist';
import { createInitialWorkspaceState } from './seedData';

test('extractDocBindings parses frontmatter, code:// anchors, inline backticks, and ignores fenced blocks', () => {
  const md = `---
bind_files:
  - src/engine/GitTracker.cpp
bind_symbols: [GraphDao, codelabe::engine::GitTracker::checkDrift]
---

# 文档测试

参考 \`src/storage/VaultManager.cpp\` 中的 \`VaultManager::extractCodeAnchors\` 与 [解析器](code://codelabe::engine::TreeSitterParser::parseFile)。

\`\`\`cpp
// \`FakeIgnoredSymbol\` and \`src/fake/Ignored.cpp\` must be ignored
\`\`\`
`;

  const bindings = extractDocBindings(md);
  assert.deepEqual(bindings.codeAnchors, ['codelabe::engine::TreeSitterParser::parseFile']);
  assert.ok(bindings.boundFiles.includes('src/engine/GitTracker.cpp'));
  assert.ok(bindings.boundFiles.includes('src/storage/VaultManager.cpp'));
  assert.ok(!bindings.boundFiles.includes('src/fake/Ignored.cpp'));
  assert.ok(bindings.boundSymbols.includes('GraphDao'));
  assert.ok(bindings.boundSymbols.includes('VaultManager::extractCodeAnchors'));
  assert.ok(!bindings.boundSymbols.includes('FakeIgnoredSymbol'));
});

test('computeAutoLayout ranks DAG left-to-right with zero node overlap', () => {
  const state = createInitialWorkspaceState();
  const nodes = state.canvasNodes.filter((n) => n.projectId === 'proj-codelabe');
  const symbols = state.symbols.filter((s) => s.projectId === 'proj-codelabe');
  const edges = state.symbolEdges.filter((e) => e.projectId === 'proj-codelabe');

  const layout = computeAutoLayout(nodes, symbols, edges);
  assert.equal(Object.keys(layout).length, nodes.length);
  // TreeSitterParser -> GraphDao call edge should flow left-to-right
  assert.ok(layout['node-ts-parse'].posX < layout['node-graph-dao'].posX);

  const w = 228;
  const h = 112;
  for (let i = 0; i < nodes.length; i += 1) {
    const a = layout[nodes[i].id];
    for (let j = i + 1; j < nodes.length; j += 1) {
      const b = layout[nodes[j].id];
      const overlapX = a.posX < b.posX + w && b.posX < a.posX + w;
      const overlapY = a.posY < b.posY + h && b.posY < a.posY + h;
      assert.equal(overlapX && overlapY, false);
    }
  }
});

test('evaluateReleaseChecklist flags Doc-Drift, missed coupling, FS conflicts, and unarchived crash items', () => {
  const state = createInitialWorkspaceState();
  const report = evaluateReleaseChecklist(state, 'proj-codelabe', '2026-12-29');

  assert.ok(report.errorCount >= 1, 'Expected FS conflict error');
  assert.ok(report.warningCount >= 3, 'Expected drift, coupling, milestone, and inbox warnings');
  assert.ok(report.healthScore < 70);

  const md = renderChecklistMarkdown(report);
  assert.ok(md.includes('CodeLabe Core'));
  assert.ok(md.includes('GitTracker::checkDrift'));
  assert.ok(md.includes('FS 依赖冲突'));
});

test('resolveDocScope maps a knowledge-base note to its bound canvas nodes and files', () => {
  const state = createInitialWorkspaceState();
  const note = state.notes.find((n) => n.id === 'note-drift-design');
  const scope = resolveDocScope(note, state);

  assert.ok(scope.nodeIds.includes('node-git-drift'));
  assert.ok(scope.nodeIds.includes('node-ts-parse'));
  assert.ok(scope.filePaths.includes('src/engine/GitTracker.cpp'));
});
