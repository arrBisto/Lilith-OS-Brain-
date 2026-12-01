import React, { useMemo, useState } from 'react';
import { LOCKED_LIBRARIES, SUBSYSTEMS } from '../data/architectureData';
import { AppSection } from '../types/lilith';
import { ArrowRight, Search } from 'lucide-react';

interface ArchitecturePanelProps {
  onNavigate: (section: AppSection) => void;
}

export const ArchitecturePanel: React.FC<ArchitecturePanelProps> = ({ onNavigate }) => {
  const [layerFilter, setLayerFilter] = useState<string>('All');
  const [libFilter, setLibFilter] = useState<'All' | 'Build-Time' | 'Setup Wizard'>('All');
  const [libSearch, setLibSearch] = useState('');

  const filteredSubsystems = useMemo(() => {
    if (layerFilter === 'All') return SUBSYSTEMS;
    return SUBSYSTEMS.filter((s) => s.layer === layerFilter);
  }, [layerFilter]);

  const filteredLibraries = useMemo(() => {
    return LOCKED_LIBRARIES.filter((lib) => {
      const matchesAcq = libFilter === 'All' || lib.acquisition === libFilter;
      const q = libSearch.trim().toLowerCase();
      const matchesSearch =
        !q ||
        lib.name.toLowerCase().includes(q) ||
        lib.role.toLowerCase().includes(q) ||
        lib.subsystem.toLowerCase().includes(q);
      return matchesAcq && matchesSearch;
    });
  }, [libFilter, libSearch]);

  const buildTimeCount = LOCKED_LIBRARIES.filter((l) => l.acquisition === 'Build-Time').length;
  const wizardCount = LOCKED_LIBRARIES.filter((l) => l.acquisition === 'Setup Wizard').length;

  return (
    <div className="space-y-8">
      {/* Top Hero Summary Band (Clean Single Elevation, 4-column metric strip) */}
      <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-6 space-y-6">
        <div className="flex flex-wrap items-start justify-between gap-6">
          <div className="max-w-2xl space-y-2">
            <h2 className="text-2xl font-semibold tracking-tight text-slate-900 dark:text-slate-100 text-balance">
              Lilith-OS Brain Architecture Blueprint
            </h2>
            <p className="text-sm text-slate-600 dark:text-slate-400 leading-relaxed">
              Hybrid C++17/20 inference core paired with a Cordis-style LuaJIT plugin runtime, SQLite/LMDB persistence,
              Proot Kali Linux sandboxing for REA and Craft Anything, and an NDJSON Unix Domain Socket transport.
            </p>
          </div>
          <div className="flex items-center gap-3 shrink-0">
            <button
              type="button"
              onClick={() => onNavigate('uds-harness')}
              className="flex items-center gap-2 px-4 py-2 text-xs font-semibold rounded-md bg-sky-600 hover:bg-sky-700 text-white transition-colors whitespace-nowrap shrink-0"
            >
              <span>Open UDS Harness</span>
              <ArrowRight className="w-3.5 h-3.5" />
            </button>
          </div>
        </div>

        <div className="grid grid-cols-2 lg:grid-cols-4 gap-4 pt-4 border-t border-slate-200 dark:border-slate-800">
          <div>
            <p className="text-xs text-slate-500 dark:text-slate-400">Core Subsystems</p>
            <p className="text-xl font-semibold font-mono tabular-nums text-slate-900 dark:text-slate-100 mt-1">
              10 Modules
            </p>
          </div>
          <div>
            <p className="text-xs text-slate-500 dark:text-slate-400">Locked Libraries</p>
            <p className="text-xl font-semibold font-mono tabular-nums text-slate-900 dark:text-slate-100 mt-1">
              {buildTimeCount} Build · {wizardCount} Wizard
            </p>
          </div>
          <div>
            <p className="text-xs text-slate-500 dark:text-slate-400">Primary Transport</p>
            <p className="text-xl font-semibold font-mono text-slate-900 dark:text-slate-100 mt-1 truncate">
              @lilith_brain_uds
            </p>
          </div>
          <div>
            <p className="text-xs text-slate-500 dark:text-slate-400">Sandbox Boundary</p>
            <p className="text-xl font-semibold font-mono text-slate-900 dark:text-slate-100 mt-1 truncate">
              Proot Kali · aarch64
            </p>
          </div>
        </div>
      </div>

      {/* 10 Subsystems Section */}
      <div className="space-y-4">
        <div className="flex flex-wrap items-center justify-between gap-4">
          <div>
            <h3 className="text-lg font-semibold text-slate-900 dark:text-slate-100">
              System Subsystems
            </h3>
            <p className="text-xs text-slate-500 dark:text-slate-400">
              Inspect execution responsibilities, invariants, and jump directly to each interactive tool.
            </p>
          </div>
          <div className="flex flex-wrap items-center gap-1 p-1 rounded-md bg-slate-100 dark:bg-slate-900 border border-slate-200 dark:border-slate-800">
            {['All', 'Core Runtime', 'Memory & Knowledge', 'Plugins & Sandbox', 'Cognition & Swarm'].map((layer) => (
              <button
                key={layer}
                type="button"
                onClick={() => setLayerFilter(layer)}
                className={`px-3 py-1.5 text-xs font-medium rounded transition-colors whitespace-nowrap shrink-0 ${
                  layerFilter === layer
                    ? 'bg-white dark:bg-slate-800 text-slate-900 dark:text-slate-100 shadow-sm'
                    : 'text-slate-600 dark:text-slate-400 hover:text-slate-900 dark:hover:text-slate-200'
                }`}
              >
                {layer}
              </button>
            ))}
          </div>
        </div>

        <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
          {filteredSubsystems.map((sub) => (
            <div
              key={sub.id}
              className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 flex flex-col justify-between gap-4"
            >
              <div className="space-y-2.5">
                <div className="flex items-center justify-between gap-3">
                  <h4 className="text-base font-semibold text-slate-900 dark:text-slate-100">
                    {sub.index}. {sub.title}
                  </h4>
                  <span className="text-xs text-slate-500 dark:text-slate-400 whitespace-nowrap shrink-0">
                    {sub.layer}
                  </span>
                </div>
                <p className="text-xs text-slate-600 dark:text-slate-400 leading-relaxed">{sub.summary}</p>
                <div className="text-xs text-slate-500 dark:text-slate-400 pt-1">
                  {sub.components.join(' · ')}
                </div>
              </div>

              <div className="flex items-center justify-between gap-4 pt-3 border-t border-slate-100 dark:border-slate-800">
                <span className="text-xs text-slate-500 dark:text-slate-400 truncate">
                  {sub.constraints[0]}
                </span>
                <button
                  type="button"
                  onClick={() => onNavigate(sub.targetSection)}
                  className="text-xs font-medium text-sky-600 dark:text-sky-400 hover:underline whitespace-nowrap shrink-0"
                >
                  Inspect Module
                </button>
              </div>
            </div>
          ))}
        </div>
      </div>

      {/* Locked-In Libraries Table */}
      <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] overflow-hidden">
        <div className="p-5 flex flex-wrap items-center justify-between gap-4 border-b border-slate-200 dark:border-slate-800">
          <div>
            <h3 className="text-base font-semibold text-slate-900 dark:text-slate-100">
              Locked Core & Extension Libraries
            </h3>
            <p className="text-xs text-slate-500 dark:text-slate-400">
              12 compile-time NDK libraries and 13 Setup Wizard dependencies.
            </p>
          </div>

          <div className="flex flex-wrap items-center gap-3">
            <div className="relative">
              <Search className="w-3.5 h-3.5 text-slate-400 absolute left-3 top-1/2 -translate-y-1/2" />
              <input
                type="text"
                value={libSearch}
                onChange={(e) => setLibSearch(e.target.value)}
                placeholder="Filter libraries..."
                className="pl-8 pr-3 py-1.5 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100 focus:outline-none focus:ring-2 focus:ring-sky-500"
              />
            </div>

            <div className="flex items-center gap-1 p-1 rounded-md bg-slate-100 dark:bg-slate-900 border border-slate-200 dark:border-slate-800">
              {(['All', 'Build-Time', 'Setup Wizard'] as const).map((acq) => (
                <button
                  key={acq}
                  type="button"
                  onClick={() => setLibFilter(acq)}
                  className={`px-2.5 py-1 text-xs font-medium rounded transition-colors whitespace-nowrap shrink-0 ${
                    libFilter === acq
                      ? 'bg-white dark:bg-slate-800 text-slate-900 dark:text-slate-100 shadow-sm'
                      : 'text-slate-600 dark:text-slate-400'
                  }`}
                >
                  {acq}
                </button>
              ))}
            </div>
          </div>
        </div>

        <div className="overflow-x-auto">
          <table className="w-full text-left border-collapse text-xs">
            <thead>
              <tr className="border-b border-slate-200 dark:border-slate-800 text-slate-500 dark:text-slate-400">
                <th className="py-2.5 px-4 font-medium">Library</th>
                <th className="py-2.5 px-4 font-medium">Provisioning</th>
                <th className="py-2.5 px-4 font-medium">Subsystem</th>
                <th className="py-2.5 px-4 font-medium">Role</th>
                <th className="py-2.5 px-4 font-medium text-right">License</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-slate-100 dark:divide-slate-800/80">
              {filteredLibraries.length === 0 ? (
                <tr>
                  <td colSpan={5} className="py-8 text-center text-slate-500 dark:text-slate-400">
                    No matching libraries found.
                  </td>
                </tr>
              ) : (
                filteredLibraries.map((lib) => (
                  <tr key={lib.name} className="hover:bg-slate-50 dark:hover:bg-slate-900/40">
                    <td className="py-2.5 px-4 font-mono font-medium text-slate-900 dark:text-slate-100 whitespace-nowrap">
                      {lib.name}
                    </td>
                    <td className="py-2.5 px-4 whitespace-nowrap text-slate-600 dark:text-slate-300">
                      {lib.acquisition}
                    </td>
                    <td className="py-2.5 px-4 whitespace-nowrap text-slate-500 dark:text-slate-400 font-mono">
                      {lib.subsystem}
                    </td>
                    <td className="py-2.5 px-4 text-slate-600 dark:text-slate-300">{lib.role}</td>
                    <td className="py-2.5 px-4 text-right font-mono text-slate-500 dark:text-slate-400 whitespace-nowrap">
                      {lib.license}
                    </td>
                  </tr>
                ))
              )}
            </tbody>
          </table>
        </div>
      </div>
    </div>
  );
};
