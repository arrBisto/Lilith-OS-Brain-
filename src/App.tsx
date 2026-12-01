import { useEffect, useState } from 'react';
import {
  Cpu,
  TerminalSquare,
  FileCode2,
  Database,
  Blocks,
  Activity,
  Download,
  Sun,
  Moon,
  Menu,
  X,
} from 'lucide-react';
import { AppSection, GotchaEntry } from './types/lilith';
import { INITIAL_GOTCHAS, INITIAL_RAG_SNIPPETS, INITIAL_SCRATCHPAD } from './data/architectureData';
import { CPP_SCAFFOLD_FILES } from './data/cppScaffold';
import { buildZipBlob } from './utils/zipBuilder';
import { ArchitecturePanel } from './components/ArchitecturePanel';
import { UdsHarnessPanel } from './components/UdsHarnessPanel';
import { ScaffoldPanel } from './components/ScaffoldPanel';
import { MemoryGotchaPanel } from './components/MemoryGotchaPanel';
import { PluginsSandboxPanel } from './components/PluginsSandboxPanel';
import { MathsSoulSwarmPanel } from './components/MathsSoulSwarmPanel';

const NAV_ITEMS: Array<{ id: AppSection; label: string; icon: typeof Cpu }> = [
  { id: 'architecture', label: 'Architecture Map', icon: Cpu },
  { id: 'uds-harness', label: 'UDS Harness', icon: TerminalSquare },
  { id: 'scaffold', label: 'C++20 & Lua Scaffold', icon: FileCode2 },
  { id: 'memory', label: 'Memory & Gotchas', icon: Database },
  { id: 'plugins', label: 'Plugins & Proot', icon: Blocks },
  { id: 'labs', label: 'Maths, Soul & Swarm', icon: Activity },
];

