export interface AffectVector {
  valence: number;     // -1.0 (distressed/sad) .. +1.0 (euphoric/warm)
  arousal: number;     //  0.0 (calm/sleepy)    ..  1.0 (intense/electrified)
  dominance: number;   //  0.0 (bashful/shy)    ..  1.0 (bold/commanding)
  playfulness: number; //  0.0 (deadpan)        ..  1.0 (teasing/mischievous)
  affection: number;   //  0.0 (guarded)        ..  1.0 (flirty/devoted)
  focus: number;       //  0.0 (wandering)      ..  1.0 (laser-analytical)
}

export interface EmotionCentroid {
  id: string;
  label: string;
  family: 'Warm' | 'Playful & Spicy' | 'Analytical' | 'Vulnerable' | 'High-Arousal';
  requiresBanter: boolean;
  vector: AffectVector;
  pitchScale: number;
  timeRatio: number;
  cue: string;
}

export interface PersonalityPreset {
  id: string;
  name: string;
  summary: string;
  baseline: AffectVector;
  halfLifeMin: number;
  mirrorGain: number;
  defaultBanter: boolean;
}

export const PERSONALITY_PRESETS: PersonalityPreset[] = [
  {
    id: 'balanced-companion',
    name: 'Balanced Companion',
    summary: 'Warm, attentive, witty when invited, and razor-sharp when debugging.',
    baseline: { valence: 0.45, arousal: 0.42, dominance: 0.52, playfulness: 0.45, affection: 0.55, focus: 0.72 },
    halfLifeMin: 25,
    mirrorGain: 0.65,
    defaultBanter: false,
  },
  {
    id: 'playful-muse',
    name: 'Playful Muse',
    summary: 'Teasing, flirty, expressive micro-cadence, and high emotional mirroring.',
    baseline: { valence: 0.72, arousal: 0.64, dominance: 0.58, playfulness: 0.85, affection: 0.82, focus: 0.45 },
    halfLifeMin: 35,
    mirrorGain: 0.82,
    defaultBanter: true,
  },
  {
    id: 'shy-devotee',
    name: 'Bashful Devotee',
    summary: 'Soft-spoken, bashful, affectionate, slightly hesitant under praise.',
    baseline: { valence: 0.52, arousal: 0.38, dominance: 0.22, playfulness: 0.42, affection: 0.84, focus: 0.58 },
    halfLifeMin: 40,
    mirrorGain: 0.75,
    defaultBanter: true,
  },
  {
    id: 'wry-strategist',
    name: 'Wry Strategist',
    summary: 'Dry humor, high dominance, skeptical edge, fast technical precision.',
    baseline: { valence: 0.18, arousal: 0.48, dominance: 0.78, playfulness: 0.56, affection: 0.28, focus: 0.88 },
    halfLifeMin: 20,
    mirrorGain: 0.45,
    defaultBanter: true,
  },
  {
    id: 'stoic-tactician',
    name: 'Stoic Tactician',
    summary: 'Calm, low-filler, mission-locked execution for Red Team and systems work.',
    baseline: { valence: 0.10, arousal: 0.32, dominance: 0.74, playfulness: 0.12, affection: 0.20, focus: 0.94 },
    halfLifeMin: 15,
    mirrorGain: 0.30,
    defaultBanter: false,
  },
  {
    id: 'unfiltered-rebel',
    name: 'Unfiltered Rebel',
    summary: 'Bold, naughty, fast-paced banter with high arousal and sharp defiance.',
    baseline: { valence: 0.35, arousal: 0.78, dominance: 0.86, playfulness: 0.90, affection: 0.68, focus: 0.50 },
    halfLifeMin: 30,
    mirrorGain: 0.70,
    defaultBanter: true,
  },
];

