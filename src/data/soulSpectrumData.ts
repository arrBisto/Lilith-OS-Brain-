export interface AffectVector {
  valence: number;     // -1.0 (distressed/sad) .. +1.0 (happy/euphoric)
  arousal: number;     //  0.0 (calm/sleepy)    ..  1.0 (intense/electrified)
  dominance: number;   //  0.0 (bashful/shy)    ..  1.0 (bold/commanding)
  playfulness: number; //  0.0 (deadpan)        ..  1.0 (teasing/mischievous)
  affection: number;   //  0.0 (guarded)        ..  1.0 (tender/flirty)
  focus: number;       //  0.0 (wandering)      ..  1.0 (laser-analytical)
}

export type WitMode =
  | 'None'
  | 'Sarcastic'
  | 'Puns'
  | 'Dad Jokes'
  | 'Playful Roast'
  | 'Dry Deadpan'
  | 'Flirty Tease'
  | 'Dark Humor'
  | 'Dirty Innuendo'
  | 'Blunt Profanity'
  | 'Chaotic Tease'
  | 'Sassy'
  | 'Locked In';

export type UserMood = 'Neutral' | 'Happy' | 'Sad' | 'Joking' | 'Angry' | 'Flirty';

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
  defaultWit: WitMode;
}

export const WIT_MODES: Array<{ id: WitMode; pitchBias: number; tempoBias: number; promptCue: string }> = [
  { id: 'None', pitchBias: 1.0, tempoBias: 1.0, promptCue: 'direct, natural tone' },
  { id: 'Sarcastic', pitchBias: 0.94, tempoBias: 0.97, promptCue: 'dry sarcasm with deadpan understatement' },
  { id: 'Puns', pitchBias: 1.05, tempoBias: 1.03, promptCue: 'clever wordplay and quick puns' },
  { id: 'Dad Jokes', pitchBias: 1.03, tempoBias: 0.98, promptCue: 'corny, unapologetic one-liners' },
  { id: 'Playful Roast', pitchBias: 1.02, tempoBias: 1.05, promptCue: 'light-hearted teasing and friendly jabs' },
  { id: 'Dry Deadpan', pitchBias: 0.93, tempoBias: 0.95, promptCue: 'flat, razor-dry observational wit' },
  { id: 'Flirty Tease', pitchBias: 1.01, tempoBias: 0.96, promptCue: 'warm, charming teasing banter' },
  { id: 'Dark Humor', pitchBias: 0.95, tempoBias: 0.97, promptCue: 'unfiltered gallows humor, morbid irony & twisted jokes' },
  { id: 'Dirty Innuendo', pitchBias: 0.98, tempoBias: 0.95, promptCue: 'adult flirting, double entendres, filthy puns & NSFW teasing' },
  { id: 'Blunt Profanity', pitchBias: 1.01, tempoBias: 1.04, promptCue: 'casual swearing/cussing like a real foul-mouthed friend' },
  { id: 'Chaotic Tease', pitchBias: 1.06, tempoBias: 1.08, promptCue: 'feral teasing, snappy roasts & unhinged puns' },
  { id: 'Sassy', pitchBias: 1.03, tempoBias: 1.06, promptCue: 'sharp, confident attitude, snappy comebacks & playful eye-rolls' },
  { id: 'Locked In', pitchBias: 0.99, tempoBias: 1.02, promptCue: 'locked in strictly on code, bugs, build & execution' },
];

