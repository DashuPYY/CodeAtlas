import { useState, type FormEvent } from 'react';
import { FilePlus2, X } from 'lucide-react';
import type { SymbolItem } from '../core/models';

interface NewNoteModalProps {
  projectName: string;
  selectedSymbol: SymbolItem | null;
  selectedFileRelPath: string | null;
  onClose: () => void;
  onCreate: (payload: {
    folder: string;
    fileName: string;
    title: string;
    bindCurrentCode: boolean;
  }) => void;
}

const FOLDER_OPTIONS = [
  { value: '主题', label: '主题/（技术专题与设计文档）' },
  { value: '开发计划', label: '开发计划/（需求规划与迭代方案）' },
  { value: '开发记录', label: '开发记录/（周报、联调与复盘）' },
  { value: '', label: '根目录（如 交接.md / 规范.md）' },
];

export function NewNoteModal({
  projectName,
  selectedSymbol,
  selectedFileRelPath,
  onClose,
  onCreate,
}: NewNoteModalProps) {
  const [folder, setFolder] = useState('主题');
  const [title, setTitle] = useState(
    selectedSymbol ? `${selectedSymbol.shortName} 设计与排错笔记` : ''
  );
  const [fileName, setFileName] = useState(
    selectedSymbol ? `${selectedSymbol.shortName}-设计笔记.md` : '新专题文档.md'
  );
  const [bindCurrentCode, setBindCurrentCode] = useState(true);
  const [error, setError] = useState('');

  const handleSubmit = (e: FormEvent) => {
    e.preventDefault();
    if (!title.trim()) {
      setError('请输入文档标题。');
      return;
    }
    if (!fileName.trim()) {
      setError('请输入文件名。');
      return;
    }
    onCreate({
      folder,
      fileName: fileName.trim().endsWith('.md')
        ? fileName.trim()
        : `${fileName.trim()}.md`,
      title: title.trim(),
      bindCurrentCode,
    });
    onClose();
  };

  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center p-4 bg-slate-950/45 backdrop-blur-[1px]">
      <form
        onSubmit={handleSubmit}
        role="dialog"
        aria-modal="true"
        aria-labelledby="new-note-modal-title"
        className="w-full max-w-md bg-white dark:bg-slate-900 border border-slate-200 dark:border-slate-800 rounded-2xl shadow-2xl overflow-hidden"
      >
        <div className="px-5 py-3.5 border-b border-slate-200 dark:border-slate-800 flex items-center justify-between">
          <div className="flex items-center gap-2">
            <FilePlus2 className="w-4 h-4 text-blue-600 dark:text-blue-400" />
            <h2
              id="new-note-modal-title"
              className="text-sm font-bold text-slate-900 dark:text-slate-100"
            >
              新建知识库文档（{projectName}）
            </h2>
          </div>
          <button
            type="button"
            onClick={onClose}
            aria-label="关闭新建文档弹窗"
            className="p-1 text-slate-400 hover:text-slate-700 dark:hover:text-slate-200 cursor-pointer"
          >
            <X className="w-4 h-4" />
          </button>
        </div>

        <div className="p-5 space-y-3.5">
          <div className="space-y-1">
            <label
              htmlFor="new-note-folder"
              className="text-xs font-medium text-slate-600 dark:text-slate-400"
            >
              知识库目录 (doc/)
            </label>
            <select
              id="new-note-folder"
              value={folder}
              onChange={(e) => setFolder(e.target.value)}
              className="w-full px-3 py-2 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100 cursor-pointer"
            >
              {FOLDER_OPTIONS.map((opt) => (
                <option key={opt.value} value={opt.value}>
                  {opt.label}
                </option>
              ))}
            </select>
          </div>

          <div className="space-y-1">
            <label
              htmlFor="new-note-title"
              className="text-xs font-medium text-slate-600 dark:text-slate-400"
            >
              文档标题
            </label>
            <input
              id="new-note-title"
              type="text"
              value={title}
              onChange={(e) => setTitle(e.target.value)}
              placeholder="例如：图引擎增量解析设计"
              className="w-full px-3 py-2 text-xs bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
            />
          </div>

          <div className="space-y-1">
            <label
              htmlFor="new-note-filename"
              className="text-xs font-medium text-slate-600 dark:text-slate-400"
            >
              文件名 (.md)
            </label>
            <input
              id="new-note-filename"
              type="text"
              value={fileName}
              onChange={(e) => setFileName(e.target.value)}
              className="w-full px-3 py-2 text-xs font-mono bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 rounded-lg text-slate-900 dark:text-slate-100"
            />
          </div>

          {selectedSymbol && (
            <label className="flex items-start gap-2 p-3 rounded-lg bg-slate-50 dark:bg-slate-950 border border-slate-200 dark:border-slate-800 cursor-pointer">
              <input
                type="checkbox"
                checked={bindCurrentCode}
                onChange={(e) => setBindCurrentCode(e.target.checked)}
                className="mt-0.5 rounded border-slate-300 dark:border-slate-700 accent-blue-600"
              />
              <span className="text-xs text-slate-700 dark:text-slate-300 leading-relaxed">
                自动写入 YAML <code className="font-mono">bind_files</code> 与{' '}
                <code className="font-mono">code://</code> 锚点，绑定当前符号{' '}
                <strong className="font-mono">{selectedSymbol.shortName}</strong>
                {selectedFileRelPath ? `（${selectedFileRelPath}）` : ''}
              </span>
            </label>
          )}

          {error && (
            <p role="alert" className="text-xs text-red-600 dark:text-red-400">
              {error}
            </p>
          )}
        </div>

        <div className="px-5 py-3.5 border-t border-slate-200 dark:border-slate-800 bg-slate-50 dark:bg-slate-950 flex justify-end gap-2">
          <button
            type="button"
            onClick={onClose}
            className="px-3 py-1.5 text-xs font-medium rounded-lg border border-slate-200 dark:border-slate-700 text-slate-700 dark:text-slate-200 hover:bg-white dark:hover:bg-slate-900 cursor-pointer"
          >
            取消
          </button>
          <button
            type="submit"
            className="px-3.5 py-1.5 text-xs font-semibold rounded-lg bg-slate-900 dark:bg-blue-600 hover:bg-slate-800 dark:hover:bg-blue-500 text-white cursor-pointer"
          >
            创建并绑定代码
          </button>
        </div>
      </form>
    </div>
  );
}