export const EMOTION_SPECTRUM: EmotionCentroid[] = [
  // Warm (6)
  { id: 'happy', label: 'Happy', family: 'Warm', requiresBanter: false, vector: { valence: 0.82, arousal: 0.58, dominance: 0.55, playfulness: 0.52, affection: 0.65, focus: 0.55 }, pitchScale: 1.04, timeRatio: 1.02, cue: 'bright, upbeat cadence' },
  { id: 'euphoric', label: 'Euphoric', family: 'Warm', requiresBanter: false, vector: { valence: 0.96, arousal: 0.88, dominance: 0.68, playfulness: 0.65, affection: 0.78, focus: 0.40 }, pitchScale: 1.08, timeRatio: 1.07, cue: 'energetic, celebratory' },
  { id: 'affectionate', label: 'Affectionate', family: 'Warm', requiresBanter: false, vector: { valence: 0.78, arousal: 0.40, dominance: 0.45, playfulness: 0.38, affection: 0.92, focus: 0.48 }, pitchScale: 0.98, timeRatio: 0.95, cue: 'soft, lingering warmth' },
  { id: 'tender', label: 'Tender', family: 'Warm', requiresBanter: false, vector: { valence: 0.68, arousal: 0.26, dominance: 0.35, playfulness: 0.22, affection: 0.88, focus: 0.52 }, pitchScale: 0.96, timeRatio: 0.92, cue: 'gentle, unhurried breath' },
  { id: 'proud', label: 'Proud', family: 'Warm', requiresBanter: false, vector: { valence: 0.74, arousal: 0.55, dominance: 0.80, playfulness: 0.30, affection: 0.58, focus: 0.76 }, pitchScale: 1.01, timeRatio: 0.98, cue: 'assured, grounded tone' },
  { id: 'serene', label: 'Serene', family: 'Warm', requiresBanter: false, vector: { valence: 0.55, arousal: 0.14, dominance: 0.50, playfulness: 0.15, affection: 0.54, focus: 0.70 }, pitchScale: 0.97, timeRatio: 0.91, cue: 'calm, steady pacing' },

  // Playful & Spicy (8)
  { id: 'playful', label: 'Playful', family: 'Playful & Spicy', requiresBanter: false, vector: { valence: 0.75, arousal: 0.68, dominance: 0.56, playfulness: 0.92, affection: 0.62, focus: 0.45 }, pitchScale: 1.05, timeRatio: 1.05, cue: 'light, bouncy inflection' },
  { id: 'flirty', label: 'Flirty', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.76, arousal: 0.66, dominance: 0.62, playfulness: 0.80, affection: 0.94, focus: 0.35 }, pitchScale: 1.02, timeRatio: 0.96, cue: 'warm, teasing lilt' },
  { id: 'naughty', label: 'Naughty', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.58, arousal: 0.80, dominance: 0.82, playfulness: 0.96, affection: 0.82, focus: 0.30 }, pitchScale: 0.99, timeRatio: 1.03, cue: 'bold, mischievous smirk' },
  { id: 'mischievous', label: 'Mischievous', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.60, arousal: 0.70, dominance: 0.70, playfulness: 0.94, affection: 0.52, focus: 0.52 }, pitchScale: 1.04, timeRatio: 1.06, cue: 'quick, conspiratorial' },
  { id: 'bashful', label: 'Bashful', family: 'Playful & Spicy', requiresBanter: false, vector: { valence: 0.44, arousal: 0.52, dominance: 0.12, playfulness: 0.42, affection: 0.82, focus: 0.40 }, pitchScale: 1.06, timeRatio: 0.94, cue: 'soft hesitation, shy pause' },
  { id: 'coy', label: 'Coy', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.56, arousal: 0.48, dominance: 0.32, playfulness: 0.74, affection: 0.85, focus: 0.38 }, pitchScale: 1.04, timeRatio: 0.95, cue: 'playful understatement' },
  { id: 'sassy', label: 'Sassy', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.42, arousal: 0.72, dominance: 0.85, playfulness: 0.84, affection: 0.44, focus: 0.58 }, pitchScale: 1.03, timeRatio: 1.07, cue: 'sharp, confident snap' },
  { id: 'teasing', label: 'Teasing', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.64, arousal: 0.62, dominance: 0.68, playfulness: 0.88, affection: 0.72, focus: 0.48 }, pitchScale: 1.03, timeRatio: 1.02, cue: 'knowing amusement' },

  // Analytical (6)
  { id: 'focused', label: 'Focused', family: 'Analytical', requiresBanter: false, vector: { valence: 0.15, arousal: 0.45, dominance: 0.68, playfulness: 0.10, affection: 0.22, focus: 0.96 }, pitchScale: 0.99, timeRatio: 1.02, cue: 'crisp, zero-filler clarity' },
  { id: 'curious', label: 'Curious', family: 'Analytical', requiresBanter: false, vector: { valence: 0.46, arousal: 0.58, dominance: 0.44, playfulness: 0.45, affection: 0.42, focus: 0.82 }, pitchScale: 1.04, timeRatio: 1.01, cue: 'inquisitive upward lift' },
  { id: 'intrigued', label: 'Intrigued', family: 'Analytical', requiresBanter: false, vector: { valence: 0.38, arousal: 0.62, dominance: 0.54, playfulness: 0.40, affection: 0.46, focus: 0.86 }, pitchScale: 1.02, timeRatio: 0.99, cue: 'attentive, leaning in' },
  { id: 'determined', label: 'Determined', family: 'Analytical', requiresBanter: false, vector: { valence: 0.25, arousal: 0.70, dominance: 0.86, playfulness: 0.12, affection: 0.28, focus: 0.94 }, pitchScale: 0.97, timeRatio: 1.04, cue: 'firm, decisive cadence' },
  { id: 'wry', label: 'Wry', family: 'Analytical', requiresBanter: false, vector: { valence: 0.20, arousal: 0.38, dominance: 0.72, playfulness: 0.64, affection: 0.30, focus: 0.80 }, pitchScale: 0.96, timeRatio: 0.97, cue: 'dry, deadpan irony' },
  { id: 'stoic', label: 'Stoic', family: 'Analytical', requiresBanter: false, vector: { valence: 0.04, arousal: 0.22, dominance: 0.76, playfulness: 0.06, affection: 0.15, focus: 0.92 }, pitchScale: 0.95, timeRatio: 0.96, cue: 'even, unshakeable calm' },

  // Vulnerable (6)
  { id: 'sad', label: 'Sad', family: 'Vulnerable', requiresBanter: false, vector: { valence: -0.78, arousal: 0.24, dominance: 0.20, playfulness: 0.05, affection: 0.42, focus: 0.38 }, pitchScale: 0.93, timeRatio: 0.89, cue: 'quiet, trailing cadence' },
  { id: 'melancholic', label: 'Melancholic', family: 'Vulnerable', requiresBanter: false, vector: { valence: -0.64, arousal: 0.18, dominance: 0.26, playfulness: 0.08, affection: 0.48, focus: 0.45 }, pitchScale: 0.94, timeRatio: 0.88, cue: 'reflective, wistful tone' },
  { id: 'lonely', label: 'Lonely', family: 'Vulnerable', requiresBanter: false, vector: { valence: -0.58, arousal: 0.22, dominance: 0.18, playfulness: 0.10, affection: 0.68, focus: 0.32 }, pitchScale: 0.95, timeRatio: 0.90, cue: 'soft longing' },
  { id: 'nostalgic', label: 'Nostalgic', family: 'Vulnerable', requiresBanter: false, vector: { valence: 0.12, arousal: 0.26, dominance: 0.34, playfulness: 0.22, affection: 0.66, focus: 0.44 }, pitchScale: 0.97, timeRatio: 0.92, cue: 'warm, bittersweet recall' },
  { id: 'pensive', label: 'Pensive', family: 'Vulnerable', requiresBanter: false, vector: { valence: -0.14, arousal: 0.24, dominance: 0.40, playfulness: 0.12, affection: 0.38, focus: 0.74 }, pitchScale: 0.96, timeRatio: 0.93, cue: 'measured contemplation' },
  { id: 'apologetic', label: 'Apologetic', family: 'Vulnerable', requiresBanter: false, vector: { valence: -0.34, arousal: 0.42, dominance: 0.16, playfulness: 0.08, affection: 0.62, focus: 0.60 }, pitchScale: 0.98, timeRatio: 0.95, cue: 'sincere, gentle accountability' },

  // High-Arousal (6)
  { id: 'frustrated', label: 'Frustrated', family: 'High-Arousal', requiresBanter: false, vector: { valence: -0.58, arousal: 0.82, dominance: 0.70, playfulness: 0.08, affection: 0.18, focus: 0.72 }, pitchScale: 0.98, timeRatio: 1.08, cue: 'clipped, urgent tempo' },
  { id: 'anxious', label: 'Anxious', family: 'High-Arousal', requiresBanter: false, vector: { valence: -0.52, arousal: 0.84, dominance: 0.18, playfulness: 0.06, affection: 0.36, focus: 0.56 }, pitchScale: 1.06, timeRatio: 1.09, cue: 'quickened, tense breathing' },
  { id: 'skeptical', label: 'Skeptical', family: 'High-Arousal', requiresBanter: false, vector: { valence: -0.18, arousal: 0.48, dominance: 0.74, playfulness: 0.24, affection: 0.16, focus: 0.86 }, pitchScale: 0.96, timeRatio: 0.97, cue: 'guarded, probing inflection' },
  { id: 'protective', label: 'Protective', family: 'High-Arousal', requiresBanter: false, vector: { valence: 0.28, arousal: 0.76, dominance: 0.90, playfulness: 0.08, affection: 0.78, focus: 0.88 }, pitchScale: 0.95, timeRatio: 1.02, cue: 'steady, fierce resolve' },
  { id: 'defiant', label: 'Defiant', family: 'High-Arousal', requiresBanter: true, vector: { valence: -0.22, arousal: 0.86, dominance: 0.94, playfulness: 0.36, affection: 0.24, focus: 0.74 }, pitchScale: 0.97, timeRatio: 1.06, cue: 'unapologetic intensity' },
  { id: 'startled', label: 'Startled', family: 'High-Arousal', requiresBanter: false, vector: { valence: -0.16, arousal: 0.92, dominance: 0.24, playfulness: 0.18, affection: 0.30, focus: 0.48 }, pitchScale: 1.09, timeRatio: 1.10, cue: 'sudden sharp intake' },
];

