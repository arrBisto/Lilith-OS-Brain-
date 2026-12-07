#include "mmap_table.hpp"
#include "soul_matrix.hpp"

#include <lmdb.h>
#include <rubberband/RubberBandStretcher.h>
#include <oboe/Oboe.h>
#if defined(LILITH_ENABLE_WHISPER) && defined(__has_include)
#  if __has_include(<whisper.h>)
#    define LILITH_HAS_WHISPER_HEADER 1
#    include <whisper.h>
#  endif
#endif
#if defined(LILITH_ENABLE_SHERPA_ONNX) && defined(__has_include)
#  if __has_include(<sherpa-onnx/c-api/c-api.h>)
#    define LILITH_HAS_SHERPA_HEADER 1
#    include <sherpa-onnx/c-api/c-api.h>
#  endif
#endif
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

namespace lilith::audio {

namespace {
float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
float clamp11(float v) { return std::clamp(v, -1.0f, 1.0f); }

std::string to_lower_copy(std::string_view s) {
  std::string out(s);
  for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return out;
}
}  // namespace

SoulMatrixEngine::SoulMatrixEngine(std::string lmdb_env_dir) : lmdb_dir_(std::move(lmdb_env_dir)) {
  std::filesystem::create_directories(lmdb_dir_);
  if (mdb_env_create(&lmdb_env_) == 0) {
    mdb_env_set_mapsize(lmdb_env_, 16ULL * 1024ULL * 1024ULL);
    if (mdb_env_open(lmdb_env_, lmdb_dir_.c_str(), 0, 0600) != 0) {
      mdb_env_close(lmdb_env_);
      lmdb_env_ = nullptr;
    }
  }
  apply_preset("balanced-companion");
}

SoulMatrixEngine::~SoulMatrixEngine() {
  std::lock_guard<std::mutex> lock(lmdb_mu_);
  if (lmdb_env_) {
    mdb_env_close(lmdb_env_);
    lmdb_env_ = nullptr;
  }
}

void SoulMatrixEngine::apply_preset(std::string_view preset_id) {
  struct PresetEntry {
    const char* id;
    const char* name;
    AffectVector baseline;
    float halfLifeMin;
    float mirrorGain;
    WitMode defaultWit;
  };
  static constexpr std::array<PresetEntry, 11> kPresets = {{
      {"balanced-companion", "Balanced Companion", {0.45f, 0.42f, 0.52f, 0.45f, 0.55f, 0.72f}, 25.0f, 0.65f, WitMode::DryDeadpan},
      {"playful-muse", "Playful Muse", {0.72f, 0.64f, 0.58f, 0.85f, 0.82f, 0.45f}, 35.0f, 0.82f, WitMode::FlirtyTease},
      {"shy-devotee", "Bashful Devotee", {0.52f, 0.38f, 0.22f, 0.42f, 0.84f, 0.58f}, 40.0f, 0.75f, WitMode::Puns},
      {"wry-strategist", "Wry Strategist", {0.18f, 0.48f, 0.78f, 0.56f, 0.28f, 0.88f}, 20.0f, 0.45f, WitMode::Sarcastic},
      {"stoic-tactician", "Stoic Tactician", {0.10f, 0.32f, 0.74f, 0.12f, 0.20f, 0.94f}, 15.0f, 0.30f, WitMode::LockedIn},
      {"unfiltered-rebel", "Unfiltered Rebel", {0.35f, 0.78f, 0.86f, 0.90f, 0.68f, 0.50f}, 30.0f, 0.70f, WitMode::PlayfulRoast},
      {"gallows-jester", "Gallows Jester", {0.22f, 0.60f, 0.76f, 0.88f, 0.48f, 0.54f}, 32.0f, 0.74f, WitMode::DarkHumor},
      {"velvet-vixen", "Velvet Vixen", {0.66f, 0.66f, 0.70f, 0.90f, 0.94f, 0.32f}, 38.0f, 0.84f, WitMode::DirtyInnuendo},
      {"unfiltered-bestie", "Unfiltered Bestie", {0.48f, 0.74f, 0.80f, 0.88f, 0.78f, 0.48f}, 30.0f, 0.82f, WitMode::BluntProfanity},
      {"chaotic-gremlin", "Chaotic Gremlin", {0.54f, 0.88f, 0.76f, 0.96f, 0.60f, 0.30f}, 28.0f, 0.78f, WitMode::ChaoticTease},
      {"sassy-diva", "Sassy", {0.42f, 0.72f, 0.85f, 0.84f, 0.44f, 0.58f}, 30.0f, 0.78f, WitMode::Sassy},
  }};
  const std::string lower_id = to_lower_copy(preset_id);
  for (const auto& p : kPresets) {
    if (p.id == lower_id || to_lower_copy(p.name) == lower_id) {
      baseline_ = p.baseline;
      state_ = p.baseline;
      half_life_min_ = p.halfLifeMin;
      mirror_gain_ = p.mirrorGain;
      wit_mode_ = p.defaultWit;
      return;
    }
  }
}

namespace {
constexpr std::array<WitBias, 13> kWitBiases = {{
    {WitMode::None, "None", 1.00f, 1.00f, "direct, natural tone"},
    {WitMode::Sarcastic, "Sarcastic", 0.94f, 0.97f, "dry sarcasm with deadpan understatement"},
    {WitMode::Puns, "Puns", 1.05f, 1.03f, "clever wordplay and quick puns"},
    {WitMode::DadJokes, "Dad Jokes", 1.03f, 0.98f, "corny, unapologetic one-liners"},
    {WitMode::PlayfulRoast, "Playful Roast", 1.02f, 1.05f, "light-hearted teasing and friendly jabs"},
    {WitMode::DryDeadpan, "Dry Deadpan", 0.93f, 0.95f, "flat, razor-dry observational wit"},
    {WitMode::FlirtyTease, "Flirty Tease", 1.01f, 0.96f, "warm, charming teasing banter"},
    {WitMode::DarkHumor, "Dark Humor", 0.95f, 0.97f, "unfiltered gallows humor, morbid irony & twisted jokes"},
    {WitMode::DirtyInnuendo, "Dirty Innuendo", 0.98f, 0.95f, "adult flirting, double entendres, filthy puns & NSFW teasing"},
    {WitMode::BluntProfanity, "Blunt Profanity", 1.01f, 1.04f, "casual swearing/cussing like a real foul-mouthed friend"},
    {WitMode::ChaoticTease, "Chaotic Tease", 1.06f, 1.08f, "feral teasing, snappy roasts & unhinged puns"},
    {WitMode::Sassy, "Sassy", 1.03f, 1.06f, "sharp, confident attitude, snappy comebacks & playful eye-rolls"},
    {WitMode::LockedIn, "Locked In", 0.99f, 1.02f, "locked in strictly on code, bugs, build & execution"},
}};

const WitBias& lookup_wit(WitMode m) {
  for (const auto& w : kWitBiases) {
    if (w.mode == m) return w;
  }
  return kWitBiases[0];
}
}  // namespace

void SoulMatrixEngine::set_wit_by_name(std::string_view name) noexcept {
  const std::string lower = to_lower_copy(name);
  for (const auto& w : kWitBiases) {
    if (to_lower_copy(w.label) == lower) {
      wit_mode_ = w.mode;
      return;
    }
  }
}

std::string SoulMatrixEngine::wit_label() const { return lookup_wit(wit_mode_).label; }
std::string SoulMatrixEngine::wit_prompt_cue() const { return lookup_wit(wit_mode_).promptCue; }

std::string SoulMatrixEngine::user_mood_label() const {
  switch (last_user_mood_) {
    case UserMood::Happy: return "Happy";
    case UserMood::Sad: return "Sad";
    case UserMood::Joking: return "Joking";
    case UserMood::Angry: return "Angry";
    case UserMood::Flirty: return "Flirty";
    case UserMood::Neutral:
    default: return "Neutral";
  }
}

std::string SoulMatrixEngine::user_mood_cue() const {
  switch (last_user_mood_) {
    case UserMood::Happy:
      return "user sounds happy/hyped—match their high energy and celebrate with them";
    case UserMood::Sad:
      return "user sounds sad/worn down—drop jokes/roasts, show genuine empathy and warm comfort";
    case UserMood::Joking:
      return "user is joking/playful—match their humor cleanly with banter, puns, or dark/dirty jokes";
    case UserMood::Angry:
      return "user is pissed/frustrated—back them up directly without fake corporate apologies";
    case UserMood::Flirty:
      return "user is being flirty/spicy—lean into adult teasing, innuendo, and bold chemistry";
    case UserMood::Neutral:
    default:
      return "conversational baseline";
  }
}

void SoulMatrixEngine::apply_exponential_decay(float dt_minutes) {
  if (dt_minutes <= 0.0f) return;
  const float factor = std::exp(-0.69314718f * dt_minutes / std::max(1.0f, half_life_min_));
  auto lerp = [factor](float cur, float base) { return base + (cur - base) * factor; };
  state_.valence = lerp(state_.valence, baseline_.valence);
  state_.arousal = lerp(state_.arousal, baseline_.arousal);
  state_.dominance = lerp(state_.dominance, baseline_.dominance);
  state_.playfulness = lerp(state_.playfulness, baseline_.playfulness);
  state_.affection = lerp(state_.affection, baseline_.affection);
  state_.focus = lerp(state_.focus, baseline_.focus);
}

void SoulMatrixEngine::sync_elapsed_decay() {
  const auto now = std::chrono::steady_clock::now();
  const float dt_min =
      std::chrono::duration<float, std::ratio<60>>(now - last_turn_tp_).count();
  last_turn_tp_ = now;
  if (dt_min >= 0.25f) {
    apply_exponential_decay(dt_min);
  }
}

void SoulMatrixEngine::mirror_whisper_cadence(const WhisperProsodyFrame& stt) {
  const float rate_norm = clamp01((stt.wordsPerSec - 1.5f) / 2.5f);
  state_.arousal = clamp01(state_.arousal + mirror_gain_ * 0.25f * (stt.rmsEnergy + rate_norm - 0.8f));
  state_.focus = clamp01(state_.focus + mirror_gain_ * 0.20f * (rate_norm - stt.pauseRatio));
  state_.valence = clamp11(state_.valence + mirror_gain_ * 0.30f * stt.textSentiment);
  if (stt.wordsPerSec > 3.2f) {
    state_.playfulness = clamp01(state_.playfulness * 0.75f);
  }
}

UserMood SoulMatrixEngine::apply_topic_and_time_drift(const std::string& utterance, int local_hour) {
  sync_elapsed_decay();

  // Late-night softening (22:00..04:59): lowers hyper arousal and raises tender affection
  if (local_hour >= 22 || local_hour <= 4) {
    state_.arousal = clamp01(state_.arousal - 0.14f);
    state_.affection = clamp01(state_.affection + 0.12f);
  }

  const std::string lower_u = to_lower_copy(utterance);
  const auto has_any = [&lower_u](std::initializer_list<const char*> words) {
    for (const char* w : words) {
      if (lower_u.find(w) != std::string::npos) return true;
    }
    return false;
  };

  if (has_any({"pissed", "angry", "furious", "fuck", "shit", "bullshit", "annoyed", "hate this", "wtf", "damn", "ridiculous", "mad as hell"})) {
    last_user_mood_ = UserMood::Angry;
    state_.arousal = clamp01(state_.arousal + 0.24f);
    state_.dominance = clamp01(state_.dominance + 0.16f);
    state_.playfulness = clamp01(state_.playfulness - 0.18f);
    state_.affection = clamp01(state_.affection + 0.10f);
  } else if (has_any({"exhausted", "rough day", "rough shift", "tired", "stressed", "sad", "depressed", "lonely", "crying", "heartbroken", "feeling low", "hurt"})) {
    last_user_mood_ = UserMood::Sad;
    state_.playfulness = clamp01(state_.playfulness - 0.34f);
    state_.affection = clamp01(state_.affection + 0.26f);
    state_.valence = clamp11(state_.valence - 0.16f);
    state_.arousal = clamp01(state_.arousal - 0.12f);
    state_.focus = clamp01(state_.focus + 0.08f);
  } else if (has_any({"dirty", "nsfw", "sexy", "flirt", "naughty", "horny", "tease me", "wink"})) {
    last_user_mood_ = UserMood::Flirty;
    state_.playfulness = clamp01(state_.playfulness + 0.28f);
    state_.affection = clamp01(state_.affection + 0.24f);
    state_.arousal = clamp01(state_.arousal + 0.16f);
    state_.valence = clamp11(state_.valence + 0.14f);
  } else if (has_any({"haha", "lmao", "lol", "roast", "joke", "pun", "dark joke", "banter", "tease", "laugh"})) {
    last_user_mood_ = UserMood::Joking;
    state_.playfulness = clamp01(state_.playfulness + 0.26f);
    state_.valence = clamp11(state_.valence + 0.16f);
    state_.arousal = clamp01(state_.arousal + 0.12f);
  } else if (has_any({"happy", "awesome", "hyped", "stoked", "amazing", "nailed it", "let's go", "lets go", "yay", "excited", "love it", "feeling great"})) {
    last_user_mood_ = UserMood::Happy;
    state_.valence = clamp11(state_.valence + 0.28f);
    state_.arousal = clamp01(state_.arousal + 0.18f);
    state_.playfulness = clamp01(state_.playfulness + 0.12f);
    state_.affection = clamp01(state_.affection + 0.10f);
  } else {
    last_user_mood_ = UserMood::Neutral;
  }
  return last_user_mood_;
}

void SoulMatrixEngine::register_barge_in() {
  barge_in_interrupted_ = true;
  state_.arousal = clamp01(state_.arousal + 0.18f);
  state_.dominance = clamp01(state_.dominance - 0.08f);
}

std::vector<BlendedEmotion> SoulMatrixEngine::top_k_blend(
    bool banter_enabled,
    bool failure_suppressed,
    size_t k) const {
  AffectVector eff = state_;
  if (failure_suppressed) {
    eff.playfulness = std::min(eff.playfulness, 0.12f);
    eff.affection = std::min(eff.affection, 0.30f);
    eff.focus = std::max(eff.focus, 0.92f);
  }
  const bool allow_spicy = banter_enabled && !failure_suppressed;

  struct Scored {
    const EmotionCentroid* ptr = nullptr;
    float score = 0.0f;
  };
  std::array<Scored, kEmotionSpectrum.size()> all{};
  size_t count = 0;

  for (const auto& e : kEmotionSpectrum) {
    if (e.requiresBanter && !allow_spicy) continue;
    const float d2 =
        (eff.valence - e.vec.valence) * (eff.valence - e.vec.valence) +
        (eff.arousal - e.vec.arousal) * (eff.arousal - e.vec.arousal) +
        (eff.dominance - e.vec.dominance) * (eff.dominance - e.vec.dominance) +
        (eff.playfulness - e.vec.playfulness) * (eff.playfulness - e.vec.playfulness) +
        (eff.affection - e.vec.affection) * (eff.affection - e.vec.affection) +
        (eff.focus - e.vec.focus) * (eff.focus - e.vec.focus);
    all[count++] = {&e, std::exp(-d2 * 3.2f)};
  }

  const size_t n = std::min(k, count);
  std::partial_sort(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(n),
                    all.begin() + static_cast<std::ptrdiff_t>(count),
                    [](const Scored& a, const Scored& b) { return a.score > b.score; });

  float sum = 0.0f;
  for (size_t i = 0; i < n; ++i) sum += all[i].score;
  if (sum <= 0.0f) sum = 1.0f;

  std::vector<BlendedEmotion> out;
  out.reserve(n);
  for (size_t i = 0; i < n; ++i) {
    out.push_back({all[i].ptr, all[i].score / sum});
  }
  return out;
}

std::string SoulMatrixEngine::format_inja_blend(bool banter_enabled, bool failure_suppressed) const {
  auto top = top_k_blend(banter_enabled, failure_suppressed, 3);
  std::ostringstream ss;
  for (size_t i = 0; i < top.size(); ++i) {
    if (i > 0) ss << " + ";
    ss << static_cast<int>(std::round(top[i].weight * 100.0f)) << "% " << top[i].emotion->label;
  }
  if (!top.empty()) ss << " (" << top[0].emotion->cue << ")";
  return ss.str();
}

std::string SoulMatrixEngine::format_avatar_state_json(bool banter_enabled, bool failure_suppressed) const {
  auto top = top_k_blend(banter_enabled, failure_suppressed, 2);
  const std::string primary = top.empty() ? "Balanced" : top[0].emotion->label;
  std::ostringstream ss;
  ss << "{"
     << "\"pluginId\":\"soul-avatar-sync\","
     << "\"title\":\"Avatar Expression State\","
     << "\"layout\":\"form\","
     << "\"fields\":["
     << "{\"id\":\"primaryMood\",\"type\":\"text\",\"label\":\"Live Expression\",\"value\":\"" << primary << "\"},"
     << "{\"id\":\"userMood\",\"type\":\"text\",\"label\":\"Detected User Mood\",\"value\":\"" << user_mood_label() << "\"},"
     << "{\"id\":\"witMode\",\"type\":\"text\",\"label\":\"Active Wit Mode\",\"value\":\"" << wit_label() << "\"},"
     << "{\"id\":\"bargeIn\",\"type\":\"toggle\",\"label\":\"Barge-In Cutover\",\"value\":" << (barge_in_interrupted_ ? "true" : "false") << "}"
     << "]"
     << "}";
  return ss.str();
}

std::vector<TtsProsodyChunk> SoulMatrixEngine::humanize_and_chunk(
    const std::string& raw_reply,
    bool banter_enabled,
    bool failure_suppressed) const {
  auto top = top_k_blend(banter_enabled, failure_suppressed, 3);
  const auto& wit = lookup_wit(failure_suppressed ? WitMode::LockedIn : wit_mode_);
  float pitch = 1.0f;
  float tempo = 1.0f;
  std::string primary_id = "neutral";
  std::string tag = "Neutral";
  auto map_filament_keyword = [](const std::string& eid) -> const char* {
    if (eid == "happy" || eid == "euphoric" || eid == "proud") return "happy";
    if (eid == "affectionate" || eid == "tender" || eid == "serene" || eid == "nostalgic") return "warm";
    if (eid == "playful" || eid == "amused") return "playful";
    if (eid == "flirty" || eid == "sultry" || eid == "dirty_minded" || eid == "naughty") return "flirty";
    if (eid == "sassy" || eid == "teasing" || eid == "mischievous" || eid == "smug" || eid == "coy") return "tease";
    if (eid == "curious" || eid == "intrigued" || eid == "startled") return "curious";
    if (eid == "sad" || eid == "lonely" || eid == "apologetic") return "sad";
    if (eid == "melancholic" || eid == "pensive") return "melancholy";
    if (eid == "fierce" || eid == "defiant" || eid == "protective" || eid == "annoyed" || eid == "frustrated") return "fierce";
    if (eid == "focused" || eid == "determined" || eid == "stoic" || eid == "wry" || eid == "skeptical") return "strict";
    if (eid == "unhinged" || eid == "gallows") return "tease";
    if (eid == "bashful") return "warm";
    return "warm";
  };

  if (!top.empty()) {
    pitch = 0.0f;
    tempo = 0.0f;
    for (const auto& b : top) {
      pitch += b.emotion->pitchScale * b.weight;
      tempo += b.emotion->timeRatio * b.weight;
    }
    primary_id = top[0].emotion->id;
    const char* filament_kw = map_filament_keyword(primary_id);
    tag = std::string(filament_kw) + " (" + top[0].emotion->label + " · " + wit.label + ")";
  }
  pitch *= wit.pitchBias;
  tempo *= wit.tempoBias;

  // Strip hidden [MEM:...] blocks before TTS synthesis
  std::string cleaned = raw_reply;
  for (;;) {
    size_t m_start = cleaned.find("[MEM:");
    if (m_start == std::string::npos) break;
    size_t m_end = cleaned.find("[/MEM]", m_start);
    if (m_end == std::string::npos) break;
    cleaned.erase(m_start, (m_end + 6) - m_start);
  }

  std::vector<TtsProsodyChunk> chunks;
  size_t pos = 0;
  size_t clause_idx = 0;
  while (pos < cleaned.size()) {
    size_t code_start = cleaned.find("```", pos);
    std::string prose = cleaned.substr(pos, code_start == std::string::npos ? std::string::npos : code_start - pos);
    if (!prose.empty()) {
      std::string current;
      auto flush_clause = [&]() {
        if (current.empty()) return;
        std::string stinger;
        auto strip_cue = [&](const std::string& cue, const std::string& wav) {
          size_t p = current.find(cue);
          if (p != std::string::npos) {
            current.erase(p, cue.size());
            stinger = wav;
          }
        };
        strip_cue("[chuckle]", "chuckle.wav");
        strip_cue("[laugh]", "laugh.wav");
        strip_cue("[sigh]", "sigh.wav");
        strip_cue("[scoff]", "scoff.wav");
        strip_cue("[groan]", "groan.wav");
        strip_cue("[gasp]", "gasp.wav");
        if (stinger.empty() && clause_idx == 0 && banter_enabled && !failure_suppressed) {
          if (primary_id == "bashful" || primary_id == "coy") stinger = "soft_breath.wav";
          else if (primary_id == "flirty" || primary_id == "naughty" || primary_id == "playful" ||
                   primary_id == "amused" || primary_id == "dirty_minded" || primary_id == "sultry") stinger = "chuckle.wav";
          else if (primary_id == "gallows" || primary_id == "annoyed") stinger = "scoff.wav";
        }
        const bool comedic_beat = (current.find("...") != std::string::npos) || (clause_idx > 0 && wit_mode_ != WitMode::None && !failure_suppressed);
        chunks.push_back({current, false, pitch, tempo, comedic_beat ? 280 : 40, stinger, tag});
        current.clear();
        ++clause_idx;
      };
      for (char ch : prose) {
        current.push_back(ch);
        if ((ch == '.' || ch == '!' || ch == '?' || ch == ';') && current.size() >= 10) {
          flush_clause();
        }
      }
      flush_clause();
    }
    if (code_start == std::string::npos) break;
    size_t code_end = cleaned.find("```", code_start + 3);
    if (code_end == std::string::npos) {
      chunks.push_back({cleaned.substr(code_start), true, 1.0f, 1.0f, 0, "", "Technical"});
      break;
    }
    chunks.push_back({cleaned.substr(code_start, code_end + 3 - code_start), true, 1.0f, 1.0f, 0, "", "Technical"});
    pos = code_end + 3;
  }
  return chunks;
}

void SoulMatrixEngine::save_rapport_lmdb(const std::string& bot_id) const {
  std::lock_guard<std::mutex> lock(lmdb_mu_);
  if (!lmdb_env_) return;
  MDB_txn* txn = nullptr;
  if (mdb_txn_begin(lmdb_env_, nullptr, 0, &txn) == 0) {
    MDB_dbi dbi;
    if (mdb_dbi_open(txn, nullptr, 0, &dbi) == 0) {
      MDB_val key{bot_id.size(), const_cast<char*>(bot_id.data())};
      AffectVector copy = state_;
      MDB_val val{sizeof(AffectVector), &copy};
      mdb_put(txn, dbi, &key, &val, 0);
    }
    mdb_txn_commit(txn);
  }
}

void SoulMatrixEngine::load_rapport_lmdb(const std::string& bot_id) {
  std::lock_guard<std::mutex> lock(lmdb_mu_);
  if (!lmdb_env_) return;
  MDB_txn* txn = nullptr;
  if (mdb_txn_begin(lmdb_env_, nullptr, MDB_RDONLY, &txn) == 0) {
    MDB_dbi dbi;
    if (mdb_dbi_open(txn, nullptr, 0, &dbi) == 0) {
      MDB_val key{bot_id.size(), const_cast<char*>(bot_id.data())};
      MDB_val val{};
      if (mdb_get(txn, dbi, &key, &val) == 0 && val.mv_size == sizeof(AffectVector)) {
        state_ = *static_cast<const AffectVector*>(val.mv_data);
      }
    }
    mdb_txn_abort(txn);
  }
}

void SoulMatrixEngine::save_callback_hook_lmdb(const std::string& bot_id, const std::string& hook_text) const {
  const std::string key_str = "hook:" + bot_id;
  std::lock_guard<std::mutex> lock(lmdb_mu_);
  if (!lmdb_env_) return;
  MDB_txn* txn = nullptr;
  if (mdb_txn_begin(lmdb_env_, nullptr, 0, &txn) == 0) {
    MDB_dbi dbi;
    if (mdb_dbi_open(txn, nullptr, 0, &dbi) == 0) {
      MDB_val key{key_str.size(), const_cast<char*>(key_str.data())};
      MDB_val val{hook_text.size(), const_cast<char*>(hook_text.data())};
      mdb_put(txn, dbi, &key, &val, 0);
    }
    mdb_txn_commit(txn);
  }
}

std::string SoulMatrixEngine::load_callback_hook_lmdb(const std::string& bot_id) const {
  const std::string key_str = "hook:" + bot_id;
  std::string result;
  std::lock_guard<std::mutex> lock(lmdb_mu_);
  if (!lmdb_env_) return result;
  MDB_txn* txn = nullptr;
  if (mdb_txn_begin(lmdb_env_, nullptr, MDB_RDONLY, &txn) == 0) {
    MDB_dbi dbi;
    if (mdb_dbi_open(txn, nullptr, 0, &dbi) == 0) {
      MDB_val key{key_str.size(), const_cast<char*>(key_str.data())};
      MDB_val val{};
      if (mdb_get(txn, dbi, &key, &val) == 0 && val.mv_size > 0) {
        result.assign(static_cast<const char*>(val.mv_data), val.mv_size);
      }
    }
    mdb_txn_abort(txn);
  }
  return result;
}

class SoulMatrixStore {
 public:
  bool load_dictionary(const char* mmap_path) {
    return tags_.open_file(mmap_path, /*expected_version=*/1);
  }