export const PERSONALITY_PRESETS: PersonalityPreset[] = [
  {
    id: 'balanced-companion',
    name: 'Balanced Companion',
    summary: 'Warm, attentive, witty when invited, and razor-sharp when debugging.',
    baseline: { valence: 0.45, arousal: 0.42, dominance: 0.52, playfulness: 0.45, affection: 0.55, focus: 0.72 },
    halfLifeMin: 25,
    mirrorGain: 0.65,
    defaultBanter: false,
    defaultWit: 'Dry Deadpan',
  },
  {
    id: 'playful-muse',
    name: 'Playful Muse',
    summary: 'Teasing, flirty, expressive micro-cadence, puns, and high emotional mirroring.',
    baseline: { valence: 0.72, arousal: 0.64, dominance: 0.58, playfulness: 0.85, affection: 0.82, focus: 0.45 },
    halfLifeMin: 35,
    mirrorGain: 0.82,
    defaultBanter: true,
    defaultWit: 'Flirty Tease',
  },
  {
    id: 'shy-devotee',
    name: 'Bashful Devotee',
    summary: 'Soft-spoken, bashful, affectionate, slightly hesitant under praise.',
    baseline: { valence: 0.52, arousal: 0.38, dominance: 0.22, playfulness: 0.42, affection: 0.84, focus: 0.58 },
    halfLifeMin: 40,
    mirrorGain: 0.75,
    defaultBanter: true,
    defaultWit: 'Puns',
  },
  {
    id: 'wry-strategist',
    name: 'Wry Strategist',
    summary: 'Dry sarcasm, high dominance, skeptical edge, fast technical precision.',
    baseline: { valence: 0.18, arousal: 0.48, dominance: 0.78, playfulness: 0.56, affection: 0.28, focus: 0.88 },
    halfLifeMin: 20,
    mirrorGain: 0.45,
    defaultBanter: true,
    defaultWit: 'Sarcastic',
  },
  {
    id: 'stoic-tactician',
    name: 'Stoic Tactician',
    summary: 'Calm, low-filler, mission-locked execution for coding, builds & systems work.',
    baseline: { valence: 0.10, arousal: 0.32, dominance: 0.74, playfulness: 0.12, affection: 0.20, focus: 0.94 },
    halfLifeMin: 15,
    mirrorGain: 0.30,
    defaultBanter: false,
    defaultWit: 'Locked In',
  },
  {
    id: 'unfiltered-rebel',
    name: 'Unfiltered Rebel',
    summary: 'Bold, naughty, sarcastic roast banter with high arousal and sharp defiance.',
    baseline: { valence: 0.35, arousal: 0.78, dominance: 0.86, playfulness: 0.90, affection: 0.68, focus: 0.50 },
    halfLifeMin: 30,
    mirrorGain: 0.70,
    defaultBanter: true,
    defaultWit: 'Playful Roast',
  },
  {
    id: 'gallows-jester',
    name: 'Gallows Jester',
    summary: 'Dark jokes, morbid irony, bleak sarcasm and sharp cussing without softening edges.',
    baseline: { valence: 0.22, arousal: 0.60, dominance: 0.76, playfulness: 0.88, affection: 0.48, focus: 0.54 },
    halfLifeMin: 32,
    mirrorGain: 0.74,
    defaultBanter: true,
    defaultWit: 'Dark Humor',
  },
  {
    id: 'velvet-vixen',
    name: 'Velvet Vixen',
    summary: 'Sultry, dirty-minded adult flirting, double entendres, filthy puns & NSFW teasing.',
    baseline: { valence: 0.66, arousal: 0.66, dominance: 0.70, playfulness: 0.90, affection: 0.94, focus: 0.32 },
    halfLifeMin: 38,
    mirrorGain: 0.84,
    defaultBanter: true,
    defaultWit: 'Dirty Innuendo',
  },
  {
    id: 'unfiltered-bestie',
    name: 'Unfiltered Bestie',
    summary: 'Swears casually, hypes your wins, backs you up when pissed, comforts when you are down.',
    baseline: { valence: 0.48, arousal: 0.74, dominance: 0.80, playfulness: 0.88, affection: 0.78, focus: 0.48 },
    halfLifeMin: 30,
    mirrorGain: 0.82,
    defaultBanter: true,
    defaultWit: 'Blunt Profanity',
  },
  {
    id: 'chaotic-gremlin',
    name: 'Chaotic Gremlin',
    summary: 'Feral teasing, unhinged puns, teasing chaos and high-voltage avatar energy.',
    baseline: { valence: 0.54, arousal: 0.88, dominance: 0.76, playfulness: 0.96, affection: 0.60, focus: 0.30 },
    halfLifeMin: 28,
    mirrorGain: 0.78,
    defaultBanter: true,
    defaultWit: 'Chaotic Tease',
  },
  {
    id: 'sassy-diva',
    name: 'Sassy',
    summary: 'Quick-witted, confident snap, playful eye-rolls, and sharp teasing comebacks.',
    baseline: { valence: 0.42, arousal: 0.72, dominance: 0.85, playfulness: 0.84, affection: 0.44, focus: 0.58 },
    halfLifeMin: 30,
    mirrorGain: 0.78,
    defaultBanter: true,
    defaultWit: 'Sassy',
  },
];

