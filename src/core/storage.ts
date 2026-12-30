import type { WorkspaceState } from './models';
import { createInitialWorkspaceState } from './seedData';

const STORAGE_KEY = 'codelabe_local_vault_v3';
const THEME_KEY = 'codelabe_theme_v1';

export function loadWorkspaceState(): WorkspaceState {
  if (typeof window === 'undefined') {
    return createInitialWorkspaceState();
  }
  try {
    const raw = window.localStorage.getItem(STORAGE_KEY);
    if (!raw) return createInitialWorkspaceState();
    const parsed = JSON.parse(raw) as WorkspaceState;
    if (
      !parsed ||
      !Array.isArray(parsed.projects) ||
      !Array.isArray(parsed.symbols) ||
      !Array.isArray(parsed.canvasNodes) ||
      !Array.isArray(parsed.gitCommits) ||
      !Array.isArray(parsed.fileDiffs)
    ) {
      return createInitialWorkspaceState();
    }
    return parsed;
  } catch {
    return createInitialWorkspaceState();
  }
}

export function saveWorkspaceState(state: WorkspaceState): void {
  if (typeof window === 'undefined') return;
  try {
    window.localStorage.setItem(STORAGE_KEY, JSON.stringify(state));
  } catch {
    // Ignore storage quota errors gracefully
  }
}

export function resetWorkspaceState(): WorkspaceState {
  const fresh = createInitialWorkspaceState();
  saveWorkspaceState(fresh);
  return fresh;
}

export function loadThemePreference(): 'light' | 'dark' {
  if (typeof window === 'undefined') return 'light';
  const stored = window.localStorage.getItem(THEME_KEY);
  return stored === 'dark' ? 'dark' : 'light';
}

export function saveThemePreference(theme: 'light' | 'dark'): void {
  if (typeof window === 'undefined') return;
  window.localStorage.setItem(THEME_KEY, theme);
}

export function downloadTextFile(filename: string, content: string, mime = 'text/plain;charset=utf-8'): void {
  const blob = new Blob([content], { type: mime });
  const url = URL.createObjectURL(blob);
  const link = document.createElement('a');
  link.href = url;
  link.download = filename;
  document.body.appendChild(link);
  link.click();
  document.body.removeChild(link);
  URL.revokeObjectURL(url);
}
