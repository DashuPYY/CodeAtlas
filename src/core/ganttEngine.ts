import type { TaskDependency, TaskItem } from './models';

const MS_PER_DAY = 24 * 60 * 60 * 1000;

export function parseIsoDate(dateStr: string): number {
  const [y, m, d] = dateStr.split('-').map(Number);
  return Date.UTC(y, (m || 1) - 1, d || 1);
}

export function formatIsoDate(utcMs: number): string {
  const date = new Date(utcMs);
  const y = date.getUTCFullYear();
  const m = String(date.getUTCMonth() + 1).padStart(2, '0');
  const d = String(date.getUTCDate()).padStart(2, '0');
  return `${y}-${m}-${d}`;
}

export function diffDays(startIso: string, endIso: string): number {
  return Math.round((parseIsoDate(endIso) - parseIsoDate(startIso)) / MS_PER_DAY);
}

export function addDays(dateIso: string, days: number): string {
  return formatIsoDate(parseIsoDate(dateIso) + days * MS_PER_DAY);
}

export interface GanttConflict {
  predecessorId: string;
  predecessorTitle: string;
  successorId: string;
  successorTitle: string;
  overlapDays: number;
  requiredStartDate: string;
}

/**
 * Detect Finish-to-Start (FS) dependency conflicts where a successor task
 * starts before its predecessor finishes (+ lagDays).
 */
export function detectGanttConflicts(
  tasks: TaskItem[],
  dependencies: TaskDependency[]
): GanttConflict[] {
  const taskMap = new Map(tasks.map((t) => [t.id, t]));
  const conflicts: GanttConflict[] = [];

  for (const dep of dependencies) {
    const pred = taskMap.get(dep.predecessorId);
    const succ = taskMap.get(dep.successorId);
    if (!pred || !succ) continue;

    const requiredStart = addDays(pred.dueDate, Math.max(0, dep.lagDays) + 1);
    const delta = diffDays(succ.startDate, requiredStart);
    if (delta > 0) {
      conflicts.push({
        predecessorId: pred.id,
        predecessorTitle: pred.title,
        successorId: succ.id,
        successorTitle: succ.title,
        overlapDays: delta,
        requiredStartDate: requiredStart,
      });
    }
  }

  return conflicts;
}

/**
 * Auto-shift a conflicting successor task forward while preserving its duration.
 */
export function resolveSuccessorConflict(
  successorId: string,
  tasks: TaskItem[],
  dependencies: TaskDependency[]
): TaskItem[] {
  const conflicts = detectGanttConflicts(tasks, dependencies).filter(
    (c) => c.successorId === successorId
  );
  if (conflicts.length === 0) return tasks;

  // Use the latest required start date if multiple predecessors conflict
  const targetStart = conflicts
    .map((c) => c.requiredStartDate)
    .sort()
    .at(-1)!;

  return tasks.map((task) => {
    if (task.id !== successorId) return task;
    const duration = Math.max(1, diffDays(task.startDate, task.dueDate));
    return {
      ...task,
      startDate: targetStart,
      dueDate: addDays(targetStart, duration),
    };
  });
}