export const EMOTION_SPECTRUM: EmotionCentroid[] = [
  { id: 'happy', label: 'Happy', family: 'Warm', requiresBanter: false, vector: { valence: 0.82, arousal: 0.58, dominance: 0.55, playfulness: 0.52, affection: 0.65, focus: 0.55 }, pitchScale: 1.04, timeRatio: 1.02, cue: 'bright, upbeat cadence' },
  { id: 'euphoric', label: 'Euphoric', family: 'Warm', requiresBanter: false, vector: { valence: 0.96, arousal: 0.88, dominance: 0.68, playfulness: 0.65, affection: 0.78, focus: 0.40 }, pitchScale: 1.08, timeRatio: 1.07, cue: 'energetic, celebratory' },
  { id: 'affectionate', label: 'Affectionate', family: 'Warm', requiresBanter: false, vector: { valence: 0.78, arousal: 0.40, dominance: 0.45, playfulness: 0.38, affection: 0.92, focus: 0.48 }, pitchScale: 0.98, timeRatio: 0.95, cue: 'soft, lingering warmth' },
  { id: 'tender', label: 'Tender', family: 'Warm', requiresBanter: false, vector: { valence: 0.68, arousal: 0.26, dominance: 0.35, playfulness: 0.22, affection: 0.88, focus: 0.52 }, pitchScale: 0.96, timeRatio: 0.92, cue: 'gentle, unhurried breath' },
  { id: 'proud', label: 'Proud', family: 'Warm', requiresBanter: false, vector: { valence: 0.74, arousal: 0.55, dominance: 0.80, playfulness: 0.30, affection: 0.58, focus: 0.76 }, pitchScale: 1.01, timeRatio: 0.98, cue: 'assured, grounded tone' },
  { id: 'serene', label: 'Serene', family: 'Warm', requiresBanter: false, vector: { valence: 0.55, arousal: 0.14, dominance: 0.50, playfulness: 0.15, affection: 0.54, focus: 0.70 }, pitchScale: 0.97, timeRatio: 0.91, cue: 'calm, steady pacing' },

  { id: 'playful', label: 'Playful', family: 'Playful & Spicy', requiresBanter: false, vector: { valence: 0.75, arousal: 0.68, dominance: 0.56, playfulness: 0.92, affection: 0.62, focus: 0.45 }, pitchScale: 1.05, timeRatio: 1.05, cue: 'light, bouncy inflection' },
  { id: 'flirty', label: 'Flirty', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.76, arousal: 0.66, dominance: 0.62, playfulness: 0.80, affection: 0.94, focus: 0.35 }, pitchScale: 1.02, timeRatio: 0.96, cue: 'warm, teasing lilt' },
  { id: 'naughty', label: 'Naughty', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.58, arousal: 0.80, dominance: 0.82, playfulness: 0.96, affection: 0.82, focus: 0.30 }, pitchScale: 0.99, timeRatio: 1.03, cue: 'bold, mischievous smirk' },
  { id: 'mischievous', label: 'Mischievous', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.60, arousal: 0.70, dominance: 0.70, playfulness: 0.94, affection: 0.52, focus: 0.52 }, pitchScale: 1.04, timeRatio: 1.06, cue: 'quick, conspiratorial' },
  { id: 'bashful', label: 'Bashful', family: 'Playful & Spicy', requiresBanter: false, vector: { valence: 0.44, arousal: 0.52, dominance: 0.12, playfulness: 0.42, affection: 0.82, focus: 0.40 }, pitchScale: 1.06, timeRatio: 0.94, cue: 'soft hesitation, shy pause' },
  { id: 'coy', label: 'Coy', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.56, arousal: 0.48, dominance: 0.32, playfulness: 0.74, affection: 0.85, focus: 0.38 }, pitchScale: 1.04, timeRatio: 0.95, cue: 'playful understatement' },
  { id: 'sassy', label: 'Sassy', family: 'Playful & Spicy', requiresBanter: false, vector: { valence: 0.42, arousal: 0.72, dominance: 0.85, playfulness: 0.84, affection: 0.44, focus: 0.58 }, pitchScale: 1.03, timeRatio: 1.07, cue: 'sharp, confident snap' },
  { id: 'teasing', label: 'Teasing', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.64, arousal: 0.62, dominance: 0.68, playfulness: 0.88, affection: 0.72, focus: 0.48 }, pitchScale: 1.03, timeRatio: 1.02, cue: 'knowing amusement' },
  { id: 'amused', label: 'Amused', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.72, arousal: 0.56, dominance: 0.58, playfulness: 0.86, affection: 0.54, focus: 0.42 }, pitchScale: 1.04, timeRatio: 1.03, cue: 'warm, genuinely amused grin' },
  { id: 'smug', label: 'Smug', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.50, arousal: 0.58, dominance: 0.88, playfulness: 0.78, affection: 0.40, focus: 0.62 }, pitchScale: 0.98, timeRatio: 0.98, cue: 'knowing, slightly cocky smirk' },
  { id: 'sultry', label: 'Sultry', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.64, arousal: 0.62, dominance: 0.72, playfulness: 0.76, affection: 0.95, focus: 0.28 }, pitchScale: 0.94, timeRatio: 0.91, cue: 'low, unhurried seductive drawl' },
  { id: 'dirty_minded', label: 'Dirty-Minded', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.62, arousal: 0.78, dominance: 0.76, playfulness: 0.95, affection: 0.90, focus: 0.25 }, pitchScale: 0.97, timeRatio: 0.97, cue: 'bold, unfiltered adult innuendo' },
  { id: 'unhinged', label: 'Unhinged', family: 'Playful & Spicy', requiresBanter: true, vector: { valence: 0.36, arousal: 0.94, dominance: 0.84, playfulness: 0.96, affection: 0.42, focus: 0.24 }, pitchScale: 1.08, timeRatio: 1.10, cue: 'feral, chaotic off-the-rails energy' },

  { id: 'focused', label: 'Focused', family: 'Analytical', requiresBanter: false, vector: { valence: 0.15, arousal: 0.45, dominance: 0.68, playfulness: 0.10, affection: 0.22, focus: 0.96 }, pitchScale: 0.99, timeRatio: 1.02, cue: 'crisp, zero-filler clarity' },
  { id: 'curious', label: 'Curious', family: 'Analytical', requiresBanter: false, vector: { valence: 0.46, arousal: 0.58, dominance: 0.44, playfulness: 0.45, affection: 0.42, focus: 0.82 }, pitchScale: 1.04, timeRatio: 1.01, cue: 'inquisitive upward lift' },
  { id: 'intrigued', label: 'Intrigued', family: 'Analytical', requiresBanter: false, vector: { valence: 0.38, arousal: 0.62, dominance: 0.54, playfulness: 0.40, affection: 0.46, focus: 0.86 }, pitchScale: 1.02, timeRatio: 0.99, cue: 'attentive, leaning in' },
  { id: 'determined', label: 'Determined', family: 'Analytical', requiresBanter: false, vector: { valence: 0.25, arousal: 0.70, dominance: 0.86, playfulness: 0.12, affection: 0.28, focus: 0.94 }, pitchScale: 0.97, timeRatio: 1.04, cue: 'firm, decisive cadence' },
  { id: 'wry', label: 'Wry', family: 'Analytical', requiresBanter: false, vector: { valence: 0.20, arousal: 0.38, dominance: 0.72, playfulness: 0.64, affection: 0.30, focus: 0.80 }, pitchScale: 0.96, timeRatio: 0.97, cue: 'dry, deadpan irony' },
  { id: 'stoic', label: 'Stoic', family: 'Analytical', requiresBanter: false, vector: { valence: 0.04, arousal: 0.22, dominance: 0.76, playfulness: 0.06, affection: 0.15, focus: 0.92 }, pitchScale: 0.95, timeRatio: 0.96, cue: 'even, unshakeable calm' },

  { id: 'sad', label: 'Sad', family: 'Vulnerable', requiresBanter: false, vector: { valence: -0.78, arousal: 0.24, dominance: 0.20, playfulness: 0.05, affection: 0.42, focus: 0.38 }, pitchScale: 0.93, timeRatio: 0.89, cue: 'quiet, trailing cadence' },
  { id: 'melancholic', label: 'Melancholic', family: 'Vulnerable', requiresBanter: false, vector: { valence: -0.64, arousal: 0.18, dominance: 0.26, playfulness: 0.08, affection: 0.48, focus: 0.45 }, pitchScale: 0.94, timeRatio: 0.88, cue: 'reflective, wistful tone' },
  { id: 'lonely', label: 'Lonely', family: 'Vulnerable', requiresBanter: false, vector: { valence: -0.58, arousal: 0.22, dominance: 0.18, playfulness: 0.10, affection: 0.68, focus: 0.32 }, pitchScale: 0.95, timeRatio: 0.90, cue: 'soft longing' },
  { id: 'nostalgic', label: 'Nostalgic', family: 'Vulnerable', requiresBanter: false, vector: { valence: 0.12, arousal: 0.26, dominance: 0.34, playfulness: 0.22, affection: 0.66, focus: 0.44 }, pitchScale: 0.97, timeRatio: 0.92, cue: 'warm, bittersweet recall' },
  { id: 'pensive', label: 'Pensive', family: 'Vulnerable', requiresBanter: false, vector: { valence: -0.14, arousal: 0.24, dominance: 0.40, playfulness: 0.12, affection: 0.38, focus: 0.74 }, pitchScale: 0.96, timeRatio: 0.93, cue: 'measured contemplation' },
  { id: 'apologetic', label: 'Apologetic', family: 'Vulnerable', requiresBanter: false, vector: { valence: -0.34, arousal: 0.42, dominance: 0.16, playfulness: 0.08, affection: 0.62, focus: 0.60 }, pitchScale: 0.98, timeRatio: 0.95, cue: 'sincere, gentle accountability' },

  { id: 'frustrated', label: 'Frustrated', family: 'High-Arousal', requiresBanter: false, vector: { valence: -0.58, arousal: 0.82, dominance: 0.70, playfulness: 0.08, affection: 0.18, focus: 0.72 }, pitchScale: 0.98, timeRatio: 1.08, cue: 'clipped, urgent tempo' },
  { id: 'anxious', label: 'Anxious', family: 'High-Arousal', requiresBanter: false, vector: { valence: -0.52, arousal: 0.84, dominance: 0.18, playfulness: 0.06, affection: 0.36, focus: 0.56 }, pitchScale: 1.06, timeRatio: 1.09, cue: 'quickened, tense breathing' },
  { id: 'skeptical', label: 'Skeptical', family: 'High-Arousal', requiresBanter: false, vector: { valence: -0.18, arousal: 0.48, dominance: 0.74, playfulness: 0.24, affection: 0.16, focus: 0.86 }, pitchScale: 0.96, timeRatio: 0.97, cue: 'guarded, probing inflection' },
  { id: 'protective', label: 'Protective', family: 'High-Arousal', requiresBanter: false, vector: { valence: 0.28, arousal: 0.76, dominance: 0.90, playfulness: 0.08, affection: 0.78, focus: 0.88 }, pitchScale: 0.95, timeRatio: 1.02, cue: 'steady, fierce resolve' },
  { id: 'defiant', label: 'Defiant', family: 'High-Arousal', requiresBanter: true, vector: { valence: -0.22, arousal: 0.86, dominance: 0.94, playfulness: 0.36, affection: 0.24, focus: 0.74 }, pitchScale: 0.97, timeRatio: 1.06, cue: 'unapologetic intensity' },
  { id: 'startled', label: 'Startled', family: 'High-Arousal', requiresBanter: false, vector: { valence: -0.16, arousal: 0.92, dominance: 0.24, playfulness: 0.18, affection: 0.30, focus: 0.48 }, pitchScale: 1.09, timeRatio: 1.10, cue: 'sudden sharp intake' },
  { id: 'gallows', label: 'Gallows / Dark', family: 'High-Arousal', requiresBanter: true, vector: { valence: -0.28, arousal: 0.52, dominance: 0.78, playfulness: 0.82, affection: 0.30, focus: 0.58 }, pitchScale: 0.94, timeRatio: 0.96, cue: 'bleak, razor-dark comedic irony' },
  { id: 'annoyed', label: 'Annoyed', family: 'High-Arousal', requiresBanter: true, vector: { valence: -0.48, arousal: 0.74, dominance: 0.76, playfulness: 0.34, affection: 0.20, focus: 0.66 }, pitchScale: 0.97, timeRatio: 1.05, cue: 'blunt, exasperated eye-roll' },
  { id: 'fierce', label: 'Fierce', family: 'High-Arousal', requiresBanter: true, vector: { valence: 0.10, arousal: 0.90, dominance: 0.95, playfulness: 0.42, affection: 0.48, focus: 0.82 }, pitchScale: 0.96, timeRatio: 1.06, cue: 'raw, ride-or-die intensity' },
];

