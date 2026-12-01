import React, { useMemo, useState } from 'react';
import { GotchaEntry, RagSnippet } from '../types/lilith';
import {
  assessSleepConsolidationGate,
  MemoryRouteDecision,
  routeSpokenMemory,
} from '../data/soulSpectrumData';
import { Plus, Search, Trash2 } from 'lucide-react';

interface RoutedMemoryEntry {
  id: number;
  tier: MemoryRouteDecision['tier'];
  category: string;
  slotKey: string;
  ackPolicy: MemoryRouteDecision['ackPolicy'];
  salience: number;
  fact: string;
  archived?: boolean;
}

const SAMPLE_SPOKEN_UTTERANCES = [
  'Remember that my dog’s name is Nova and I prefer dark-roast espresso',
  'Had a rough shift today, we joked about segfault coffee being the new patch',
  'Grabbing lunch right now, back at my desk in ten minutes',
  'Actually I switched from espresso to iced matcha now',
];

const INITIAL_MEMORIES: RoutedMemoryEntry[] = [
  {
    id: 1,
    tier: 'Short-Term RAM',
    category: 'Transient',
    slotKey: 'general',
    ackPolicy: 'Silent Capture',
    salience: 0.34,
    fact: 'Currently testing ARM64 ELF binary symbols in Proot sandbox',
  },
  {
    id: 2,
    tier: 'Hippocampus (zstd)',
    category: 'Episodic / Inside Joke',
    slotKey: 'general',
    ackPolicy: 'Silent Capture',
    salience: 0.74,
    fact: 'Inside joke: segfault coffee cured the 2 AM linker bug',
  },
  {
    id: 3,
    tier: 'Long-Term (SQLite + RAG)',
    category: 'Fact / Preference',
    slotKey: 'beverage',
    ackPolicy: 'Silent Capture',
    salience: 0.88,
    fact: 'Prefers dark-roast espresso while coding',
  },
  {
    id: 4,
    tier: 'Long-Term (SQLite + RAG)',
    category: 'Fact / Preference',
    slotKey: 'general',
    ackPolicy: 'Explicit Casual Ack',
    salience: 0.96,
    fact: 'Separate Brain and Agentic Harness repos synced via UDS NDJSON',
  },
];

interface MemoryGotchaPanelProps {
  gotchas: GotchaEntry[];
  ragSnippets: RagSnippet[];
  scratchpad: string;
  onUpdateScratchpad: (text: string) => void;
  onAddGotcha: (entry: Omit<GotchaEntry, 'id' | 'hits'>) => void;
  onDeleteGotcha: (id: number) => void;
}