  std::string_view lookup_tag(std::string_view tag) const noexcept {
    return tags_.find(tag);
  }

 private:
  io::MmapReadonlyTable tags_;
};

bool WhisperSttEngine::init(const std::string& whisper_gguf_path) {
  shutdown();
#if defined(LILITH_HAS_WHISPER_HEADER)
  if (!std::filesystem::exists(whisper_gguf_path)) return false;
  whisper_context_params cparams = whisper_context_default_params();
  ctx_ = whisper_init_from_file_with_params(whisper_gguf_path.c_str(), cparams);
  ready_ = (ctx_ != nullptr);
#else
  (void)whisper_gguf_path;
  ready_ = false;
#endif
  return ready_;
}

WhisperProsodyFrame WhisperSttEngine::transcribe_and_extract_prosody(
    const std::vector<float>& pcm16k_mono,
    std::string& out_transcript) {
  WhisperProsodyFrame frame;
  out_transcript.clear();
  if (pcm16k_mono.empty()) return frame;

  double sum_sq = 0.0;
  size_t silent_samples = 0;
  for (float s : pcm16k_mono) {
    sum_sq += static_cast<double>(s) * static_cast<double>(s);
    if (std::abs(s) < 0.015f) ++silent_samples;
  }
  frame.rmsEnergy = clamp01(static_cast<float>(std::sqrt(sum_sq / pcm16k_mono.size()) * 3.5));
  frame.pauseRatio = clamp01(static_cast<float>(silent_samples) / static_cast<float>(pcm16k_mono.size()));

#if defined(LILITH_HAS_WHISPER_HEADER)
  if (ready_ && ctx_) {
    auto* wctx = static_cast<whisper_context*>(ctx_);
    whisper_full_params wparams = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
    wparams.n_threads = 4;
    wparams.print_progress = false;
    wparams.print_timestamps = false;
    if (whisper_full(wctx, wparams, pcm16k_mono.data(), static_cast<int>(pcm16k_mono.size())) == 0) {
      const int n_seg = whisper_full_n_segments(wctx);
      for (int i = 0; i < n_seg; ++i) {
        if (i > 0) out_transcript.push_back(' ');
        out_transcript += whisper_full_get_segment_text(wctx, i);
      }
      int words = 0;
      std::istringstream iss(out_transcript);
      std::string tok;
      while (iss >> tok) ++words;
      const float dur_sec = std::max(0.25f, static_cast<float>(pcm16k_mono.size()) / 16000.0f);
      frame.wordsPerSec = static_cast<float>(words) / dur_sec;
    }
  }
#endif
  return frame;
}

void WhisperSttEngine::shutdown() {
#if defined(LILITH_HAS_WHISPER_HEADER)
  if (ctx_) {
    whisper_free(static_cast<whisper_context*>(ctx_));
    ctx_ = nullptr;
  }
#endif
  ready_ = false;
}

bool SileroVadDetector::init(const std::string& silero_onnx_path, float threshold) {
  shutdown();
  threshold_ = threshold;
#if defined(LILITH_HAS_SHERPA_HEADER)
  if (!std::filesystem::exists(silero_onnx_path)) return false;
  SherpaOnnxVadModelConfig cfg{};
  std::memset(&cfg, 0, sizeof(cfg));
  cfg.silero_vad.model = silero_onnx_path.c_str();
  cfg.silero_vad.threshold = threshold_;
  cfg.silero_vad.min_silence_duration = 0.25f;
  cfg.silero_vad.min_speech_duration = 0.12f;
  cfg.sample_rate = 16000;
  cfg.num_threads = 1;
  vad_ = const_cast<SherpaOnnxVoiceActivityDetector*>(SherpaOnnxCreateVoiceActivityDetector(&cfg, 30.0f));
  ready_ = (vad_ != nullptr);
#else
  (void)silero_onnx_path;
  ready_ = false;
#endif
  return ready_;
}

bool SileroVadDetector::is_speech_barge_in(const std::vector<float>& pcm16k_frame, float& out_prob) {
  out_prob = 0.0f;
  if (pcm16k_frame.empty()) return false;
#if defined(LILITH_HAS_SHERPA_HEADER)
  if (ready_ && vad_) {
    auto* handle = static_cast<const SherpaOnnxVoiceActivityDetector*>(vad_);
    SherpaOnnxVoiceActivityDetectorAcceptWaveform(handle, pcm16k_frame.data(), static_cast<int32_t>(pcm16k_frame.size()));
    const bool detected = SherpaOnnxVoiceActivityDetectorDetected(handle) != 0;
    out_prob = detected ? 0.90f : 0.05f;
    return detected;
  }
#endif
  double sum_sq = 0.0;
  for (float s : pcm16k_frame) sum_sq += static_cast<double>(s) * static_cast<double>(s);
  out_prob = clamp01(static_cast<float>(std::sqrt(sum_sq / pcm16k_frame.size()) * 4.0));
  return out_prob >= threshold_;
}

void SileroVadDetector::shutdown() {
#if defined(LILITH_HAS_SHERPA_HEADER)
  if (vad_) {
    SherpaOnnxDestroyVoiceActivityDetector(static_cast<const SherpaOnnxVoiceActivityDetector*>(vad_));
    vad_ = nullptr;
  }
#endif
  ready_ = false;
}

bool KokoroTtsStreamer::init(const std::string& kokoro_model_dir) {
  shutdown();
#if defined(LILITH_HAS_SHERPA_HEADER)
  const std::string model_onnx = kokoro_model_dir + "/model.onnx";
  const std::string voices_bin = kokoro_model_dir + "/voices.bin";
  const std::string tokens_txt = kokoro_model_dir + "/tokens.txt";
  const std::string data_dir = kokoro_model_dir + "/espeak-ng-data";
  if (!std::filesystem::exists(model_onnx) || !std::filesystem::exists(tokens_txt)) return false;
  SherpaOnnxOfflineTtsConfig cfg{};
  std::memset(&cfg, 0, sizeof(cfg));
  cfg.model.kokoro.model = model_onnx.c_str();
  cfg.model.kokoro.voices = voices_bin.c_str();
  cfg.model.kokoro.tokens = tokens_txt.c_str();
  cfg.model.kokoro.data_dir = data_dir.c_str();
  cfg.model.num_threads = 2;
  tts_ = const_cast<SherpaOnnxOfflineTts*>(SherpaOnnxCreateOfflineTts(&cfg));
  ready_ = (tts_ != nullptr);
#else
  (void)kokoro_model_dir;
  ready_ = false;
#endif
  return ready_;
}

std::vector<float> KokoroTtsStreamer::synthesize_clause_with_prosody(
    const TtsProsodyChunk& chunk,
    int speaker_id,
    int* out_sample_rate) {
  std::vector<float> pcm;
  if (out_sample_rate) *out_sample_rate = 24000;
#if defined(LILITH_HAS_SHERPA_HEADER)
  if (ready_ && tts_ && !chunk.text.empty()) {
    auto* handle = static_cast<const SherpaOnnxOfflineTts*>(tts_);
    const SherpaOnnxGeneratedAudio* audio = SherpaOnnxOfflineTtsGenerate(handle, chunk.text.c_str(), speaker_id, chunk.timeRatio);
    if (audio) {
      if (out_sample_rate) *out_sample_rate = audio->sample_rate;
      if (audio->samples && audio->n > 0) {
        pcm.assign(audio->samples, audio->samples + audio->n);
        if (std::abs(chunk.pitchScale - 1.0f) > 0.01f) {
          RubberBand::RubberBandStretcher stretcher(
              static_cast<size_t>(audio->sample_rate),
              1,
              RubberBand::RubberBandStretcher::OptionProcessRealTime,
              1.0,
              static_cast<double>(chunk.pitchScale));
          const float* in_ptr = pcm.data();
          stretcher.process(&in_ptr, pcm.size(), true);
          const int avail = stretcher.available();
          if (avail > 0) {
            std::vector<float> shifted(static_cast<size_t>(avail));
            float* out_ptr = shifted.data();
            stretcher.retrieve(&out_ptr, static_cast<size_t>(avail));
            pcm.swap(shifted);
          }
        }
      }
      SherpaOnnxDestroyOfflineTtsGeneratedAudio(audio);
    }
  }
#else
  (void)chunk;
  (void)speaker_id;
#endif
  return pcm;
}

void KokoroTtsStreamer::shutdown() {
#if defined(LILITH_HAS_SHERPA_HEADER)
  if (tts_) {
    SherpaOnnxDestroyOfflineTts(static_cast<const SherpaOnnxOfflineTts*>(tts_));
    tts_ = nullptr;
  }
#endif
  ready_ = false;
}

AudioPipelineStatus probe_native_audio_pipeline() {
  AudioPipelineStatus st;
#if defined(LILITH_HAS_WHISPER_HEADER)
  st.whisperReady = true;
#endif
#if defined(LILITH_HAS_SHERPA_HEADER)
  const char* data_dir = std::getenv("LILITH_DATA_DIR");
  const std::string kokoro_staged = data_dir ? (std::string(data_dir) + "/tts/kokoro-en-v0_19/model.onnx") : "";
  const std::string vad_staged = data_dir ? (std::string(data_dir) + "/vad/silero_vad.onnx") : "";
  st.kokoroReady = (!kokoro_staged.empty() && std::filesystem::exists(kokoro_staged)) ||
                   std::filesystem::exists("/opt/lilith/models/kokoro-en-v0_19/model.onnx");
  st.sileroVadReady = (!vad_staged.empty() && std::filesystem::exists(vad_staged)) ||
                      std::filesystem::exists("/opt/lilith/models/silero_vad.onnx");
#endif
  return st;
}

}  // namespace lilith::audio