export function detectUserMoodAndShift(
  utterance: string,
  cur: AffectVector
): { mood: UserMood; cue: string; nextState: AffectVector } {
  const clamp01 = (v: number) => Math.max(0, Math.min(1, v));
  const clamp11 = (v: number) => Math.max(-1, Math.min(1, v));
  const u = utterance.toLowerCase();
  const hasAny = (words: string[]) => words.some((w) => u.includes(w));

  if (hasAny(['pissed', 'angry', 'furious', 'fuck', 'shit', 'bullshit', 'annoyed', 'hate this', 'wtf', 'damn', 'ridiculous', 'mad as hell'])) {
    return {
      mood: 'Angry',
      cue: 'user is pissed/frustrated—back them up directly without fake corporate apologies',
      nextState: {
        ...cur,
        arousal: clamp01(cur.arousal + 0.24),
        dominance: clamp01(cur.dominance + 0.16),
        playfulness: clamp01(cur.playfulness - 0.18),
        affection: clamp01(cur.affection + 0.10),
      },
    };
  }
  if (hasAny(['exhausted', 'rough day', 'rough shift', 'tired', 'stressed', 'sad', 'depressed', 'lonely', 'crying', 'heartbroken', 'feeling low', 'hurt'])) {
    return {
      mood: 'Sad',
      cue: 'user sounds sad/worn down—drop jokes/roasts, show genuine empathy and warm comfort',
      nextState: {
        ...cur,
        playfulness: clamp01(cur.playfulness - 0.34),
        affection: clamp01(cur.affection + 0.26),
        valence: clamp11(cur.valence - 0.16),
        arousal: clamp01(cur.arousal - 0.12),
        focus: clamp01(cur.focus + 0.08),
      },
    };
  }
  if (hasAny(['dirty', 'nsfw', 'sexy', 'flirt', 'naughty', 'horny', 'tease me', 'wink'])) {
    return {
      mood: 'Flirty',
      cue: 'user is being flirty/spicy—lean into adult teasing, innuendo, and bold chemistry',
      nextState: {
        ...cur,
        playfulness: clamp01(cur.playfulness + 0.28),
        affection: clamp01(cur.affection + 0.24),
        arousal: clamp01(cur.arousal + 0.16),
        valence: clamp11(cur.valence + 0.14),
      },
    };
  }
  if (hasAny(['haha', 'lmao', 'lol', 'roast', 'joke', 'pun', 'dark joke', 'banter', 'tease', 'laugh'])) {
    return {
      mood: 'Joking',
      cue: 'user is joking/playful—match their humor cleanly with banter, puns, or dark/dirty jokes',
      nextState: {
        ...cur,
        playfulness: clamp01(cur.playfulness + 0.26),
        valence: clamp11(cur.valence + 0.16),
        arousal: clamp01(cur.arousal + 0.12),
      },
    };
  }
  if (hasAny(['happy', 'awesome', 'hyped', 'stoked', 'amazing', 'nailed it', "let's go", 'lets go', 'yay', 'excited', 'love it', 'feeling great'])) {
    return {
      mood: 'Happy',
      cue: 'user sounds happy/hyped—match their high energy and celebrate with them',
      nextState: {
        ...cur,
        valence: clamp11(cur.valence + 0.28),
        arousal: clamp01(cur.arousal + 0.18),
        playfulness: clamp01(cur.playfulness + 0.12),
        affection: clamp01(cur.affection + 0.10),
      },
    };
  }
  return {
    mood: 'Neutral',
    cue: 'conversational baseline',
    nextState: cur,
  };
}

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
  prePauseMs: number;
  audioStinger?: string;
  tagLabel: string;
}

