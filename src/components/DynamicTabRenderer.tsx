import React, { useState } from 'react';
import { DynamicTabSchema } from '../types/lilith';
import { Play, Terminal } from 'lucide-react';

interface DynamicTabRendererProps {
  schema: DynamicTabSchema;
  onTriggerAction?: (pluginId: string, actionLabel: string, fieldValues: Record<string, string | number | boolean>) => void;
}

export const DynamicTabRenderer: React.FC<DynamicTabRendererProps> = ({ schema, onTriggerAction }) => {
  const [values, setValues] = useState<Record<string, string | number | boolean>>(() => {
    const init: Record<string, string | number | boolean> = {};
    for (const f of schema.fields) {
      if (f.value !== undefined) init[f.id] = f.value;
    }
    return init;
  });
  const [lastActionNote, setLastActionNote] = useState<string | null>(null);

  const updateValue = (id: string, val: string | number | boolean) => {
    setValues((prev) => ({ ...prev, [id]: val }));
  };

  return (
    <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#0F1521] p-4 space-y-4">
      <div className="flex items-center justify-between gap-4 border-b border-slate-200 dark:border-slate-800 pb-3">
        <div>
          <h4 className="text-sm font-semibold text-slate-900 dark:text-slate-100">{schema.title}</h4>
          <p className="text-xs text-slate-500 dark:text-slate-400">
            Plugin {schema.pluginId} · Layout {schema.layout}
          </p>
        </div>
        <span className="text-xs font-mono text-slate-500 dark:text-slate-400">ctx.tab</span>
      </div>

      <div className="space-y-3">
        {schema.fields.map((field) => {
          const current = values[field.id] ?? field.value ?? '';

          if (field.type === 'text') {
            return (
              <label key={field.id} className="block space-y-1">
                <span className="text-xs font-medium text-slate-700 dark:text-slate-300">{field.label}</span>
                <input
                  type="text"
                  value={String(current)}
                  onChange={(e) => updateValue(field.id, e.target.value)}
                  className="w-full px-3 py-2 text-xs font-mono rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100 focus:outline-none focus:ring-2 focus:ring-sky-500"
                />
              </label>
            );
          }

          if (field.type === 'select') {
            return (
              <label key={field.id} className="block space-y-1">
                <span className="text-xs font-medium text-slate-700 dark:text-slate-300">{field.label}</span>
                <select
                  value={String(current)}
                  onChange={(e) => updateValue(field.id, e.target.value)}
                  className="w-full px-3 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100 focus:outline-none focus:ring-2 focus:ring-sky-500"
                >
                  {(field.options || []).map((opt) => (
                    <option key={opt} value={opt}>
                      {opt}
                    </option>
                  ))}
                </select>
              </label>
            );
          }

          if (field.type === 'toggle') {
            const checked = Boolean(current);
            return (
              <div key={field.id} className="flex items-center justify-between py-1">
                <span className="text-xs font-medium text-slate-700 dark:text-slate-300">{field.label}</span>
                <button
                  type="button"
                  onClick={() => updateValue(field.id, !checked)}
                  className={`px-3 py-1 text-xs font-medium rounded-md border transition-colors whitespace-nowrap shrink-0 ${
                    checked
                      ? 'bg-sky-600 text-white border-sky-600'
                      : 'bg-slate-100 dark:bg-slate-800 text-slate-600 dark:text-slate-300 border-slate-200 dark:border-slate-700'
                  }`}
                >
                  {checked ? 'Enabled' : 'Disabled'}
                </button>
              </div>
            );
          }

          if (field.type === 'slider') {
            const num = Number(current || field.min || 0);
            return (
              <label key={field.id} className="block space-y-1">
                <div className="flex items-center justify-between text-xs">
                  <span className="font-medium text-slate-700 dark:text-slate-300">{field.label}</span>
                  <span className="font-mono tabular-nums text-slate-500 dark:text-slate-400">{num}</span>
                </div>
                <input
                  type="range"
                  min={field.min ?? 0}
                  max={field.max ?? 100}
                  value={num}
                  onChange={(e) => updateValue(field.id, Number(e.target.value))}
                  className="w-full accent-sky-600"
                />
              </label>
            );
          }

          if (field.type === 'code') {
            return (
              <div key={field.id} className="space-y-1">
                <span className="text-xs font-medium text-slate-700 dark:text-slate-300">{field.label}</span>
                <pre className="p-2.5 rounded-md bg-slate-950 text-slate-200 text-xs font-mono overflow-x-auto border border-slate-800">
                  {String(current)}
                </pre>
              </div>
            );
          }

          if (field.type === 'metric') {
            return (
              <div key={field.id} className="flex items-center justify-between py-1.5 border-b border-slate-100 dark:border-slate-800/70">
                <span className="text-xs text-slate-600 dark:text-slate-400">{field.label}</span>
                <span className="text-xs font-mono tabular-nums font-semibold text-slate-900 dark:text-slate-100">
                  {String(current)}
                </span>
              </div>
            );
          }

          if (field.type === 'action') {
            return (
              <button
                key={field.id}
                type="button"
                onClick={() => {
                  setLastActionNote(`Dispatched "${field.label}" to Proot sandbox`);
                  onTriggerAction?.(schema.pluginId, field.label, values);
                }}
                className="w-full flex items-center justify-center gap-2 px-4 py-2 text-xs font-medium rounded-md bg-sky-600 hover:bg-sky-700 text-white transition-colors whitespace-nowrap shrink-0"
              >
                <Play className="w-3.5 h-3.5" />
                <span>{field.label}</span>
              </button>
            );
          }

          return null;
        })}
      </div>

      {lastActionNote && (
        <div className="flex items-center gap-2 text-xs text-slate-600 dark:text-slate-300 pt-2 border-t border-slate-200 dark:border-slate-800">
          <Terminal className="w-3.5 h-3.5 text-sky-500 shrink-0" />
          <span className="truncate">{lastActionNote}</span>
        </div>
      )}
    </div>
  );
};