export default function App() {
  const [activeSection, setActiveSection] = useState<AppSection>('architecture');
  const [isDark, setIsDark] = useState(true);
  const [mobileNavOpen, setMobileNavOpen] = useState(false);

  const [gotchas, setGotchas] = useState<GotchaEntry[]>(INITIAL_GOTCHAS);
  const [scratchpad, setScratchpad] = useState<string>(INITIAL_SCRATCHPAD);

  useEffect(() => {
    const root = document.documentElement;
    if (isDark) {
      root.classList.add('dark');
    } else {
      root.classList.remove('dark');
    }
  }, [isDark]);

  const handleDownloadZip = () => {
    const blob = buildZipBlob(
      CPP_SCAFFOLD_FILES.map((f) => ({
        path: `lilith-os-brain/${f.path}`,
        content: f.content,
      }))
    );
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = 'lilith-os-brain-scaffold.zip';
    a.click();
    URL.revokeObjectURL(url);
  };

  const handleRecordGotcha = (entry: Omit<GotchaEntry, 'id' | 'hits'>) => {
    setGotchas((prev) => {
      const existing = prev.find((g) => g.errorSignature === entry.errorSignature);
      if (existing) {
        return prev.map((g) => (g.id === existing.id ? { ...g, hits: g.hits + 1 } : g));
      }
      const nextId = prev.reduce((max, g) => Math.max(max, g.id), 0) + 1;
      return [{ ...entry, id: nextId, hits: 1 }, ...prev];
    });
  };

  const handleDeleteGotcha = (id: number) => {
    setGotchas((prev) => prev.filter((g) => g.id !== id));
  };

  const activeNavItem = NAV_ITEMS.find((n) => n.id === activeSection) ?? NAV_ITEMS[0];

  return (
    <div className="min-h-screen flex bg-slate-50 dark:bg-[#0B0F17] text-slate-900 dark:text-slate-100">
      {/* Desktop Sidebar */}
      <aside className="hidden lg:flex lg:flex-col w-64 shrink-0 border-r border-slate-200 dark:border-slate-800 bg-white dark:bg-[#0F1521]">
        <div className="h-14 px-5 flex items-center border-b border-slate-200 dark:border-slate-800">
          <span className="font-display text-base font-bold tracking-tight text-slate-900 dark:text-slate-100 whitespace-nowrap">
            Lilith-OS Brain
          </span>
        </div>

        <nav className="flex-1 p-3 space-y-1">
          {NAV_ITEMS.map((item) => {
            const Icon = item.icon;
            const active = activeSection === item.id;
            return (
              <button
                key={item.id}
                type="button"
                onClick={() => setActiveSection(item.id)}
                className={`w-full flex items-center gap-3 px-3 py-2.5 text-xs font-medium rounded-md transition-colors whitespace-nowrap shrink-0 ${
                  active
                    ? 'bg-sky-600 text-white'
                    : 'text-slate-600 dark:text-slate-400 hover:bg-slate-100 dark:hover:bg-slate-800/70 hover:text-slate-900 dark:hover:text-slate-100'
                }`}
              >
                <Icon className="w-4 h-4 shrink-0" />
                <span>{item.label}</span>
              </button>
            );
          })}
        </nav>

        <div className="p-4 border-t border-slate-200 dark:border-slate-800 text-xs text-slate-500 dark:text-slate-400 space-y-1">
          <div className="font-medium text-slate-700 dark:text-slate-300">Entry Contract</div>
          <div className="font-mono truncate">@lilith_brain_uds</div>
          <div className="font-mono tabular-nums">{gotchas.length} Gotcha Rules Loaded</div>
        </div>
      </aside>

      {/* Mobile Drawer */}
      {mobileNavOpen && (
        <div className="fixed inset-0 z-50 lg:hidden flex">
          <div
            className="fixed inset-0 bg-slate-950/60"
            onClick={() => setMobileNavOpen(false)}
          />
          <aside className="relative w-64 max-w-[80vw] bg-white dark:bg-[#0F1521] border-r border-slate-200 dark:border-slate-800 flex flex-col">
            <div className="h-14 px-4 flex items-center justify-between border-b border-slate-200 dark:border-slate-800">
              <span className="font-display text-base font-bold text-slate-900 dark:text-slate-100">
                Lilith-OS Brain
              </span>
              <button
                type="button"
                onClick={() => setMobileNavOpen(false)}
                className="p-1.5 rounded text-slate-500 hover:text-slate-900 dark:hover:text-slate-100"
              >
                <X className="w-4 h-4" />
              </button>
            </div>
            <nav className="p-3 space-y-1">
              {NAV_ITEMS.map((item) => {
                const Icon = item.icon;
                const active = activeSection === item.id;
                return (
                  <button
                    key={item.id}
                    type="button"
                    onClick={() => {
                      setActiveSection(item.id);
                      setMobileNavOpen(false);
                    }}
                    className={`w-full flex items-center gap-3 px-3 py-2.5 text-xs font-medium rounded-md transition-colors whitespace-nowrap ${
                      active
                        ? 'bg-sky-600 text-white'
                        : 'text-slate-600 dark:text-slate-400 hover:bg-slate-100 dark:hover:bg-slate-800/70'
                    }`}
                  >
                    <Icon className="w-4 h-4 shrink-0" />
                    <span>{item.label}</span>
                  </button>
                );
              })}
            </nav>
          </aside>
        </div>
      )}

      {/* Main Content Shell */}
      <div className="flex-1 min-w-0 flex flex-col">
        {/* Top Bar (Strict Breadcrumb + Primary Action Contract) */}
        <header className="h-14 px-4 sm:px-6 border-b border-slate-200 dark:border-slate-800 bg-white dark:bg-[#0F1521] flex items-center justify-between gap-4 shrink-0">
          <div className="flex items-center gap-3 min-w-0">
            <button
              type="button"
              onClick={() => setMobileNavOpen(true)}
              className="lg:hidden p-2 -ml-1 rounded-md text-slate-600 dark:text-slate-300 hover:bg-slate-100 dark:hover:bg-slate-800"
              aria-label="Open navigation"
            >
              <Menu className="w-4 h-4" />
            </button>
            <div className="flex items-center gap-2 text-xs sm:text-sm truncate">
              <span className="text-slate-500 dark:text-slate-400 whitespace-nowrap">Lilith-OS Brain</span>
              <span className="text-slate-400">/</span>
              <span className="font-medium text-slate-900 dark:text-slate-100 truncate">
                {activeNavItem.label}
              </span>
            </div>
          </div>

          <div className="flex items-center gap-2 shrink-0">
            <button
              type="button"
              onClick={() => setIsDark((d) => !d)}
              className="p-2 rounded-md border border-slate-200 dark:border-slate-700 text-slate-600 dark:text-slate-300 hover:bg-slate-100 dark:hover:bg-slate-800 transition-colors"
              aria-label="Toggle color theme"
            >
              {isDark ? <Sun className="w-4 h-4" /> : <Moon className="w-4 h-4" />}
            </button>

            <button
              type="button"
              onClick={handleDownloadZip}
              className="flex items-center gap-2 px-3.5 py-2 text-xs font-semibold rounded-md bg-slate-900 dark:bg-sky-600 hover:bg-slate-800 dark:hover:bg-sky-700 text-white transition-colors whitespace-nowrap shrink-0"
            >
              <Download className="w-3.5 h-3.5" />
              <span className="hidden sm:inline">Export C++ Scaffold</span>
              <span className="sm:hidden">Export</span>
            </button>
          </div>
        </header>

        {/* Active Workspace Viewport */}
        <main className="flex-1 p-4 sm:p-6 max-w-[1440px] w-full mx-auto">
          {activeSection === 'architecture' && (
            <ArchitecturePanel onNavigate={setActiveSection} />
          )}
          {activeSection === 'uds-harness' && (
            <UdsHarnessPanel
              gotchas={gotchas}
              ragSnippets={INITIAL_RAG_SNIPPETS}
              scratchpad={scratchpad}
              onUpdateScratchpad={setScratchpad}
              onRecordGotcha={handleRecordGotcha}
            />
          )}
          {activeSection === 'scaffold' && (
            <ScaffoldPanel onDownloadZip={handleDownloadZip} />
          )}
          {activeSection === 'memory' && (
            <MemoryGotchaPanel
              gotchas={gotchas}
              ragSnippets={INITIAL_RAG_SNIPPETS}
              scratchpad={scratchpad}
              onUpdateScratchpad={setScratchpad}
              onAddGotcha={handleRecordGotcha}
              onDeleteGotcha={handleDeleteGotcha}
            />
          )}
          {activeSection === 'plugins' && <PluginsSandboxPanel />}
          {activeSection === 'labs' && <MathsSoulSwarmPanel />}
        </main>
      </div>
    </div>
  );
}