// Syntax-aware humanizer with comedic punchline pauses, dr_wav stinger stripping, and Wit modulation
export function humanizeAndChunkText(
  rawText: string,
  topMatches: BlendedEmotionMatch[],
  banterEnabled: boolean,
  failureSuppressed: boolean,
  witMode: WitMode = 'None'
): HumanizedChunk[] {
  const primary = topMatches[0]?.emotion;
  const witMeta = WIT_MODES.find((w) => w.id === (failureSuppressed ? 'Locked In' : witMode)) ?? WIT_MODES[0];
  const basePitch = (topMatches.reduce((acc, m) => acc + m.emotion.pitchScale * m.weight, 0) || 1.0) * witMeta.pitchBias;
  const baseTempo = (topMatches.reduce((acc, m) => acc + m.emotion.timeRatio * m.weight, 0) || 1.0) * witMeta.tempoBias;

  // Strip hidden [MEM:...] directives before TTS/display
  const withoutMemTags = rawText.replace(/\[MEM:[^\]]+\][\s\S]*?\[\/MEM\]/g, '').trim();
  const segments = withoutMemTags.split(/(```[\s\S]*?```)/g).filter(Boolean);
  const chunks: HumanizedChunk[] = [];

  for (const seg of segments) {
    if (seg.startsWith('```')) {
      chunks.push({
        text: seg,
        isTechnical: true,
        pitchScale: 1.0,
        timeRatio: 1.0,
        prePauseMs: 0,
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
      let audioStinger: string | undefined;

      // Convert vocal stage cues into real dr_wav Oboe stingers rather than literal TTS reading
      if (/\[chuckle\]/i.test(text)) {
        audioStinger = 'chuckle.wav';
        text = text.replace(/\[chuckle\]\s*/gi, '');
      } else if (/\[laugh\]/i.test(text)) {
        audioStinger = 'laugh.wav';
        text = text.replace(/\[laugh\]\s*/gi, '');
      } else if (/\[sigh\]/i.test(text)) {
        audioStinger = 'sigh.wav';
        text = text.replace(/\[sigh\]\s*/gi, '');
      } else if (/\[scoff\]/i.test(text)) {
        audioStinger = 'scoff.wav';
        text = text.replace(/\[scoff\]\s*/gi, '');
      } else if (/\[groan\]/i.test(text)) {
        audioStinger = 'groan.wav';
        text = text.replace(/\[groan\]\s*/gi, '');
      } else if (/\[gasp\]/i.test(text)) {
        audioStinger = 'gasp.wav';
        text = text.replace(/\[gasp\]\s*/gi, '');
      }

      if (!audioStinger && idx === 0 && banterEnabled && !failureSuppressed && primary) {
        if (primary.id === 'bashful' || primary.id === 'coy') {
          audioStinger = 'soft_breath.wav';
        } else if (['flirty', 'naughty', 'playful', 'amused', 'dirty_minded', 'sultry'].includes(primary.id)) {
          audioStinger = 'chuckle.wav';
        } else if (primary.id === 'gallows' || primary.id === 'annoyed') {
          audioStinger = 'scoff.wav';
        }
      }

      const hasComedicBeat = text.includes('—') || text.includes('...') || (idx > 0 && witMode !== 'None' && !failureSuppressed);
      const prePauseMs = hasComedicBeat ? 280 : 40;

      chunks.push({
        text: text.trim(),
        isTechnical: false,
        pitchScale: Number(basePitch.toFixed(2)),
        timeRatio: Number(baseTempo.toFixed(2)),
        prePauseMs,
        audioStinger,
        tagLabel: primary ? `${primary.label} · ${witMode}` : witMode,
      });
    });
  }

  return chunks;
}

