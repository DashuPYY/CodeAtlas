import { useState, type FormEvent } from 'react';
import {
  AlertTriangle,
  ArrowUpRight,
  CheckCircle2,
  ClipboardCheck,
  FileOutput,
  RefreshCw,
  X,
  XCircle,
} from 'lucide-react';
import {
  renderChecklistMarkdown,
  type ChecklistFinding,
  type ChecklistReport,
} from '../core/releaseChecklist';

interface ReleaseChecklistModalProps {
  report: ChecklistReport;
  onClose: () => void;
  onRerun: () => void;
  onExportToNote: (relPath: string, markdown: string, append: boolean) => void;
  onOpenNote: (noteId: string) => void;
  onFocusSymbol: (symbolId: string) => void;
  onOpenGantt: () => void;
  onOpenInbox: () => void;
}

const CATEGORY_LABEL: Record<ChecklistFinding['category'], string> = {
  doc_drift: '文档漂移',
  redline: '架构红线',
  verification: '验证绿盾',
  coupling: '耦合同步',
  milestone: '里程碑排期',
  inbox: '排错收集箱',
};

export function ReleaseChecklistModal({
  report,
  onClose,
  onRerun,
  onExportToNote,
  onOpenNote,
  onFocusSymbol,
  onOpenGantt,
  onOpenInbox,
}: ReleaseChecklistModalProps) {
  const [targetPath, setTargetPath] = useState('交接.md');
  const [appendMode, setAppendMode] = useState(true);

  const scoreTone =
    report.errorCount > 0
      ? 'text-red-600 dark:text-red-400'
      : report.warningCount > 0
      ? 'text-amber-600 dark:text-amber-400'
      : 'text-emerald-600 dark:text-emerald-400';

  const handleExport = (e: FormEvent) => {
    e.preventDefault();
    const cleaned = targetPath.trim() || '交接.md';
    const finalPath = cleaned.toLowerCase().endsWith('.md')
      ? cleaned
      : `${cleaned}.md`;
    const md = renderChecklistMarkdown(report);
    onExportToNote(finalPath, md, appendMode);
  };

  const renderJumpAction = (finding: ChecklistFinding) => {
    if (finding.severity === 'pass') return null;

    if (finding.targetNoteId) {
      return (
        <button
          type="button"
          onClick={() => {
            onOpenNote(finding.targetNoteId!);
            onClose();
          }}
          className="px-2.5 py-1 text-[11px] font-medium rounded-md border border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-200 hover:border-blue-500 hover:text-blue-600 dark:hover:text-blue-400 inline-flex items-center gap-1 whitespace-nowrap cursor-pointer"
        >
          核对文档
          <ArrowUpRight className="w-3 h-3" />
        </button>
      );
    }

    if (finding.category === 'coupling' && finding.targetSymbolId) {
      return (
        <button
          type="button"
          onClick={() => {
            onFocusSymbol(finding.targetSymbolId!);
            onClose();
          }}
          className="px-2.5 py-1 text-[11px] font-medium rounded-md border border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-200 hover:border-blue-500 hover:text-blue-600 dark:hover:text-blue-400 inline-flex items-center gap-1 whitespace-nowrap cursor-pointer"
        >
          定位漏改文件
          <ArrowUpRight className="w-3 h-3" />
        </button>
      );
    }

    if (finding.category === 'milestone') {
      return (
        <button
          type="button"
          onClick={() => {
            onOpenGantt();
            onClose();
          }}
          className="px-2.5 py-1 text-[11px] font-medium rounded-md border border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-200 hover:border-blue-500 hover:text-blue-600 dark:hover:text-blue-400 inline-flex items-center gap-1 whitespace-nowrap cursor-pointer"
        >
          打开甘特排期
          <ArrowUpRight className="w-3 h-3" />
        </button>
      );
    }

    if (finding.category === 'inbox') {
      return (
        <button
          type="button"
          onClick={() => {
            onOpenInbox();
            onClose();
          }}
          className="px-2.5 py-1 text-[11px] font-medium rounded-md border border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-200 hover:border-blue-500 hover:text-blue-600 dark:hover:text-blue-400 inline-flex items-center gap-1 whitespace-nowrap cursor-pointer"
        >
          处理收集箱
          <ArrowUpRight className="w-3 h-3" />
        </button>
      );
    }

    return null;
  };

  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center p-4 bg-slate-950/45 backdrop-blur-[1px]">
      <div
        role="dialog"
        aria-modal="true"
        aria-labelledby="release-checklist-title"
        data-testid="release-checklist-modal"
        className="w-full max-w-2xl max-h-[86vh] bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-2xl shadow-2xl flex flex-col overflow-hidden"
      >
        {/* Header */}
        <div className="px-5 py-4 border-b border-slate-200 dark:border-slate-800 flex items-center justify-between gap-3">
          <div className="flex items-center gap-2.5">
            <ClipboardCheck className="w-5 h-5 text-blue-600 dark:text-blue-400" />
            <div>
              <h2
                id="release-checklist-title"
                className="text-sm font-bold text-slate-900 dark:text-slate-100"
              >
                发布 / 交接前自动巡检
              </h2>
              <p className="text-xs text-slate-500 dark:text-slate-400 font-mono">
                {report.projectName} · 扫描日期 {report.checkedAtDate}
              </p>
            </div>
          </div>

          <button
            type="button"
            onClick={onClose}
            aria-label="关闭发布巡检弹窗"
            className="p-1.5 text-slate-400 hover:text-slate-700 dark:hover:text-slate-200 rounded-lg cursor-pointer"
          >
            <X className="w-4 h-4" />
          </button>
        </div>

        {/* Health Banner */}
        <div className="px-5 py-4 bg-slate-50/80 dark:bg-slate-950/60 border-b border-slate-200 dark:border-slate-800 flex flex-wrap items-center justify-between gap-4">
          <div className="flex items-baseline gap-3">
            <div>
              <div className="text-[11px] text-slate-500 dark:text-slate-400">
                交付健康度
              </div>
              <div className={`text-2xl font-bold font-mono tabular-nums ${scoreTone}`}>
                {report.healthScore}
                <span className="text-xs font-normal text-slate-400 ml-1">/ 100</span>
              </div>
            </div>

            <div className="h-8 w-px bg-slate-200 dark:bg-slate-800" />

            <div className="flex items-center gap-4 text-xs font-mono tabular-nums">
              <span className="text-red-600 dark:text-red-400 font-semibold">
                阻断 {report.errorCount}
              </span>
              <span className="text-amber-600 dark:text-amber-400 font-semibold">
                警告 {report.warningCount}
              </span>
              <span className="text-emerald-600 dark:text-emerald-400 font-semibold">
                通过 {report.passCount}
              </span>
            </div>
          </div>

          <button
            type="button"
            onClick={onRerun}
            className="px-3 py-1.5 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-900 text-slate-700 dark:text-slate-200 hover:bg-slate-50 dark:hover:bg-slate-800 inline-flex items-center gap-1.5 whitespace-nowrap cursor-pointer"
          >
            <RefreshCw className="w-3.5 h-3.5" />
            重新巡检
          </button>
        </div>

        {/* Findings List */}
        <div className="flex-1 overflow-y-auto divide-y divide-slate-100 dark:divide-slate-800">
          {report.findings.map((finding) => {
            const Icon =
              finding.severity === 'error'
                ? XCircle
                : finding.severity === 'warning'
                ? AlertTriangle
                : CheckCircle2;
            const iconColor =
              finding.severity === 'error'
                ? 'text-red-600 dark:text-red-400'
                : finding.severity === 'warning'
                ? 'text-amber-600 dark:text-amber-400'
                : 'text-emerald-600 dark:text-emerald-400';
            const severityText =
              finding.severity === 'error'
                ? '阻断'
                : finding.severity === 'warning'
                ? '警告'
                : '通过';

            return (
              <div
                key={finding.id}
                className="px-5 py-3.5 flex items-start justify-between gap-3 hover:bg-slate-50/70 dark:hover:bg-slate-800/30 transition-colors"
              >
                <div className="flex items-start gap-3 min-w-0">
                  <Icon className={`w-4 h-4 mt-0.5 shrink-0 ${iconColor}`} />
                  <div className="min-w-0 space-y-0.5">
                    <div className="flex items-center gap-2 flex-wrap">
                      <span className={`text-[11px] font-semibold ${iconColor}`}>
                        [{severityText}]
                      </span>
                      <span className="text-[11px] text-slate-400 font-mono">
                        {CATEGORY_LABEL[finding.category]}
                      </span>
                      <span className="text-xs font-semibold text-slate-900 dark:text-slate-100">
                        {finding.title}
                      </span>
                    </div>
                    <p className="text-xs text-slate-600 dark:text-slate-400 leading-relaxed">
                      {finding.detail}
                    </p>
                  </div>
                </div>

                <div className="shrink-0">{renderJumpAction(finding)}</div>
              </div>
            );
          })}
        </div>

        {/* Footer Export Form */}
        <form
          onSubmit={handleExport}
          className="px-5 py-3.5 border-t border-slate-200 dark:border-slate-800 bg-slate-50 dark:bg-slate-950 flex flex-wrap items-center justify-between gap-3"
        >
          <div className="flex items-center gap-3 flex-wrap">
            <div className="flex items-center gap-1.5">
              <label
                htmlFor="checklist-export-path"
                className="text-xs font-medium text-slate-600 dark:text-slate-400 whitespace-nowrap"
              >
                写入目标
              </label>
              <input
                id="checklist-export-path"
                type="text"
                value={targetPath}
                onChange={(e) => setTargetPath(e.target.value)}
                className="w-40 px-2.5 py-1.5 text-xs font-mono bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-700 rounded-lg text-slate-900 dark:text-slate-100"
              />
            </div>

            <label className="inline-flex items-center gap-1.5 text-xs text-slate-600 dark:text-slate-300 cursor-pointer select-none">
              <input
                type="checkbox"
                checked={appendMode}
                onChange={(e) => setAppendMode(e.target.checked)}
                className="rounded border-slate-300 dark:border-slate-700 accent-blue-600"
              />
              <span>追加到现有文档末尾</span>
            </label>
          </div>

          <button
            type="submit"
            className="px-3.5 py-1.5 text-xs font-semibold rounded-lg bg-slate-900 dark:bg-blue-600 hover:bg-slate-800 dark:hover:bg-blue-500 text-white transition-colors inline-flex items-center gap-1.5 whitespace-nowrap cursor-pointer"
          >
            <FileOutput className="w-3.5 h-3.5" />
            导出巡检报告至知识库
          </button>
        </form>
      </div>
    </div>
  );
}
