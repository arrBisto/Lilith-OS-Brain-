import React, { useMemo, useState } from 'react';
import { SwarmMode } from '../types/lilith';
import {
  AffectVector,
  applyExponentialDecay,
  blendTopEmotions,
  detectUserMoodAndShift,
  EMOTION_SPECTRUM,
  humanizeAndChunkText,
  PERSONALITY_PRESETS,
  UserMood,
  WIT_MODES,
  WitMode,
} from '../data/soulSpectrumData';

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

function evaluateSafeExpr(expression: string, x: number): number | null {
  const tokens = expression.replace(/\s+/g, '').replace(/\^/g, '**');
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

  // Full-Spectrum Soul Matrix & Avatar Voice Engine state
  const [presetId, setPresetId] = useState<string>(PERSONALITY_PRESETS[8].id);
  const [affect, setAffect] = useState<AffectVector>(PERSONALITY_PRESETS[8].baseline);
  const [banter, setBanter] = useState<boolean>(PERSONALITY_PRESETS[8].defaultBanter);
  const [witMode, setWitMode] = useState<WitMode>(PERSONALITY_PRESETS[8].defaultWit);
  const [harnessContext, setHarnessContext] = useState<'avatar_chat' | 'coding_locked'>('avatar_chat');
  const [detectedUserMood, setDetectedUserMood] = useState<{ mood: UserMood; cue: string }>({
    mood: 'Neutral',
    cue: 'conversational baseline',
  });
  const [voiceAvatarMode, setVoiceAvatarMode] = useState<boolean>(true);
  const [bargeInActive, setBargeInActive] = useState<boolean>(false);
  const [failureSuppressed, setFailureSuppressed] = useState<boolean>(false);
  const [familyFilter, setFamilyFilter] = useState<string>('All');
  const [rawReply, setRawReply] = useState<string>(
    '[laugh] Damn, you actually pulled off that clean pointer pass on the first try? Look at you go... [chuckle] Alright, keep talking dirty in C++ like that and I might break character. [MEM:LONG]Prefers unfiltered casual banter in Avatar TTS tab[/MEM]\n```cpp\nctx_params.type_k = GGML_TYPE_Q8_0;\n```'
  );

  // Swarm & big.LITTLE state
  const [swarmMode, setSwarmMode] = useState<SwarmMode>('Hybrid');
  const [thermalThrottled, setThermalThrottled] = useState(false);

  const activePreset = PERSONALITY_PRESETS.find((p) => p.id === presetId) ?? PERSONALITY_PRESETS[0];
  const activeWitMeta = WIT_MODES.find((w) => w.id === witMode) ?? WIT_MODES[0];

  const handleSelectPreset = (id: string) => {
    const found = PERSONALITY_PRESETS.find((p) => p.id === id);
    if (!found) return;
    setPresetId(found.id);
    setAffect(found.baseline);
    setBanter(found.defaultBanter);
    setWitMode(found.defaultWit);
  };

  const handleWhisperMirror = (kind: 'calm' | 'fast-debug' | 'warm') => {
    const g = activePreset.mirrorGain;
    if (kind === 'fast-debug') {
      setAffect((prev) => ({
        ...prev,
        arousal: Math.min(1, prev.arousal + g * 0.25),
        focus: Math.min(1, prev.focus + g * 0.35),
        playfulness: prev.playfulness * 0.65,
      }));
    } else if (kind === 'warm') {
      setAffect((prev) => ({
        ...prev,
        valence: Math.min(1, prev.valence + g * 0.28),
        affection: Math.min(1, prev.affection + g * 0.28),
        playfulness: Math.min(1, prev.playfulness + g * 0.20),
      }));
    } else {
      setAffect((prev) => ({
        ...prev,
        arousal: Math.max(0, prev.arousal - g * 0.25),
        focus: Math.min(1, prev.focus + 0.10),
      }));
    }
  };

  const handleTopicOrTimeDrift = (
    kind: 'happy' | 'sad' | 'joking' | 'angry' | 'flirty' | 'late-night'
  ) => {
    if (kind === 'late-night') {
      setAffect((prev) => ({
        ...prev,
        arousal: Math.max(0, prev.arousal - 0.14),
        affection: Math.min(1, prev.affection + 0.12),
      }));
      return;
    }
    const samplePhrases: Record<Exclude<typeof kind, 'late-night'>, string> = {
      happy: "I'm so hyped, everything nailed it today, let's go!",
      sad: 'Rough day, feeling exhausted and down tonight.',
      joking: 'Haha lmao hit me with a dark joke or dirty pun',
      angry: 'Wtf this broken bullshit is pissing me off',
      flirty: 'Hey gorgeous, feeling naughty tonight—tease me ;)',
    };
    const res = detectUserMoodAndShift(samplePhrases[kind], affect);
    setAffect(res.nextState);
    setDetectedUserMood({ mood: res.mood, cue: res.cue });
  };

  const handleToggleBargeIn = () => {
    setBargeInActive((prev) => {
      const next = !prev;
      if (next) {
        setAffect((cur) => ({
          ...cur,
          arousal: Math.min(1, cur.arousal + 0.18),
          dominance: Math.max(0, cur.dominance - 0.08),
        }));
      }
      return next;
    });
  };

  const effectiveTaskLocked = harnessContext === 'coding_locked' || failureSuppressed;
  const effectiveBanter = harnessContext === 'avatar_chat' ? !failureSuppressed : banter && !effectiveTaskLocked;

  const { matches: topMatches } = useMemo(
    () => blendTopEmotions(affect, effectiveBanter, effectiveTaskLocked, 3),
    [affect, effectiveBanter, effectiveTaskLocked]
  );

  const injaSoulLine = useMemo(() => {
    return (
      topMatches.map((m) => `${Math.round(m.weight * 100)}% ${m.emotion.label}`).join(' + ') +
      (topMatches[0] ? ` (${topMatches[0].emotion.cue})` : '')
    );
  }, [topMatches]);

  const ttsChunks = useMemo(
    () => humanizeAndChunkText(rawReply, topMatches, effectiveBanter, effectiveTaskLocked, witMode),
    [rawReply, topMatches, effectiveBanter, effectiveTaskLocked, witMode]
  );

  const visibleEmotions = useMemo(() => {
    if (familyFilter === 'All') return EMOTION_SPECTRUM;
    return EMOTION_SPECTRUM.filter((e) => e.family === familyFilter);
  }, [familyFilter]);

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

  return (
    <div className="space-y-6">
      {/* Full-Spectrum Soul Matrix & Personality Engine */}
      <div className="border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-5">
        <div className="flex flex-wrap items-start justify-between gap-4 border-b border-slate-200 dark:border-slate-800 pb-4">
          <div className="space-y-1">
            <h2 className="text-lg font-semibold text-slate-900 dark:text-slate-100">
              Full-Spectrum Soul Matrix (6D Affect · 40 Emotions · 12 Wit Modes · 10 Presets)
            </h2>
            <p className="text-xs text-slate-500 dark:text-slate-400">
              Avatar TTS Tab unlocks all unfiltered emotions, swearing, dark/dirty jokes & teasing with live user mood
              detection; Coding/Project/Build tabs automatically lock in on engineering execution.
            </p>
          </div>

          <div className="flex flex-wrap items-center gap-2">
            <button
              type="button"
              onClick={() =>
                setHarnessContext((c) => (c === 'avatar_chat' ? 'coding_locked' : 'avatar_chat'))
              }
              className={`px-3 py-1.5 text-xs font-medium rounded border transition-colors whitespace-nowrap shrink-0 ${
                harnessContext === 'avatar_chat'
                  ? 'bg-emerald-600 text-white border-emerald-600'
                  : 'bg-amber-600 text-white border-amber-600'
              }`}
            >
              {harnessContext === 'avatar_chat'
                ? 'Tab: Avatar TTS (All Unlocked)'
                : 'Tab: Coding/Build (Locked In)'}
            </button>
            <button
              type="button"
              onClick={() => setVoiceAvatarMode((v) => !v)}
              className={`px-3 py-1.5 text-xs font-medium rounded border transition-colors whitespace-nowrap shrink-0 ${
                voiceAvatarMode
                  ? 'bg-sky-600 text-white border-sky-600'
                  : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Avatar Cadence: {voiceAvatarMode ? '1–3 Sentences' : 'Full'}
            </button>
            <button
              type="button"
              onClick={() => setBanter((v) => !v)}
              className={`px-3 py-1.5 text-xs font-medium rounded border transition-colors whitespace-nowrap shrink-0 ${
                effectiveBanter
                  ? 'bg-sky-600 text-white border-sky-600'
                  : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Spicy / Uncensored: {effectiveBanter ? 'Unlocked' : 'Off'}
            </button>
            <button
              type="button"
              onClick={handleToggleBargeIn}
              className={`px-3 py-1.5 text-xs font-medium rounded border transition-colors whitespace-nowrap shrink-0 ${
                bargeInActive
                  ? 'bg-amber-600 text-white border-amber-600'
                  : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Barge-In: {bargeInActive ? 'Interrupted' : 'Idle'}
            </button>
            <button
              type="button"
              onClick={() => setFailureSuppressed((v) => !v)}
              className={`px-3 py-1.5 text-xs font-medium rounded border transition-colors whitespace-nowrap shrink-0 ${
                failureSuppressed
                  ? 'bg-rose-600 text-white border-rose-600'
                  : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700'
              }`}
            >
              Failure Gate: {failureSuppressed ? 'Suppressed' : 'Nominal'}
            </button>
            <button
              type="button"
              onClick={() =>
                setAffect((cur) => applyExponentialDecay(cur, activePreset.baseline, 15, activePreset.halfLifeMin))
              }
              className="px-3 py-1.5 text-xs font-medium rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-200 whitespace-nowrap shrink-0"
            >
              Decay +15m
            </button>
          </div>
        </div>

        {/* Personality Presets & Wit Style */}
        <div className="grid grid-cols-1 lg:grid-cols-2 gap-4">
          <div className="space-y-2">
            <div className="text-xs font-medium text-slate-500 dark:text-slate-400">
              Personality Archetype Baseline ({activePreset.summary})
            </div>
            <div className="flex flex-wrap gap-1.5">
              {PERSONALITY_PRESETS.map((p) => (
                <button
                  key={p.id}
                  type="button"
                  onClick={() => handleSelectPreset(p.id)}
                  className={`px-3 py-1.5 text-xs font-medium rounded border transition-colors whitespace-nowrap shrink-0 ${
                    presetId === p.id
                      ? 'bg-sky-600 text-white border-sky-600'
                      : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800'
                  }`}
                >
                  {p.name}
                </button>
              ))}
            </div>
          </div>

          <div className="space-y-2">
            <div className="text-xs font-medium text-slate-500 dark:text-slate-400">
              Wit & Humor Style ({activeWitMeta.promptCue})
            </div>
            <div className="flex flex-wrap gap-1.5">
              {WIT_MODES.map((w) => (
                <button
                  key={w.id}
                  type="button"
                  onClick={() => setWitMode(w.id)}
                  className={`px-3 py-1.5 text-xs font-medium rounded border transition-colors whitespace-nowrap shrink-0 ${
                    witMode === w.id
                      ? 'bg-sky-600 text-white border-sky-600'
                      : 'bg-slate-50 dark:bg-slate-900 text-slate-700 dark:text-slate-300 border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800'
                  }`}
                >
                  {w.id}
                </button>
              ))}
            </div>
          </div>
        </div>

        {/* 6D Sliders + Live Blend & Whisper Mirror */}
        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6 items-start">
          <div className="lg:col-span-6 grid grid-cols-2 gap-4 text-xs">
            {(
              [
                ['valence', 'Valence (Sad ↔ Happy)', -1, 1],
                ['arousal', 'Arousal (Calm ↔ Intense)', 0, 1],
                ['dominance', 'Dominance (Bashful ↔ Bold)', 0, 1],
                ['playfulness', 'Playfulness (Deadpan ↔ Naughty)', 0, 1],
                ['affection', 'Affection (Guarded ↔ Flirty)', 0, 1],
                ['focus', 'Focus (Wandering ↔ Analytical)', 0, 1],
              ] as const
            ).map(([key, label, min, max]) => (
              <label key={key} className="space-y-1">
                <div className="flex justify-between gap-2">
                  <span className="text-slate-600 dark:text-slate-400 truncate">{label}</span>
                  <span className="font-mono tabular-nums font-medium text-slate-900 dark:text-slate-100">
                    {affect[key].toFixed(2)}
                  </span>
                </div>
                <input
                  type="range"
                  min={min}
                  max={max}
                  step={0.02}
                  value={affect[key]}
                  onChange={(e) => setAffect((prev) => ({ ...prev, [key]: Number(e.target.value) }))}
                  className="w-full accent-sky-600"
                />
              </label>
            ))}

            <div className="col-span-2 flex flex-wrap items-center gap-2 pt-1">
              <span className="text-slate-500 dark:text-slate-400">User Mood & Drift Sim:</span>
              <button
                type="button"
                onClick={() => handleTopicOrTimeDrift('happy')}
                className="px-2.5 py-1 rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 whitespace-nowrap shrink-0"
              >
                Happy
              </button>
              <button
                type="button"
                onClick={() => handleTopicOrTimeDrift('sad')}
                className="px-2.5 py-1 rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 whitespace-nowrap shrink-0"
              >
                Sad / Down
              </button>
              <button
                type="button"
                onClick={() => handleTopicOrTimeDrift('joking')}
                className="px-2.5 py-1 rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 whitespace-nowrap shrink-0"
              >
                Joking
              </button>
              <button
                type="button"
                onClick={() => handleTopicOrTimeDrift('angry')}
                className="px-2.5 py-1 rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 whitespace-nowrap shrink-0"
              >
                Angry / Pissed
              </button>
              <button
                type="button"
                onClick={() => handleTopicOrTimeDrift('flirty')}
                className="px-2.5 py-1 rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 whitespace-nowrap shrink-0"
              >
                Flirty / Dirty
              </button>
              <button
                type="button"
                onClick={() => handleWhisperMirror('fast-debug')}
                className="px-2.5 py-1 rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 whitespace-nowrap shrink-0"
              >
                Fast Debug
              </button>
              <button
                type="button"
                onClick={() => handleTopicOrTimeDrift('late-night')}
                className="px-2.5 py-1 rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 whitespace-nowrap shrink-0"
              >
                Late Night 01:00
              </button>
            </div>
          </div>

          {/* Top-3 Blend + Inja Directive + Syntax-Aware TTS Chunks */}
          <div className="lg:col-span-6 space-y-3">
            <div className="p-3 rounded-md bg-slate-950 border border-slate-800 space-y-1">
              <div className="text-[11px] text-slate-400">
                Active inja Directive (Soul + Mood-Read + Wit + Tab Scope)
              </div>
              <div className="text-xs font-mono text-sky-400 break-words">{`Soul=${injaSoulLine}`}</div>
              <div className="text-[11px] font-mono text-emerald-400 break-words">
                {harnessContext === 'avatar_chat' && !failureSuppressed
                  ? 'Avatar-Chat-Mode=UNRESTRICTED_PERSONAL_OFFLINE (All 40 emotions, cussing, dark/dirty jokes, teasing & NSFW unlocked)'
                  : 'Task-Lock-In=STRICT_ENGINEERING (Zero small talk / NSFW fluff)'}
              </div>
              <div className="text-[11px] font-mono text-slate-300">
                {`User-Mood=${detectedUserMood.mood} (${detectedUserMood.cue}) · Wit=${effectiveTaskLocked ? 'Locked In' : `${witMode} (${activeWitMeta.promptCue})`} · Voice=${voiceAvatarMode ? '1-3 spoken sentences' : 'Unbounded'}${bargeInActive ? ' · Barge-In Cutover Active' : ''}`}
              </div>
            </div>

            <textarea
              rows={3}
              value={rawReply}
              onChange={(e) => setRawReply(e.target.value)}
              className="w-full px-3 py-2 text-xs font-mono rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
            />

            <div className="divide-y divide-slate-100 dark:divide-slate-800 border border-slate-200 dark:border-slate-800 rounded-md max-h-48 overflow-y-auto">
              {ttsChunks.map((chunk, i) => (
                <div key={i} className="px-3 py-2 text-xs space-y-1">
                  <div className="flex flex-wrap items-center justify-between gap-2 text-[11px] font-mono">
                    <span className={chunk.isTechnical ? 'text-amber-500' : 'text-sky-500'}>
                      {chunk.tagLabel}
                      {chunk.audioStinger ? ` · stinger: ${chunk.audioStinger}` : ''}
                    </span>
                    <span className="text-slate-400 tabular-nums">
                      pause {chunk.prePauseMs}ms · pitch {chunk.pitchScale.toFixed(2)}x · tempo {chunk.timeRatio.toFixed(2)}x
                    </span>
                  </div>
                  <div className="font-mono text-slate-700 dark:text-slate-300 whitespace-pre-wrap break-words">
                    {chunk.text}
                  </div>
                </div>
              ))}
            </div>
          </div>
        </div>

        {/* 40-Emotion Spectrum Matrix */}
        <div className="space-y-3 pt-3 border-t border-slate-200 dark:border-slate-800">
          <div className="flex flex-wrap items-center justify-between gap-3">
            <div className="text-xs font-medium text-slate-500 dark:text-slate-400">
              40-Emotion Spectrum (Click any emotion to snap 6D affect vector)
            </div>
            <div className="flex flex-wrap gap-1 p-0.5 rounded-md bg-slate-100 dark:bg-slate-900 border border-slate-200 dark:border-slate-800">
              {['All', 'Warm', 'Playful & Spicy', 'Analytical', 'Vulnerable', 'High-Arousal'].map((fam) => (
                <button
                  key={fam}
                  type="button"
                  onClick={() => setFamilyFilter(fam)}
                  className={`px-2.5 py-1 text-xs font-medium rounded transition-colors whitespace-nowrap shrink-0 ${
                    familyFilter === fam
                      ? 'bg-white dark:bg-slate-800 text-slate-900 dark:text-slate-100 shadow-sm'
                      : 'text-slate-600 dark:text-slate-400'
                  }`}
                >
                  {fam}
                </button>
              ))}
            </div>
          </div>

          <div className="grid grid-cols-2 sm:grid-cols-4 lg:grid-cols-8 gap-2">
            {visibleEmotions.map((emo) => {
              const activeMatch = topMatches.find((m) => m.emotion.id === emo.id);
              const blocked = emo.requiresBanter && (!effectiveBanter || effectiveTaskLocked);
              return (
                <button
                  key={emo.id}
                  type="button"
                  onClick={() => setAffect(emo.vector)}
                  className={`p-2 rounded border text-left transition-colors ${
                    activeMatch
                      ? 'border-sky-500 bg-sky-500/10 text-slate-900 dark:text-slate-100'
                      : blocked
                      ? 'border-slate-200 dark:border-slate-800/70 opacity-45 hover:opacity-75 text-slate-500 dark:text-slate-500'
                      : 'border-slate-200 dark:border-slate-800 hover:bg-slate-50 dark:hover:bg-slate-900 text-slate-700 dark:text-slate-300'
                  }`}
                >
                  <div className="flex items-center justify-between gap-1 text-xs font-medium">
                    <span className="truncate">{emo.label}</span>
                    {activeMatch && (
                      <span className="font-mono tabular-nums text-[11px] text-sky-500">
                        {Math.round(activeMatch.weight * 100)}%
                      </span>
                    )}
                  </div>
                  <div className="text-[10px] text-slate-500 dark:text-slate-400 truncate mt-0.5">
                    {blocked ? (effectiveTaskLocked ? 'Task Locked' : 'Banter gated') : emo.family}
                  </div>
                </button>
              );
            })}
          </div>
        </div>
      </div>

      {/* Maths & Physics Engine + Swarm & ARM big.LITTLE */}
      <div className="grid grid-cols-1 lg:grid-cols-12 gap-6 items-start">
        <div className="lg:col-span-7 border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-4">
          <div className="flex flex-wrap items-center justify-between gap-3">
            <div>
              <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                Maths & Physics Engine (ExprTK + Grimoire SVG)
              </h3>
              <p className="text-xs text-slate-500 dark:text-slate-400">
                Fast scalar evaluation with deterministic SVG plot output.
              </p>
            </div>
            <div className="flex flex-wrap gap-1.5">
              {GRIMOIRE_FORMULAS.map((f) => (
                <button
                  key={f.name}
                  type="button"
                  onClick={() => setExpr(f.expr)}
                  className="px-2.5 py-1 text-xs font-medium rounded border border-slate-200 dark:border-slate-700 hover:bg-slate-100 dark:hover:bg-slate-800 text-slate-700 dark:text-slate-300 whitespace-nowrap shrink-0"
                >
                  {f.domain}
                </button>
              ))}
            </div>
          </div>

          <div className="grid grid-cols-1 sm:grid-cols-2 gap-3 text-xs">
            <input
              type="text"
              value={expr}
              onChange={(e) => setExpr(e.target.value)}
              className="px-3 py-2 font-mono rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900 text-slate-900 dark:text-slate-100"
            />
            <div className="flex items-center gap-3 px-3 py-1.5 rounded-md border border-slate-200 dark:border-slate-700 bg-slate-50 dark:bg-slate-900">
              <span className="text-slate-500 dark:text-slate-400 whitespace-nowrap">x = {probeX.toFixed(2)}</span>
              <input
                type="range"
                min={-6}
                max={6}
                step={0.05}
                value={probeX}
                onChange={(e) => setProbeX(Number(e.target.value))}
                className="flex-1 accent-sky-600"
              />
              <span className="font-mono tabular-nums font-semibold text-sky-500">
                {plotData.probeY !== null ? plotData.probeY.toFixed(3) : 'Err'}
              </span>
            </div>
          </div>

          <div className="border border-slate-200 dark:border-slate-800 rounded-md bg-slate-950 p-3">
            <svg viewBox="0 0 600 200" className="w-full h-40" role="img" aria-label="Function SVG plot">
              <line x1="20" y1="105" x2="580" y2="105" stroke="#1e293b" strokeWidth="1" />
              <line x1="300" y1="15" x2="300" y2="185" stroke="#1e293b" strokeWidth="1" />
              {plotData.path && (
                <path d={plotData.path} fill="none" stroke="#38bdf8" strokeWidth="2.2" strokeLinecap="round" />
              )}
            </svg>
          </div>
        </div>

        {/* Swarm Topology & ARM big.LITTLE */}
        <div className="lg:col-span-5 border border-slate-200 dark:border-slate-800 rounded-lg bg-white dark:bg-[#121824] p-5 space-y-4">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <div>
              <h3 className="text-sm font-semibold text-slate-900 dark:text-slate-100">
                Swarm & ARM big.LITTLE
              </h3>
              <p className="text-xs text-slate-500 dark:text-slate-400">
                Core affinity and Swarm execution mode.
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
              Thermal: {thermalThrottled ? 'LITTLE' : 'Big'}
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

          <p className="text-xs text-slate-600 dark:text-slate-300">
            {swarmMode === 'Relay' &&
              'Sequential Offline Execution: unloads current mmap GGUF model before mapping next bot in RAM, sharing state via Scratchpad.'}
            {swarmMode === 'Parallel' &&
              'Simultaneous Online Swarm: dispatches concurrent cpr HTTP calls using requestId-scoped Vault keys.'}
            {swarmMode === 'Hybrid' &&
              'Hybrid Swarm: local 3B orchestrator pinned to Big cores delegates specialized subtasks to cloud APIs and Proot tools.'}
            {swarmMode === 'Failover' &&
              'Failover Swarm: automatically re-routes on HTTP timeout, rate-limit, or Loop Breaker trigger.'}
          </p>

          <div className="grid grid-cols-4 gap-2">
            {[0, 1, 2, 3, 4, 5, 6, 7].map((cpu) => {
              const isBig = cpu >= 4;
              const role = thermalThrottled
                ? isBig
                  ? 'Idle'
                  : 'Infer+BG'
                : isBig
                ? 'llama.cpp'
                : 'RAG/Hippo';
              return (
                <div
                  key={cpu}
                  className={`p-2 rounded border text-xs ${
                    isBig && !thermalThrottled
                      ? 'border-sky-500/50 bg-sky-500/10 text-slate-900 dark:text-slate-100'
                      : !isBig && thermalThrottled
                      ? 'border-amber-500/50 bg-amber-500/10 text-slate-900 dark:text-slate-100'
                      : 'border-slate-200 dark:border-slate-800 bg-slate-50 dark:bg-slate-900 text-slate-600 dark:text-slate-400'
                  }`}
                >
                  <div className="font-mono font-semibold tabular-nums">
                    C{cpu} · {isBig ? 'Big' : 'Lit'}
                  </div>
                  <div className="text-[11px] truncate">{role}</div>
                </div>
              );
            })}
          </div>
        </div>
      </div>
    </div>
  );
};
