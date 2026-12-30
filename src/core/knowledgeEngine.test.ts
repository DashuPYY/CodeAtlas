import test from 'node:test';
import assert from 'node:assert/strict';
import { createInitialWorkspaceState } from './seedData';
import { executeMcpTool } from './graphEngine';
import {
  evaluateArchitectureRedlines,
  evaluateHazardScars,
  evaluateVerificationShields,
  generateSessionBearerToken,
  resolveNoteRole,
  searchWorkspaceDualTrack,
  tokenizeCjkBigram,
  validateMcpHttpSecurity,
} from './knowledgeEngine';
import { evaluateReleaseChecklist } from './releaseChecklist';

test('resolveNoteRole respects 3-tier precedence: manual override > frontmatter > Glob preset', () => {
  const state = createInitialWorkspaceState();
  const verifyNote = state.notes.find((n) => n.id === 'note-verify-git')!;
  const boundaryNote = state.notes.find((n) => n.id === 'note-boundary')!;

  // Preset matches personal_doc (验证记录/** -> verification)
  const byPreset = resolveNoteRole(verifyNote, 'personal_doc', {});
  assert.equal(byPreset.role, 'verification');
  assert.equal(byPreset.source, 'preset');

  // Switching preset to oss_adr leaves 验证记录/** as general (zero hardcoding)
  const underOss = resolveNoteRole(verifyNote, 'oss_adr', {});
  assert.equal(underOss.role, 'general');

  // Frontmatter role: constraint wins regardless of preset
  const byFrontmatter = resolveNoteRole(boundaryNote, 'oss_adr', {});
  assert.equal(byFrontmatter.role, 'constraint');
  assert.equal(byFrontmatter.source, 'frontmatter');

  // Manual override takes highest precedence without modifying Markdown text
  const byManual = resolveNoteRole(verifyNote, 'oss_adr', { [verifyNote.id]: 'hazard' });
  assert.equal(byManual.role, 'hazard');
  assert.equal(byManual.source, 'manual');
});

test('evaluateArchitectureRedlines catches engine -> !ui violation from BOUNDARY.md', () => {
  const state = createInitialWorkspaceState();
  const { rules, violations } = evaluateArchitectureRedlines(state, 'proj-codelabe');

  assert.ok(rules.some((r) => r.ruleText === 'engine -> !ui'));
  assert.equal(violations.length, 1);
  assert.equal(violations[0].edgeId, 'edge-4');
  assert.equal(violations[0].ruleText, 'engine -> !ui');
  assert.match(violations[0].srcQname, /ClusterEngine::runLeiden/);
  assert.match(violations[0].dstQname, /MindMapView::updateSemanticZoom/);
});

test('evaluateVerificationShields distinguishes verified green shield vs breached amber shield', () => {
  const state = createInitialWorkspaceState();
  const shields = evaluateVerificationShields(state, 'proj-codelabe');

  assert.equal(shields['sym-graph-dao']?.status, 'verified');
  assert.equal(shields['sym-git-drift']?.status, 'breached');

  // Syncing drifted anchors restores the green shield
  const syncedState = {
    ...state,
    noteAnchors: state.noteAnchors.map((a) => ({ ...a, isDrifted: false })),
  };
  const syncedShields = evaluateVerificationShields(syncedState, 'proj-codelabe');
  assert.equal(syncedShields['sym-git-drift']?.status, 'verified');
});

test('evaluateHazardScars attaches pitfall warnings to bound C++ symbols', () => {
  const state = createInitialWorkspaceState();
  const scars = evaluateHazardScars(state, 'proj-codelabe');

  assert.equal(scars['sym-ts-parse']?.count, 1);
  assert.equal(scars['sym-git-drift']?.count, 1);
  assert.match(scars['sym-ts-parse'].notes[0].summary, /ASan|TSTreeCursor|死锁/);
});