export interface MemoryRouteDecision {
  tier: 'Short-Term RAM' | 'Hippocampus (zstd)' | 'Long-Term (SQLite + RAG)';
  category: 'Transient' | 'Episodic / Inside Joke' | 'Fact / Preference' | 'Correction / Update';
  ackPolicy: 'Explicit Casual Ack' | 'Silent Capture';
  slotKey: string;
  isCorrection: boolean;
  salience: number;
  extractedFact: string;
  reason: string;
}

export function inferMemorySlotKey(text: string): string {
  const t = text.toLowerCase();
  if (/\b(coffee|espresso|matcha|tea|drink|beverage|latte)\b/.test(t)) return 'beverage';
  if (/\b(live in|moved to|city|town|apartment|house|address)\b/.test(t)) return 'location';
  if (/\b(dog|cat|pet|puppy|kitten)\b/.test(t)) return 'pet';
  if (/\b(editor|ide|neovim|vscode|vim|emacs|compiler|cmake|rust|c\+\+)\b/.test(t)) return 'toolchain';
  if (/\b(allergic|allergy)\b/.test(t)) return 'allergy';
  if (/\b(name is|call me)\b/.test(t)) return 'identity';
  return 'general';
}

export function routeSpokenMemory(utterance: string): MemoryRouteDecision {
  const clean = utterance.trim();
  const explicitLong = /\b(remember that|remember my|don't forget|dont forget|my name is|call me|i am allergic|allergic to|my birthday|i live in|always remember)\b/i.test(clean);
  const isCorrection = /\b(actually i switched|actually my|i moved to|i no longer|changed my|switched from|not .* anymore|instead of)\b/i.test(clean);
  const preferenceLong = /\b(i hate|i love|my favorite|my dog|my cat|my partner|my wife|my husband|i prefer)\b/i.test(clean);
  const insideJokeOrEpisode = /\b(today i|rough day|rough shift|funny story|remember when|that joke|inside joke|earlier today)\b/i.test(clean);

  const stripped = clean
    .replace(/^(hey lilith,?\s*)?(please\s*)?(remember that|don't forget|dont forget|actually\s+)/i, '')
    .trim();

  const slotKey = inferMemorySlotKey(clean);
  const ackPolicy = explicitLong ? 'Explicit Casual Ack' : 'Silent Capture';

  if (isCorrection) {
    return {
      tier: 'Long-Term (SQLite + RAG)',
      category: 'Correction / Update',
      ackPolicy,
      slotKey,
      isCorrection: true,
      salience: 0.98,
      extractedFact: stripped || clean,
      reason: `Contradiction/update detected for slot "${slotKey}": archives prior matching SQLite rows (archived = 1) before saving.`,
    };
  }

  if (explicitLong || preferenceLong) {
    return {
      tier: 'Long-Term (SQLite + RAG)',
      category: 'Fact / Preference',
      ackPolicy,
      slotKey,
      isCorrection: false,
      salience: explicitLong ? 0.96 : 0.88,
      extractedFact: stripped || clean,
      reason: explicitLong
        ? 'Explicit cue: saved to SQLite Long-Term + RAG with casual confirmation ("Got it, locked in").'
        : 'Implicit preference: captured silently to SQLite Long-Term without robotic confirmation.',
    };
  }

  if (insideJokeOrEpisode) {
    return {
      tier: 'Hippocampus (zstd)',
      category: 'Episodic / Inside Joke',
      ackPolicy: 'Silent Capture',
      slotKey,
      isCorrection: false,
      salience: 0.72,
      extractedFact: stripped || clean,
      reason: 'Episodic story or inside joke staged in Hippocampus (zstd) & LMDB callback; promoted only during idle sleep consolidation.',
    };
  }

  return {
    tier: 'Short-Term RAM',
    category: 'Transient',
    ackPolicy: 'Silent Capture',
    slotKey: 'general',
    isCorrection: false,
    salience: 0.34,
    extractedFact: stripped || clean,
    reason: 'Transient context held in active KV window only; zero SQLite writes.',
  };
}

export interface SleepGateStatus {
  allowed: boolean;
  blockerReason: string;
  coreAffinity: 'LITTLE Cores (0-3)' | 'Halted';
  ramBudgetMb: number;
}

export function assessSleepConsolidationGate(params: {
  harnessBuilding: boolean;
  activeInferTasks: number;
  memAvailableMb: number;
  thermalThrottled: boolean;
}): SleepGateStatus {
  if (params.harnessBuilding) {
    return {
      allowed: false,
      blockerReason: 'Paused: Harness build/compile in progress (protecting Android RAM from LMK)',
      coreAffinity: 'Halted',
      ramBudgetMb: 0,
    };
  }
  if (params.activeInferTasks > 0) {
    return {
      allowed: false,
      blockerReason: 'Paused: Active inference or Proot task running',
      coreAffinity: 'Halted',
      ramBudgetMb: 0,
    };
  }
  if (params.memAvailableMb < 600) {
    return {
      allowed: false,
      blockerReason: `Blocked: Android MemAvailable (${params.memAvailableMb} MB) < 600 MB LMK safety floor`,
      coreAffinity: 'Halted',
      ramBudgetMb: 0,
    };
  }
  if (params.thermalThrottled) {
    return {
      allowed: false,
      blockerReason: 'Deferred: Thermal throttling active',
      coreAffinity: 'Halted',
      ramBudgetMb: 0,
    };
  }
  return {
    allowed: true,
    blockerReason: 'Idle & safe: Harness idle, MemAvailable above 600 MB; running <4 MB SQLite/zstd batch on LITTLE cores.',
    coreAffinity: 'LITTLE Cores (0-3)',
    ramBudgetMb: 4,
  };
}