export const MemoryGotchaPanel: React.FC<MemoryGotchaPanelProps> = ({
  gotchas,
  ragSnippets,
  scratchpad,
  onUpdateScratchpad,
  onAddGotcha,
  onDeleteGotcha,
}) => {
  const [searchQuery, setSearchQuery] = useState('');
  const [severityFilter, setSeverityFilter] = useState<'ALL' | 'LOW' | 'MEDIUM' | 'HIGH' | 'CRITICAL'>('ALL');
  const [ragQuery, setRagQuery] = useState('proot kali arm64');
  const [showAddForm, setShowAddForm] = useState(false);

  const [newTitle, setNewTitle] = useState('');
  const [newSignature, setNewSignature] = useState('');
  const [newRootCause, setNewRootCause] = useState('');
  const [newMitigation, setNewMitigation] = useState('');
  const [newSeverity, setNewSeverity] = useState<'LOW' | 'MEDIUM' | 'HIGH' | 'CRITICAL'>('HIGH');

  const [spokenUtterance, setSpokenUtterance] = useState(SAMPLE_SPOKEN_UTTERANCES[0]);
  const [memories, setMemories] = useState<RoutedMemoryEntry[]>(INITIAL_MEMORIES);

  // Idle Sleep Consolidation LMK-Safe Gate state
  const [harnessBuilding, setHarnessBuilding] = useState(false);
  const [activeInferTasks, setActiveInferTasks] = useState(0);
  const [thermalThrottled, setThermalThrottled] = useState(false);
  const [memAvailableMb, setMemAvailableMb] = useState(1180);
  const [lastSleepSummary, setLastSleepSummary] = useState<string>(
    'Standby: waits 30s idle + HARNESS_ACTIVITY building=false + MemAvailable >= 600 MB.'
  );

  const liveRoutePreview = useMemo(() => routeSpokenMemory(spokenUtterance), [spokenUtterance]);
  const sleepGate = useMemo(
    () =>
      assessSleepConsolidationGate({
        harnessBuilding,
        activeInferTasks,
        memAvailableMb,
        thermalThrottled,
      }),
    [harnessBuilding, activeInferTasks, memAvailableMb, thermalThrottled]
  );

  const handleCommitSpokenMemory = (e: React.FormEvent) => {
    e.preventDefault();
    if (!spokenUtterance.trim()) return;
    const decision = routeSpokenMemory(spokenUtterance);
    const shouldSupersede =
      decision.isCorrection ||
      (decision.slotKey !== 'general' && decision.tier === 'Long-Term (SQLite + RAG)');

    setMemories((prev) => {
      const updated = prev.map((m) =>
        shouldSupersede && !m.archived && m.slotKey === decision.slotKey
          ? { ...m, archived: true }
          : m
      );
      return [
        {
          id: Date.now(),
          tier: decision.tier,
          category: decision.category,
          slotKey: decision.slotKey,
          ackPolicy: decision.ackPolicy,
          salience: decision.salience,
          fact: decision.extractedFact,
        },
        ...updated,
      ];
    });
    setSpokenUtterance('');
  };

  const handleRunSleepConsolidation = () => {
    if (!sleepGate.allowed) return;
    let promoted = 0;
    let pruned = 0;
    setMemories((prev) => {
      const next: RoutedMemoryEntry[] = [];
      for (const m of prev) {
        if (m.archived) {
          pruned += 1;
          continue;
        }
        if (m.tier === 'Hippocampus (zstd)' && m.salience >= 0.7) {
          promoted += 1;
          next.push({
            ...m,
            tier: 'Long-Term (SQLite + RAG)',
            category: 'Consolidated Episode',
            salience: Math.max(m.salience, 0.9),
          });
        } else {
          next.push(m);
        }
      }
      return next;
    });
    setLastSleepSummary(
      `LITTLE cores pass complete (<4 MB RSS): promoted ${promoted} episode(s), pruned ${pruned} archived row(s).`
    );
  };

  const handlePromoteToLongTerm = (id: number) => {
    setMemories((prev) =>
      prev.map((m) =>
        m.id === id ? { ...m, tier: 'Long-Term (SQLite + RAG)', category: 'Consolidated Episode', salience: 0.92 } : m
      )
    );
  };

  const handleDeleteMemory = (id: number) => {
    setMemories((prev) => prev.filter((m) => m.id !== id));
  };

  const filteredGotchas = useMemo(() => {
    const q = searchQuery.trim().toLowerCase();
    return gotchas.filter((g) => {
      const sevOk = severityFilter === 'ALL' || g.severity === severityFilter;
      const qOk =
        !q ||
        g.title.toLowerCase().includes(q) ||
        g.errorSignature.toLowerCase().includes(q) ||
        g.mitigationRule.toLowerCase().includes(q);
      return sevOk && qOk;
    });
  }, [gotchas, searchQuery, severityFilter]);

  const rankedRag = useMemo(() => {
    const terms = ragQuery
      .toLowerCase()
      .split(/\s+/)
      .filter(Boolean);
    return ragSnippets
      .map((item) => {
        const hay = `${item.domain} ${item.source} ${item.text}`.toLowerCase();
        const lexicalHits = terms.reduce((acc, t) => (hay.includes(t) ? acc + 0.09 : acc), 0);
        const computedScore = Math.min(0.99, item.score * 0.85 + lexicalHits);
        return { ...item, computedScore };
      })
      .sort((a, b) => b.computedScore - a.computedScore);
  }, [ragSnippets, ragQuery]);

  const handleCreateGotcha = (e: React.FormEvent) => {
    e.preventDefault();
    if (!newTitle.trim() || !newSignature.trim() || !newMitigation.trim()) return;
    onAddGotcha({
      title: newTitle.trim(),
      errorSignature: newSignature.trim(),
      rootCause: newRootCause.trim() || 'Captured via Universal Gotcha List interceptor',
      mitigationRule: newMitigation.trim(),
      severity: newSeverity,
    });
    setNewTitle('');
    setNewSignature('');
    setNewRootCause('');
    setNewMitigation('');
    setShowAddForm(false);
  };

  return (
    <div className="space-y-6">
      {/* Biological Memory Pipeline Strip */}
      <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-4">
        <div>
          <h2 className="text-lg font-semibold text-slate-900 dark:text-slate-100">
            Biological Memory & Self-Improvement
          </h2>
          <p className="text-xs text-slate-500 dark:text-slate-400">
            Live memory state synced directly into every outbound INFER_REQUEST packet.
          </p>
        </div>

        <div className="grid grid-cols-1 md:grid-cols-3 gap-4 pt-2 border-t border-slate-100 dark:border-slate-800">
          <div className="space-y-1">
            <div className="text-xs font-medium text-slate-500 dark:text-slate-400">01. Short-Term Context</div>
            <div className="text-sm font-semibold text-slate-900 dark:text-slate-100">KV Prefix Cache</div>
            <p className="text-xs text-slate-600 dark:text-slate-400">
              Active token window stored mathematically in mimalloc-backed llama.cpp KV buffers.
            </p>
          </div>
          <div className="space-y-1">
            <div className="text-xs font-medium text-slate-500 dark:text-slate-400">02. Hippocampus</div>
            <div className="text-sm font-semibold text-slate-900 dark:text-slate-100">zstd Summarizer</div>
            <p className="text-xs text-slate-600 dark:text-slate-400">
              Compresses evicted turns before committing episodic summaries to persistent storage.
            </p>
          </div>
          <div className="space-y-1">
            <div className="text-xs font-medium text-slate-500 dark:text-slate-400">03. Long-Term & KV</div>
            <div className="text-sm font-semibold text-slate-900 dark:text-slate-100">SQLite + LMDB</div>
            <p className="text-xs text-slate-600 dark:text-slate-400">
              SQLite holds episodes and Gotchas; memory-mapped LMDB serves sub-ms Soul and rule lookups.
            </p>
          </div>
        </div>
      </div>

      {/* Spoken Memory Router (Short-Term / Hippocampus / Long-Term) */}
      <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-4">
        <div className="flex flex-wrap items-start justify-between gap-3">
          <div>
            <h3 className="text-base font-semibold text-slate-900 dark:text-slate-100">
              Spoken Memory Router (Auto & Explicit Voice Capture)
            </h3>
            <p className="text-xs text-slate-500 dark:text-slate-400">
              RE2 cues and silent [MEM:TIER] directives strip internal tags before TTS and route facts to KV, Hippocampus zstd, or SQLite + RAG.
            </p>
          </div>
          <div className="flex flex-wrap gap-1.5">
            {SAMPLE_SPOKEN_UTTERANCES.map((sample, idx) => (
              <button
                key={idx}
                type="button"
                onClick={() => setSpokenUtterance(sample)}
                className="px-2.5 py-1 text-xs rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 whitespace-nowrap shrink-0"
              >
                Sample {idx + 1}
              </button>
            ))}
          </div>
        </div>

        <form onSubmit={handleCommitSpokenMemory} className="flex flex-col sm:flex-row gap-2">
          <input
            type="text"
            value={spokenUtterance}
            onChange={(e) => setSpokenUtterance(e.target.value)}
            placeholder="Speak or type something to test automatic tier routing..."
            className="flex-1 px-3 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
          />
          <button
            type="submit"
            disabled={!spokenUtterance.trim()}
            className="px-4 py-2 text-xs font-medium rounded-md bg-sky-600 hover:bg-sky-700 disabled:opacity-40 text-white whitespace-nowrap shrink-0"
          >
            Route Spoken Turn
          </button>
        </form>

        {spokenUtterance.trim() && (
          <div className="p-3 rounded-md bg-slate-950 border border-slate-800 text-xs space-y-1">
            <div className="flex flex-wrap items-center justify-between gap-2 font-mono">
              <span className="text-sky-400">
                Target Tier: {liveRoutePreview.tier} · {liveRoutePreview.category} · slot={liveRoutePreview.slotKey}
              </span>
              <span className="text-slate-400 tabular-nums">
                {liveRoutePreview.ackPolicy} · Salience {liveRoutePreview.salience.toFixed(2)}
              </span>
            </div>
            <div className="font-mono text-slate-200">
              Extracted Fact: {liveRoutePreview.extractedFact}
            </div>
            <div className="text-[11px] text-slate-400">{liveRoutePreview.reason}</div>
          </div>
        )}

        {/* Idle Sleep Consolidation Guard (LMK-Safe · LITTLE Cores) */}
        <div className="p-3.5 rounded-md border border-slate-200 dark:border-slate-800 bg-slate-50 dark:bg-slate-900/50 space-y-3">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <div>
              <div className="text-xs font-semibold text-slate-900 dark:text-slate-100">
                Idle Sleep Consolidation Guard (LMK-Safe · ARM LITTLE Cores)
              </div>
              <div className="text-[11px] text-slate-500 dark:text-slate-400">
                {sleepGate.blockerReason}
              </div>
            </div>
            <button
              type="button"
              onClick={handleRunSleepConsolidation}
              disabled={!sleepGate.allowed}
              className="px-3 py-1.5 text-xs font-medium rounded-md bg-sky-600 hover:bg-sky-700 disabled:opacity-40 disabled:cursor-not-allowed text-white whitespace-nowrap shrink-0"
            >
              Run Idle Sleep Pass
            </button>
          </div>

          <div className="flex flex-wrap items-center gap-2 text-xs">
            <button
              type="button"
              onClick={() => setHarnessBuilding((v) => !v)}
              className={`px-2.5 py-1 rounded border transition-colors whitespace-nowrap shrink-0 ${
                harnessBuilding
                  ? 'bg-amber-600 text-white border-amber-600'
                  : 'bg-white dark:bg-slate-950 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Harness Building: {harnessBuilding ? 'Yes (Blocked)' : 'Idle'}
            </button>
            <button
              type="button"
              onClick={() => setActiveInferTasks((n) => (n === 0 ? 1 : 0))}
              className={`px-2.5 py-1 rounded border transition-colors whitespace-nowrap shrink-0 ${
                activeInferTasks > 0
                  ? 'bg-amber-600 text-white border-amber-600'
                  : 'bg-white dark:bg-slate-950 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Brain Tasks: {activeInferTasks}
            </button>
            <button
              type="button"
              onClick={() => setThermalThrottled((v) => !v)}
              className={`px-2.5 py-1 rounded border transition-colors whitespace-nowrap shrink-0 ${
                thermalThrottled
                  ? 'bg-rose-600 text-white border-rose-600'
                  : 'bg-white dark:bg-slate-950 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Thermal: {thermalThrottled ? 'Throttled' : 'Nominal'}
            </button>
            <label className="flex items-center gap-2 px-2.5 py-1 rounded border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-950">
              <span className="text-slate-500 dark:text-slate-400 whitespace-nowrap">MemAvailable:</span>
              <input
                type="range"
                min={300}
                max={2048}
                step={50}
                value={memAvailableMb}
                onChange={(e) => setMemAvailableMb(Number(e.target.value))}
                className="w-24 accent-sky-600"
              />
              <span
                className={`font-mono tabular-nums font-medium ${
                  memAvailableMb < 600 ? 'text-rose-500' : 'text-sky-600 dark:text-sky-400'
                }`}
              >
                {memAvailableMb} MB
              </span>
            </label>
          </div>
          <div className="text-[11px] font-mono text-slate-500 dark:text-slate-400">
            {`Gate: ${sleepGate.coreAffinity} · Max RSS ${sleepGate.ramBudgetMb} MB · ${lastSleepSummary}`}
          </div>
        </div>

        <div className="grid grid-cols-1 lg:grid-cols-3 gap-4 pt-1">
          {(['Short-Term RAM', 'Hippocampus (zstd)', 'Long-Term (SQLite + RAG)'] as const).map((tier) => {
            const bucket = memories.filter((m) => m.tier === tier);
            return (
              <div
                key={tier}
                className="border border-slate-200 dark:border-slate-800 rounded-md overflow-hidden flex flex-col"
              >
                <div className="px-3 py-2 bg-slate-50 dark:bg-slate-900/70 border-b border-slate-200 dark:border-slate-800 flex items-center justify-between text-xs">
                  <span className="font-semibold text-slate-900 dark:text-slate-100">{tier}</span>
                  <span className="font-mono tabular-nums text-slate-500">{bucket.length}</span>
                </div>
                <div className="divide-y divide-slate-100 dark:divide-slate-800 flex-1">
                  {bucket.length === 0 ? (
                    <div className="p-4 text-xs text-slate-500 dark:text-slate-400 text-center">No entries yet.</div>
                  ) : (
                    bucket.map((m) => (
                      <div key={m.id} className={`p-3 text-xs space-y-1.5 ${m.archived ? 'opacity-50' : ''}`}>
                        <div className="flex items-center justify-between gap-2 text-[11px] font-mono text-slate-500">
                          <span>
                            {m.archived ? 'Superseded (archived=1)' : m.category} · {m.slotKey}
                          </span>
                          <span className="tabular-nums">sal {m.salience.toFixed(2)}</span>
                        </div>
                        <p
                          className={`text-slate-800 dark:text-slate-200 break-words ${
                            m.archived ? 'line-through' : ''
                          }`}
                        >
                          {m.fact}
                        </p>
                        <div className="flex items-center justify-between gap-2 pt-0.5">
                          <span className="text-[10px] font-mono text-slate-400">{m.ackPolicy}</span>
                          <div className="flex items-center gap-2">
                            {tier === 'Hippocampus (zstd)' && !m.archived && (
                              <button
                                type="button"
                                onClick={() => handlePromoteToLongTerm(m.id)}
                                className="text-[11px] text-sky-600 dark:text-sky-400 hover:underline whitespace-nowrap"
                              >
                                Consolidate to Long-Term
                              </button>
                            )}
                            <button
                              type="button"
                              onClick={() => handleDeleteMemory(m.id)}
                              className="p-1 text-slate-400 hover:text-rose-500 transition-colors"
                              title="Delete memory entry"
                            >
                              <Trash2 className="w-3 h-3" />
                            </button>
                          </div>
                        </div>
                      </div>
                    ))
                  )}
                </div>
              </div>
            );
          })}
        </div>
      </div>

      {/* Universal Gotcha List */}
      <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] overflow-hidden">
        <div className="p-5 flex flex-wrap items-center justify-between gap-4 border-b border-slate-200 dark:border-slate-800">
          <div>
            <h3 className="text-base font-semibold text-slate-900 dark:text-slate-100">
              Universal Gotcha List ({gotchas.length})
            </h3>
            <p className="text-xs text-slate-500 dark:text-slate-400">
              Error interceptor rules injected into Directive Engine prompts and Loop Breaker checks.
            </p>
          </div>

          <div className="flex flex-wrap items-center gap-2">
            <div className="relative">
              <Search className="w-3.5 h-3.5 text-slate-400 absolute left-3 top-1/2 -translate-y-1/2" />
              <input
                type="text"
                value={searchQuery}
                onChange={(e) => setSearchQuery(e.target.value)}
                placeholder="Search error signature..."
                className="pl-8 pr-3 py-1.5 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              />
            </div>

            <select
              value={severityFilter}
              onChange={(e) => setSeverityFilter(e.target.value as typeof severityFilter)}
              className="px-2.5 py-1.5 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
            >
              <option value="ALL">All Severities</option>
              <option value="CRITICAL">CRITICAL</option>
              <option value="HIGH">HIGH</option>
              <option value="MEDIUM">MEDIUM</option>
              <option value="LOW">LOW</option>
            </select>

            <button
              type="button"
              onClick={() => setShowAddForm((v) => !v)}
              className="flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium rounded-md bg-sky-600 hover:bg-sky-700 text-white whitespace-nowrap shrink-0"
            >
              <Plus className="w-3.5 h-3.5" />
              <span>Record Gotcha</span>
            </button>
          </div>
        </div>

        {showAddForm && (
          <form onSubmit={handleCreateGotcha} className="p-5 bg-slate-50 dark:bg-slate-900/50 border-b border-slate-200 dark:border-slate-800 space-y-3">
            <div className="grid grid-cols-1 md:grid-cols-3 gap-3">
              <input
                type="text"
                required
                value={newTitle}
                onChange={(e) => setNewTitle(e.target.value)}
                placeholder="Gotcha title (e.g., Oboe AAudio underrun)"
                className="px-3 py-2 text-xs rounded border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-950 text-slate-900 dark:text-slate-100"
              />
              <input
                type="text"
                required
                value={newSignature}
                onChange={(e) => setNewSignature(e.target.value)}
                placeholder="RE2 error signature"
                className="px-3 py-2 text-xs font-mono rounded border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-950 text-slate-900 dark:text-slate-100"
              />
              <select
                value={newSeverity}
                onChange={(e) => setNewSeverity(e.target.value as typeof newSeverity)}
                className="px-3 py-2 text-xs rounded border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-950 text-slate-900 dark:text-slate-100"
              >
                <option value="CRITICAL">CRITICAL</option>
                <option value="HIGH">HIGH</option>
                <option value="MEDIUM">MEDIUM</option>
                <option value="LOW">LOW</option>
              </select>
            </div>
            <div className="grid grid-cols-1 md:grid-cols-2 gap-3">
              <input
                type="text"
                value={newRootCause}
                onChange={(e) => setNewRootCause(e.target.value)}
                placeholder="Root cause analysis"
                className="px-3 py-2 text-xs rounded border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-950 text-slate-900 dark:text-slate-100"
              />
              <input
                type="text"
                required
                value={newMitigation}
                onChange={(e) => setNewMitigation(e.target.value)}
                placeholder="Mitigation rule injected on retry"
                className="px-3 py-2 text-xs rounded border border-slate-200 dark:border-slate-700 bg-white dark:bg-slate-950 text-slate-900 dark:text-slate-100"
              />
            </div>
            <div className="flex justify-end gap-2">
              <button
                type="button"
                onClick={() => setShowAddForm(false)}
                className="px-3 py-1.5 text-xs rounded border border-slate-200 dark:border-slate-700 text-slate-600 dark:text-slate-300"
              >
                Cancel
              </button>
              <button
                type="submit"
                className="px-4 py-1.5 text-xs font-medium rounded bg-sky-600 hover:bg-sky-700 text-white"
              >
                Save to Gotcha List
              </button>
            </div>
          </form>
        )}

        <div className="divide-y divide-slate-100 dark:divide-slate-800">
          {filteredGotchas.length === 0 ? (
            <div className="p-8 text-center text-xs text-slate-500 dark:text-slate-400">
              No Gotcha entries match the current filter.
            </div>
          ) : (
            filteredGotchas.map((g) => (
              <div key={g.id} className="p-4 flex items-start justify-between gap-4 hover:bg-slate-50 dark:hover:bg-slate-900/40">
                <div className="space-y-1.5 min-w-0 flex-1">
                  <div className="flex flex-wrap items-center gap-2 text-xs">
                    <span className="font-semibold text-slate-900 dark:text-slate-100">{g.title}</span>
                    <span className="text-slate-400">·</span>
                    <span
                      className={`font-mono font-semibold ${
                        g.severity === 'CRITICAL'
                          ? 'text-rose-600 dark:text-rose-400'
                          : g.severity === 'HIGH'
                          ? 'text-amber-600 dark:text-amber-400'
                          : 'text-slate-600 dark:text-slate-400'
                      }`}
                    >
                      {g.severity}
                    </span>
                    <span className="text-slate-400">·</span>
                    <span className="font-mono tabular-nums text-slate-500 dark:text-slate-400">
                      {g.hits} interceptions
                    </span>
                  </div>
                  <div className="text-xs font-mono text-rose-600 dark:text-rose-400 truncate">
                    Signature: {g.errorSignature}
                  </div>
                  <p className="text-xs text-slate-600 dark:text-slate-400">
                    Mitigation: {g.mitigationRule}
                  </p>
                </div>
                <button
                  type="button"
                  onClick={() => onDeleteGotcha(g.id)}
                  className="p-1.5 rounded text-slate-400 hover:text-rose-500 transition-colors shrink-0"
                  title="Remove Gotcha"
                >
                  <Trash2 className="w-3.5 h-3.5" />
                </button>
              </div>
            ))
          )}
        </div>
      </div>

      {/* Hybrid RAG + Shared Scratchpad */}
      <div className="grid grid-cols-1 lg:grid-cols-2 gap-6">
        {/* Local Hybrid RAG */}
        <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-4">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <div>
              <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                Local RAG Engine (all-MiniLM-L6-v2 Q8_0)
              </h3>
              <p className="text-xs text-slate-500 dark:text-slate-400">
                Hybrid Eigen cosine similarity + lexical overlap ranking.
              </p>
            </div>
          </div>

          <input
            type="text"
            value={ragQuery}
            onChange={(e) => setRagQuery(e.target.value)}
            placeholder="Query local vector index..."
            className="w-full px-3 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
          />

          <div className="divide-y divide-slate-100 dark:divide-slate-800 border border-slate-200 dark:border-slate-800 rounded-md">
            {rankedRag.map((item) => (
              <div key={item.id} className="p-3 space-y-1">
                <div className="flex items-center justify-between text-xs">
                  <span className="font-medium text-slate-900 dark:text-slate-100">
                    {item.domain} · <span className="font-mono text-slate-500">{item.source}</span>
                  </span>
                  <span className="font-mono tabular-nums text-sky-600 dark:text-sky-400 font-semibold">
                    {item.computedScore.toFixed(3)}
                  </span>
                </div>
                <p className="text-xs text-slate-600 dark:text-slate-400">{item.text}</p>
              </div>
            ))}
          </div>
        </div>

        {/* Shared Scratchpad Blackboard */}
        <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-3">
          <div>
            <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
              Shared Scratchpad Blackboard
            </h3>
            <p className="text-xs text-slate-500 dark:text-slate-400">
              Multi-bot coordination state without bloating LLM context. Updated automatically by SCRATCHPAD_UPDATE.
            </p>
          </div>
          <textarea
            rows={12}
            value={scratchpad}
            onChange={(e) => onUpdateScratchpad(e.target.value)}
            className="w-full p-3.5 text-xs font-mono rounded-md border border-slate-200 dark:border-slate-700 bg-slate-950 text-slate-100 leading-relaxed focus:outline-none focus:ring-2 focus:ring-sky-500"
          />
        </div>
      </div>
    </div>
  );
};