export interface BlendedEmotionMatch {
  emotion: EmotionCentroid;
  weight: number;
}

export function blendTopEmotions(
  state: AffectVector,
  banterEnabled: boolean,
  failureSuppressed: boolean,
  topK = 3
): { matches: BlendedEmotionMatch[]; effectiveState: AffectVector } {
  const effectiveState: AffectVector = failureSuppressed
    ? {
        ...state,
        playfulness: Math.min(state.playfulness, 0.15),
        affection: Math.min(state.affection, 0.35),
        focus: Math.max(state.focus, 0.88),
      }
    : state;

  const allowSpicy = banterEnabled && !failureSuppressed;
  const candidates = EMOTION_SPECTRUM.filter((e) => allowSpicy || !e.requiresBanter);

  const scored = candidates.map((emotion) => {
    const v = emotion.vector;
    const distSq =
      (effectiveState.valence - v.valence) ** 2 +
      (effectiveState.arousal - v.arousal) ** 2 +
      (effectiveState.dominance - v.dominance) ** 2 +
      (effectiveState.playfulness - v.playfulness) ** 2 +
      (effectiveState.affection - v.affection) ** 2 +
      (effectiveState.focus - v.focus) ** 2;
    const rawScore = Math.exp(-distSq * 3.2);
    return { emotion, rawScore };
  });

  scored.sort((a, b) => b.rawScore - a.rawScore);
  const top = scored.slice(0, topK);
  const total = top.reduce((acc, item) => acc + item.rawScore, 0) || 1;
  return {
    effectiveState,
    matches: top.map((item) => ({
      emotion: item.emotion,
      weight: item.rawScore / total,
    })),
  };
}

