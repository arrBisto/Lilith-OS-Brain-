import React, { useMemo, useState } from 'react';
import { SwarmMode } from '../types/lilith';

const GRIMOIRE_FORMULAS = [
  {
    domain: 'Game Physics',
    name: 'Damped Harmonic Oscillator',
    expr: 'exp(-0.25 * x) * cos(3.5 * x)',
    note: 'Semi-implicit Euler spring damper across normalized frame time.',
  },
  {
    domain: 'Astrophysics',
    name: 'Orbital Potential Well',
    expr: '-1 / sqrt(x^2 + 0.5)',
    note: 'Plummer-softened gravitational potential profile across radius r.',
  },
  {
    domain: 'Calculus',
    name: 'Gaussian Wave Packet',
    expr: 'exp(-0.4 * x^2) * sin(5 * x)',
    note: 'Localized Fourier packet routed to SymPy for symbolic transform.',
  },
];

// Safe deterministic expression evaluator (no eval / new Function)
function evaluateSafeExpr(expression: string, x: number): number | null {
  const tokens = expression
    .replace(/\s+/g, '')
    .replace(/\^/g, '**');
  try {
    let idx = 0;
    const peek = () => tokens[idx];
    const consume = () => tokens[idx++];

    const parseExpr = (): number => {
      let left = parseTerm();
      while (peek() === '+' || peek() === '-') {
        const op = consume();
        const right = parseTerm();
        left = op === '+' ? left + right : left - right;
      }
      return left;
    };

    const parseTerm = (): number => {
      let left = parsePower();
      while (peek() === '*' || peek() === '/') {
        const op = consume();
        const right = parsePower();
        left = op === '*' ? left * right : left / right;
      }
      return left;
    };

    const parsePower = (): number => {
      const base = parseUnary();
      if (tokens.slice(idx, idx + 2) === '**') {
        idx += 2;
        return Math.pow(base, parsePower());
      }
      return base;
    };

    const parseUnary = (): number => {
      if (peek() === '-') {
        consume();
        return -parseUnary();
      }
      if (peek() === '+') {
        consume();
        return parseUnary();
      }
      return parsePrimary();
    };

    const parsePrimary = (): number => {
      if (peek() === '(') {
        consume();
        const val = parseExpr();
        if (peek() === ')') consume();
        return val;
      }
      const numMatch = tokens.slice(idx).match(/^\d+(\.\d+)?/);
      if (numMatch) {
        idx += numMatch[0].length;
        return parseFloat(numMatch[0]);
      }
      const idMatch = tokens.slice(idx).match(/^[a-zA-Z_]+/);
      if (idMatch) {
        const ident = idMatch[0];
        idx += ident.length;
        if (ident === 'x') return x;
        if (ident === 'pi') return Math.PI;
        if (ident === 'e') return Math.E;
        if (peek() === '(') {
          consume();
          const arg = parseExpr();
          if (peek() === ')') consume();
          if (ident === 'sin') return Math.sin(arg);
          if (ident === 'cos') return Math.cos(arg);
          if (ident === 'tan') return Math.tan(arg);
          if (ident === 'exp') return Math.exp(arg);
          if (ident === 'sqrt') return Math.sqrt(Math.max(0, arg));
          if (ident === 'abs') return Math.abs(arg);
          if (ident === 'log') return Math.log(Math.max(1e-9, arg));
        }
      }
      throw new Error('Syntax');
    };

    const result = parseExpr();
    if (idx !== tokens.length || !Number.isFinite(result)) return null;
    return result;
  } catch {
    return null;
  }
}