test('tokenizeCjkBigram and searchWorkspaceDualTrack recall 2-char CJK terms and exact C++ tokens', () => {
  const tokens = tokenizeCjkBigram('断线重连 C++ GitTracker::checkDrift');
  assert.deepEqual(tokens.cjkBigrams, ['断线', '线重', '重连']);
  assert.ok(tokens.exactSymbols.includes('c++'));
  assert.ok(tokens.exactSymbols.includes('gittracker::checkdrift'));
  assert.ok(tokens.exactSymbols.includes('checkdrift'));

  const state = createInitialWorkspaceState();
  const cjkHits = searchWorkspaceDualTrack('死锁', state, { projectId: 'proj-codelabe' });
  assert.ok(cjkHits.some((h) => h.entityId === 'note-hazard-pitfalls'));

  const redlineHits = searchWorkspaceDualTrack('红线', state, { projectId: 'proj-codelabe' });
  assert.ok(redlineHits.some((h) => h.entityId === 'note-boundary'));

  const exactHits = searchWorkspaceDualTrack('GitTracker::checkDrift', state, { projectId: 'proj-codelabe' });
  assert.equal(exactHits[0]?.entityId, 'sym-git-drift');
});

test('validateMcpHttpSecurity blocks DNS Rebinding (403) and bad Bearer token (401), allows valid loopback (200)', () => {
  const token = generateSessionBearerToken();
  assert.ok(token.startsWith('clb_') && token.length >= 40);

  // DNS Rebinding attack where Origin == Host (both attacker domain) MUST still be blocked with 403
  const dnsRebind = validateMcpHttpSecurity({
    host: 'evil.attacker:17320',
    origin: 'http://evil.attacker:17320',
    authorization: `Bearer ${token}`,
    expectedPort: 17320,
    expectedToken: token,
  });
  assert.equal(dnsRebind.ok, false);
  assert.equal(dnsRebind.status, 403);
  assert.equal(dnsRebind.code, 'DNS_REBINDING_BLOCKED');

  // Cross-origin request with valid Host MUST be blocked with 403
  const badOrigin = validateMcpHttpSecurity({
    host: '127.0.0.1:17320',
    origin: 'https://malicious.site',
    authorization: `Bearer ${token}`,
    expectedPort: 17320,
    expectedToken: token,
  });
  assert.equal(badOrigin.ok, false);
  assert.equal(badOrigin.status, 403);

  // Missing or wrong Bearer token MUST return 401
  const badToken = validateMcpHttpSecurity({
    host: '127.0.0.1:17320',
    origin: 'http://127.0.0.1:17320',
    authorization: 'Bearer wrong_token',
    expectedPort: 17320,
    expectedToken: token,
  });
  assert.equal(badToken.ok, false);
  assert.equal(badToken.status, 401);

  // Valid loopback + token passes with 200
  const valid = validateMcpHttpSecurity({
    host: '127.0.0.1:17320',
    origin: 'http://127.0.0.1:17320',
    authorization: `Bearer ${token}`,
    expectedPort: 17320,
    expectedToken: token,
  });
  assert.equal(valid.ok, true);
  assert.equal(valid.status, 200);
});

test('inspect_symbol_context returns code, redlines, hazard warnings, verification shield, and _meta staleness', () => {
  const state = createInitialWorkspaceState();
  const token = generateSessionBearerToken();

  const res = executeMcpTool(
    'inspect_symbol_context',
    { qualifiedName: 'GitTracker::checkDrift' },
    'readonly',
    state,
    {
      host: '127.0.0.1:17320',
      origin: 'http://127.0.0.1:17320',
      authorization: `Bearer ${token}`,
      expectedPort: 17320,
      expectedToken: token,
    }
  );
  assert.equal(res.ok, true);
  assert.equal(res._meta?.staleness, 'stale_working_tree');
  assert.equal(res._meta?.annotations.readOnlyHint, true);

  const payload = res.payload as {
    verificationShield: { status: string };
    hazardWarnings: Array<{ noteId: string }>;
    architectureRedlines: Array<{ rule: string }>;
  };
  assert.equal(payload.verificationShield.status, 'breached');
  assert.ok(payload.hazardWarnings.length >= 1);
  assert.ok(payload.architectureRedlines.some((r) => r.rule === 'engine -> !ui'));

  // Release checklist also surfaces redline + verification breach
  const checklist = evaluateReleaseChecklist(state, 'proj-codelabe');
  assert.ok(checklist.findings.some((f) => f.category === 'redline' && f.severity === 'error'));
  assert.ok(checklist.findings.some((f) => f.category === 'verification' && f.severity === 'warning'));
});