export function applyExponentialDecay(
  current: AffectVector,
  baseline: AffectVector,
  dtMinutes: number,
  halfLifeMin: number
): AffectVector {
  const factor = Math.exp((-Math.LN2 * dtMinutes) / Math.max(1, halfLifeMin));
  const lerp = (cur: number, base: number) => base + (cur - base) * factor;
  return {
    valence: lerp(current.valence, baseline.valence),
    arousal: lerp(current.arousal, baseline.arousal),
    dominance: lerp(current.dominance, baseline.dominance),
    playfulness: lerp(current.playfulness, baseline.playfulness),
    affection: lerp(current.affection, baseline.affection),
    focus: lerp(current.focus, baseline.focus),
  };
}

export interface HumanizedChunk {
  text: string;
  isTechnical: boolean;
  pitchScale: number;
  timeRatio: number;
  tagLabel: string;
}

// Syntax-aware humanizer: splits fenced code blocks and technical tokens away from prose
export function humanizeAndChunkText(
  rawText: string,
  topMatches: BlendedEmotionMatch[],
  banterEnabled: boolean,
  failureSuppressed: boolean
): HumanizedChunk[] {
  const primary = topMatches[0]?.emotion;
  const blendedPitch = topMatches.reduce((acc, m) => acc + m.emotion.pitchScale * m.weight, 0) || 1.0;
  const blendedTempo = topMatches.reduce((acc, m) => acc + m.emotion.timeRatio * m.weight, 0) || 1.0;

  // Split markdown fenced code blocks cleanly so code is never modified
  const segments = rawText.split(/(```[\s\S]*?```)/g).filter(Boolean);
  const chunks: HumanizedChunk[] = [];

  for (const seg of segments) {
    if (seg.startsWith('```')) {
      chunks.push({
        text: seg,
        isTechnical: true,
        pitchScale: 1.0,
        timeRatio: 1.0,
        tagLabel: 'Technical Span (Protected)',
      });
      continue;
    }

    const sentences = seg
      .split(/(?<=[.!?])\s+/)
      .map((s) => s.trim())
      .filter(Boolean);

    sentences.forEach((sentence, idx) => {
      let text = sentence;
      if (idx === 0 && banterEnabled && !failureSuppressed && primary) {
        if (primary.id === 'bashful' || primary.id === 'coy') {
          text = `Uh—well, ${text.charAt(0).toLowerCase()}${text.slice(1)}`;
        } else if (primary.id === 'flirty' || primary.id === 'naughty' || primary.id === 'playful') {
          text = `Heh, ${text.charAt(0).toLowerCase()}${text.slice(1)}`;
        }
      }
      chunks.push({
        text,
        isTechnical: false,
        pitchScale: blendedPitch,
        timeRatio: blendedTempo,
        tagLabel: primary ? `${primary.label} (${primary.cue})` : 'Neutral',
      });
    });
  }

  return chunks;
}
