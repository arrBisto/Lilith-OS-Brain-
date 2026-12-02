import React, { useState } from 'react';
import { CPP_SCAFFOLD_FILES } from '../data/cppScaffold';
import { Check, Copy, Download, FileCode2 } from 'lucide-react';

interface ScaffoldPanelProps {
  onDownloadZip: () => void;
}

export const ScaffoldPanel: React.FC<ScaffoldPanelProps> = ({ onDownloadZip }) => {
  const [selectedPath, setSelectedPath] = useState<string>(CPP_SCAFFOLD_FILES[0].path);
  const [copied, setCopied] = useState(false);

  const activeFile = CPP_SCAFFOLD_FILES.find((f) => f.path === selectedPath) ?? CPP_SCAFFOLD_FILES[0];

  const handleCopy = async () => {
    try {
      await navigator.clipboard.writeText(activeFile.content);
      setCopied(true);
      window.setTimeout(() => setCopied(false), 1600);
    } catch {
      setCopied(false);
    }
  };

  const handleDownloadSingle = () => {
    const blob = new Blob([activeFile.content], { type: 'text/plain;charset=utf-8' });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = activeFile.path.split('/').pop() || 'file.txt';
    a.click();
    URL.revokeObjectURL(url);
  };

  return (
    <div className="space-y-6">
      <div className="flex flex-wrap items-center justify-between gap-4 border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-4">
        <div>
          <h2 className="text-lg font-semibold text-slate-900 dark:text-slate-100">
            C++20, CMake, LuaJIT & Proot Setup Scaffold
          </h2>
          <p className="text-xs text-slate-500 dark:text-slate-400">
            This web app is the TypeScript workbench. Use Download Complete Archive (.zip) for a standalone C++-only repo, or push directly to use the unzipped /brain directory and ARM64 GitHub workflow.
          </p>
        </div>

        <button
          type="button"
          onClick={onDownloadZip}
          className="flex items-center gap-2 px-4 py-2 text-xs font-semibold rounded-md bg-sky-600 hover:bg-sky-700 text-white transition-colors whitespace-nowrap shrink-0"
        >
          <Download className="w-3.5 h-3.5" />
          <span>Download Complete Archive (.zip)</span>
        </button>
      </div>

      <div className="grid grid-cols-1 lg:grid-cols-12 gap-6 items-start">
        {/* File Tree List */}
        <div className="lg:col-span-4 border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] divide-y divide-slate-100 dark:divide-slate-800">
          {CPP_SCAFFOLD_FILES.map((file) => {
            const isSelected = file.path === activeFile.path;
            return (
              <button
                key={file.path}
                type="button"
                onClick={() => setSelectedPath(file.path)}
                className={`w-full text-left p-3.5 transition-colors flex items-start gap-3 ${
                  isSelected
                    ? 'bg-sky-50/70 dark:bg-sky-950/30'
                    : 'hover:bg-slate-50 dark:hover:bg-slate-900/50'
                }`}
              >
                <FileCode2
                  className={`w-4 h-4 mt-0.5 shrink-0 ${
                    isSelected ? 'text-sky-600 dark:text-sky-400' : 'text-slate-400'
                  }`}
                />
                <div className="min-w-0 flex-1 space-y-0.5">
                  <div className="text-xs font-mono font-medium text-slate-900 dark:text-slate-100 truncate">
                    {file.path}
                  </div>
                  <div className="text-[11px] text-slate-500 dark:text-slate-400 truncate">
                    {file.subsystem}
                  </div>
                </div>
              </button>
            );
          })}
        </div>

        {/* Code Viewer */}
        <div className="lg:col-span-8 border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] overflow-hidden">
          <div className="p-4 border-b border-slate-200 dark:border-slate-800 flex flex-wrap items-center justify-between gap-3">
            <div className="min-w-0">
              <div className="text-sm font-mono font-semibold text-slate-900 dark:text-slate-100 truncate">
                {activeFile.path}
              </div>
              <p className="text-xs text-slate-500 dark:text-slate-400 mt-0.5">{activeFile.summary}</p>
            </div>
            <div className="flex items-center gap-2 shrink-0">
              <button
                type="button"
                onClick={handleCopy}
                className="flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-200 whitespace-nowrap shrink-0"
              >
                {copied ? <Check className="w-3.5 h-3.5 text-emerald-500" /> : <Copy className="w-3.5 h-3.5" />}
                <span>{copied ? 'Copied' : 'Copy'}</span>
              </button>
              <button
                type="button"
                onClick={handleDownloadSingle}
                className="flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-200 whitespace-nowrap shrink-0"
              >
                <Download className="w-3.5 h-3.5" />
                <span>Save File</span>
              </button>
            </div>
          </div>

          <pre className="p-4 bg-slate-950 text-slate-100 text-xs font-mono leading-relaxed overflow-x-auto max-h-[620px] overflow-y-auto">
            <code>{activeFile.content}</code>
          </pre>
        </div>
      </div>
    </div>
  );
};