export const MathsSoulSwarmPanel: React.FC = () => {
  // Maths & Physics state
  const [expr, setExpr] = useState(GRIMOIRE_FORMULAS[0].expr);
  const [probeX, setProbeX] = useState(1.25);

  // Soul Matrix & Humanization state
  const [warmth, setWarmth] = useState(0.75);
  const [decayRate, setDecayRate] = useState(0.05);
  const [mirroring, setMirroring] = useState(0.68);
  const [banter, setBanter] = useState(false);
  const [pitchShift, setPitchShift] = useState(1.04);
  const [tempoScale, setTempoScale] = useState(0.98);
  const [rawReply, setRawReply] = useState(
    'Verified the ELF relocation table. The UDS socket binds cleanly, and the thermal scheduler shifted inference to LITTLE cores.'
  );

  // Swarm & big.LITTLE state
  const [swarmMode, setSwarmMode] = useState<SwarmMode>('Hybrid');
  const [thermalThrottled, setThermalThrottled] = useState(false);

  const plotData = useMemo(() => {
    const samples: Array<{ x: number; y: number }> = [];
    for (let i = 0; i <= 80; i++) {
      const x = -6 + (12 * i) / 80;
      const y = evaluateSafeExpr(expr, x);
      if (y !== null) samples.push({ x, y });
    }
    if (samples.length < 2) return { path: '', minY: -1, maxY: 1, probeY: null as number | null };
    const ys = samples.map((s) => s.y);
    const minY = Math.min(...ys, -0.5);
    const maxY = Math.max(...ys, 0.5);
    const spanY = maxY - minY || 1;
    const pts = samples.map((s) => {
      const px = ((s.x + 6) / 12) * 560 + 20;
      const py = 180 - ((s.y - minY) / spanY) * 150;
      return `${px.toFixed(1)},${py.toFixed(1)}`;
    });
    return {
      path: `M ${pts.join(' L ')}`,
      minY,
      maxY,
      probeY: evaluateSafeExpr(expr, probeX),
    };
  }, [expr, probeX]);

  const ttsChunks = useMemo(() => {
    const withFillers = banter
      ? `Okay—look, ${rawReply.charAt(0).toLowerCase()}${rawReply.slice(1)}`
      : rawReply;
    return withFillers
      .split(/(?<=[.,;!?])\s+/)
      .map((s) => s.trim())
      .filter(Boolean);
  }, [rawReply, banter]);

  return (
    <div className="space-y-6">
      {/* Maths & Physics Engine */}
      <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-5">
        <div className="flex flex-wrap items-center justify-between gap-4">
          <div>
            <h2 className="text-lg font-semibold text-slate-900 dark:text-slate-100">
              Maths & Physics Engine (ExprTK + Grimoire SVG)
            </h2>
            <p className="text-xs text-slate-500 dark:text-slate-400">
              Fast scalar evaluation with deterministic SVG plot output for Harness rendering.
            </p>
          </div>
          <div className="flex flex-wrap gap-1.5">
            {GRIMOIRE_FORMULAS.map((f) => (
              <button
                key={f.name}
                type="button"
                onClick={() => setExpr(f.expr)}
                className="px-2.5 py-1.5 text-xs font-medium rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 whitespace-nowrap shrink-0"
              >
                {f.domain}: {f.name}
              </button>
            ))}
          </div>
        </div>

        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6 items-start">
          <div className="lg:col-span-5 space-y-4">
            <label className="block space-y-1">
              <span className="text-xs font-medium text-slate-600 dark:text-slate-400">
                Expression f(x) (supports sin, cos, exp, sqrt, abs, ^, pi)
              </span>
              <input
                type="text"
                value={expr}
                onChange={(e) => setExpr(e.target.value)}
                className="w-full px-3 py-2 text-xs font-mono rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
              />
            </label>

            <label className="block space-y-1">
              <div className="flex justify-between text-xs">
                <span className="font-medium text-slate-600 dark:text-slate-400">Scalar Probe x</span>
                <span className="font-mono tabular-nums text-slate-900 dark:text-slate-100">{probeX.toFixed(2)}</span>
              </div>
              <input
                type="range"
                min={-6}
                max={6}
                step={0.05}
                value={probeX}
                onChange={(e) => setProbeX(Number(e.target.value))}
                className="w-full accent-sky-600"
              />
            </label>

            <div className="border-t border-slate-100 dark:border-slate-800 pt-3 flex items-center justify-between text-xs">
              <span className="text-slate-500 dark:text-slate-400">ExprTK Result f({probeX.toFixed(2)})</span>
              <span className="font-mono tabular-nums font-semibold text-sky-600 dark:text-sky-400">
                {plotData.probeY !== null ? plotData.probeY.toFixed(6) : 'Syntax Error'}
              </span>
            </div>
          </div>

          <div className="lg:col-span-7 border border-slate-200 dark:border-slate-800 rounded-md bg-slate-950 p-3">
            <svg viewBox="0 0 600 200" className="w-full h-48" role="img" aria-label="Function SVG plot">
              <line x1="20" y1="105" x2="580" y2="105" stroke="#1e293b" strokeWidth="1" />
              <line x1="300" y1="15" x2="300" y2="185" stroke="#1e293b" strokeWidth="1" />
              {plotData.path && (
                <path d={plotData.path} fill="none" stroke="#38bdf8" strokeWidth="2.2" strokeLinecap="round" />
              )}
            </svg>
          </div>
        </div>
      </div>

      {/* Soul Matrix + Swarm & ARM big.LITTLE */}
      <div className="grid grid-cols-1 lg:grid-cols-2 gap-6">
        {/* Soul Matrix & Kokoro TTS */}
        <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-4">
          <div className="flex items-center justify-between">
            <div>
              <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                Soul Matrix & Streaming TTS (kokoro-82m)
              </h3>
              <p className="text-xs text-slate-500 dark:text-slate-400">
                mmap tag blending, punctuation chunking, and Rubber Band pitch/tempo control.
              </p>
            </div>
            <button
              type="button"
              onClick={() => setBanter((v) => !v)}
              className={`px-3 py-1.5 text-xs font-medium rounded border transition-colors whitespace-nowrap shrink-0 ${
                banter
                  ? 'bg-sky-600 text-white border-sky-600'
                  : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Banter: {banter ? 'On' : 'Off'}
            </button>
          </div>

          <div className="grid grid-cols-2 gap-4 text-xs">
            <label className="space-y-1">
              <div className="flex justify-between">
                <span className="text-slate-600 dark:text-slate-400">Warmth</span>
                <span className="font-mono tabular-nums">{warmth.toFixed(2)}</span>
              </div>
              <input type="range" min={0} max={1} step={0.01} value={warmth} onChange={(e) => setWarmth(Number(e.target.value))} className="w-full accent-sky-600" />
            </label>

            <label className="space-y-1">
              <div className="flex justify-between">
                <span className="text-slate-600 dark:text-slate-400">Decay / min</span>
                <span className="font-mono tabular-nums">{decayRate.toFixed(2)}</span>
              </div>
              <input type="range" min={0} max={0.25} step={0.01} value={decayRate} onChange={(e) => setDecayRate(Number(e.target.value))} className="w-full accent-sky-600" />
            </label>

            <label className="space-y-1">
              <div className="flex justify-between">
                <span className="text-slate-600 dark:text-slate-400">Mirroring</span>
                <span className="font-mono tabular-nums">{mirroring.toFixed(2)}</span>
              </div>
              <input type="range" min={0} max={1} step={0.01} value={mirroring} onChange={(e) => setMirroring(Number(e.target.value))} className="w-full accent-sky-600" />
            </label>

            <label className="space-y-1">
              <div className="flex justify-between">
                <span className="text-slate-600 dark:text-slate-400">Rubber Band Pitch / Tempo</span>
                <span className="font-mono tabular-nums">{pitchShift.toFixed(2)}x / {tempoScale.toFixed(2)}x</span>
              </div>
              <div className="flex gap-2">
                <input type="range" min={0.8} max={1.25} step={0.01} value={pitchShift} onChange={(e) => setPitchShift(Number(e.target.value))} className="w-1/2 accent-sky-600" />
                <input type="range" min={0.8} max={1.25} step={0.01} value={tempoScale} onChange={(e) => setTempoScale(Number(e.target.value))} className="w-1/2 accent-sky-600" />
              </div>
            </label>
          </div>

          <textarea
            rows={2}
            value={rawReply}
            onChange={(e) => setRawReply(e.target.value)}
            className="w-full px-3 py-2 text-xs rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
          />

          <div className="space-y-1.5">
            <div className="text-xs font-medium text-slate-500 dark:text-slate-400">
              Punctuation-Chunked kokoro-82m Queue ({ttsChunks.length} frames)
            </div>
            <div className="divide-y divide-slate-100 dark:divide-slate-800 border border-slate-200 dark:border-slate-800 rounded-md">
              {ttsChunks.map((chunk, i) => (
                <div key={i} className="px-3 py-2 text-xs font-mono text-slate-700 dark:text-slate-300 flex justify-between gap-2">
                  <span>{chunk}</span>
                  <span className="text-slate-400 tabular-nums shrink-0">#{i + 1}</span>
                </div>
              ))}
            </div>
          </div>
        </div>

        {/* Swarm Topology & ARM big.LITTLE */}
        <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-4">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <div>
              <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                Swarm Topology & ARM big.LITTLE Affinity
              </h3>
              <p className="text-xs text-slate-500 dark:text-slate-400">
                Core pinning and multi-bot execution scheduling.
              </p>
            </div>
            <button
              type="button"
              onClick={() => setThermalThrottled((v) => !v)}
              className={`px-3 py-1.5 text-xs font-medium rounded border transition-colors whitespace-nowrap shrink-0 ${
                thermalThrottled
                  ? 'bg-amber-600 text-white border-amber-600'
                  : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Thermal Override: {thermalThrottled ? 'Active' : 'Nominal'}
            </button>
          </div>

          <div className="grid grid-cols-4 gap-1 p-1 rounded-md bg-slate-100 dark:bg-slate-900 border border-slate-200 dark:border-slate-800">
            {(['Relay', 'Parallel', 'Hybrid', 'Failover'] as const).map((m) => (
              <button
                key={m}
                type="button"
                onClick={() => setSwarmMode(m)}
                className={`py-1.5 text-xs font-medium rounded transition-colors whitespace-nowrap shrink-0 ${
                  swarmMode === m
                    ? 'bg-white dark:bg-slate-800 text-slate-900 dark:text-slate-100 shadow-sm'
                    : 'text-slate-600 dark:text-slate-400'
                }`}
              >
                {m}
              </button>
            ))}
          </div>

          <div className="space-y-2 text-xs text-slate-600 dark:text-slate-300 border-b border-slate-100 dark:border-slate-800 pb-4">
            {swarmMode === 'Relay' &&
              'Sequential Offline Execution: unloads current mmap GGUF model before mapping next bot in RAM, transferring state solely via Shared Scratchpad.'}
            {swarmMode === 'Parallel' &&
              'Simultaneous Online Swarm: dispatches concurrent cpr HTTP calls using ephemeral Harness Vault keys.'}
            {swarmMode === 'Hybrid' &&
              'Hybrid Swarm: local 3B orchestrator pinned to Big cores delegates specialized subtasks to cloud APIs and Proot tools.'}
            {swarmMode === 'Failover' &&
              'Failover Swarm: automatically re-routes on HTTP timeout, rate-limit, or Loop Breaker trigger to backup local GGUF or secondary API.'}
          </div>

          <div className="space-y-2">
            <div className="text-xs font-medium text-slate-500 dark:text-slate-400">
              sched_setaffinity Core Map (8-Core ARM64)
            </div>
            <div className="grid grid-cols-4 gap-2">
              {[0, 1, 2, 3, 4, 5, 6, 7].map((cpu) => {
                const isBig = cpu >= 4;
                const role = thermalThrottled
                  ? isBig
                    ? 'Idle (Thermal)'
                    : 'Infer + BG'
                  : isBig
                  ? 'llama.cpp Infer'
                  : 'RAG / Hippocampus';
                return (
                  <div
                    key={cpu}
                    className={`p-2.5 rounded border text-xs ${
                      isBig && !thermalThrottled
                        ? 'border-sky-500/50 bg-sky-500/10 text-slate-900 dark:text-slate-100'
                        : !isBig && thermalThrottled
                        ? 'border-amber-500/50 bg-amber-500/10 text-slate-900 dark:text-slate-100'
                        : 'border-slate-200 dark:border-slate-800 bg-slate-50 dark:bg-slate-900 text-slate-600 dark:text-slate-400'
                    }`}
                  >
                    <div className="font-mono font-semibold tabular-nums">
                      CPU {cpu} · {isBig ? 'Big' : 'LITTLE'}
                    </div>
                    <div className="text-[11px] truncate mt-0.5">{role}</div>
                  </div>
                );
              })}
            </div>
          </div>
        </div>
      </div>
    </div>
  );
};
