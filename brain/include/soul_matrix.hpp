#pragma once

#include <array>
#include <chrono>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

struct MDB_env;

namespace lilith::audio {

struct AffectVector {
  float valence = 0.45f;      // -1.0 (sad/distressed) .. +1.0 (happy/euphoric)
  float arousal = 0.42f;      //  0.0 (calm/sleepy)    ..  1.0 (intense/startled)
  float dominance = 0.52f;    //  0.0 (bashful/shy)    ..  1.0 (bold/defiant)
  float playfulness = 0.45f;  //  0.0 (deadpan)        ..  1.0 (playful/naughty)
  float affection = 0.55f;    //  0.0 (guarded)        ..  1.0 (tender/flirty)
  float focus = 0.72f;        //  0.0 (wandering)      ..  1.0 (laser-analytical)
};

struct EmotionCentroid {
  const char* id;
  const char* label;
  bool requiresBanter;
  AffectVector vec;
  float pitchScale;
  float timeRatio;
  const char* cue;
};

struct PersonalityPreset {
  const char* id;
  const char* name;
  AffectVector baseline;
  float halfLifeMin;
  float mirrorGain;
};

struct WhisperProsodyFrame {
  float wordsPerSec = 2.4f;
  float rmsEnergy = 0.35f;
  float pauseRatio = 0.18f;
  float textSentiment = 0.0f;  // -1.0 .. +1.0
};

enum class WitMode {
  None,
  Sarcastic,
  Puns,
  DadJokes,
  PlayfulRoast,
  DryDeadpan,
  FlirtyTease,
  DarkHumor,
  DirtyInnuendo,
  BluntProfanity,
  ChaoticTease,
  Sassy,
  LockedIn,
};

enum class UserMood {
  Neutral,
  Happy,
  Sad,
  Joking,
  Angry,
  Flirty,
};

struct WitBias {
  WitMode mode;
  const char* label;
  float pitchBias;
  float tempoBias;
  const char* promptCue;
};

struct BlendedEmotion {
  const EmotionCentroid* emotion = nullptr;
  float weight = 0.0f;
};

struct TtsProsodyChunk {
  std::string text;
  bool isTechnical = false;
  float pitchScale = 1.0f;
  float timeRatio = 1.0f;
  int prePauseMs = 40;
  std::string audioStinger;
  std::string emotionTag;
};

class SoulMatrixEngine {
 public:
  explicit SoulMatrixEngine(std::string lmdb_env_dir = "/tmp/lilith_os/soul_lmdb");
  ~SoulMatrixEngine();
  SoulMatrixEngine(const SoulMatrixEngine&) = delete;
  SoulMatrixEngine& operator=(const SoulMatrixEngine&) = delete;

  void apply_preset(std::string_view preset_id);
  void apply_exponential_decay(float dt_minutes);
  void sync_elapsed_decay();
  void mirror_whisper_cadence(const WhisperProsodyFrame& stt);
  UserMood apply_topic_and_time_drift(const std::string& utterance, int local_hour);

  UserMood user_mood() const noexcept { return last_user_mood_; }
  std::string user_mood_label() const;
  std::string user_mood_cue() const;

  void register_barge_in();
  bool was_barge_in_interrupted() const noexcept { return barge_in_interrupted_; }
  void clear_barge_in() noexcept { barge_in_interrupted_ = false; }

  WitMode wit_mode() const noexcept { return wit_mode_; }
  void set_wit_mode(WitMode mode) noexcept { wit_mode_ = mode; }
  void set_wit_by_name(std::string_view name) noexcept;
  std::string wit_label() const;
  std::string wit_prompt_cue() const;

  std::vector<BlendedEmotion> top_k_blend(bool banter_enabled, bool failure_suppressed, size_t k = 3) const;
  std::string format_inja_blend(bool banter_enabled, bool failure_suppressed) const;
  std::string format_avatar_state_json(bool banter_enabled, bool failure_suppressed) const;
  std::vector<TtsProsodyChunk> humanize_and_chunk(
      const std::string& raw_reply,
      bool banter_enabled,
      bool failure_suppressed) const;

  void save_rapport_lmdb(const std::string& bot_id) const;
  void load_rapport_lmdb(const std::string& bot_id);
  void save_callback_hook_lmdb(const std::string& bot_id, const std::string& hook_text) const;
  std::string load_callback_hook_lmdb(const std::string& bot_id) const;

  const AffectVector& state() const noexcept { return state_; }
  void set_state(const AffectVector& v) noexcept { state_ = v; }

 private:
  std::string lmdb_dir_;
  MDB_env* lmdb_env_ = nullptr;
  mutable std::mutex lmdb_mu_;
  AffectVector baseline_;
  AffectVector state_;
  std::chrono::steady_clock::time_point last_turn_tp_{std::chrono::steady_clock::now()};
  WitMode wit_mode_ = WitMode::DryDeadpan;
  UserMood last_user_mood_ = UserMood::Neutral;
  bool barge_in_interrupted_ = false;
  float half_life_min_ = 25.0f;
  float mirror_gain_ = 0.65f;
};

inline constexpr std::array<EmotionCentroid, 40> kEmotionSpectrum = {{
    // Warm (6)
    {"happy", "Happy", false, {0.82f, 0.58f, 0.55f, 0.52f, 0.65f, 0.55f}, 1.04f, 1.02f, "bright, upbeat cadence"},
    {"euphoric", "Euphoric", false, {0.96f, 0.88f, 0.68f, 0.65f, 0.78f, 0.40f}, 1.08f, 1.07f, "energetic, celebratory"},
    {"affectionate", "Affectionate", false, {0.78f, 0.40f, 0.45f, 0.38f, 0.92f, 0.48f}, 0.98f, 0.95f, "soft, lingering warmth"},
    {"tender", "Tender", false, {0.68f, 0.26f, 0.35f, 0.22f, 0.88f, 0.52f}, 0.96f, 0.92f, "gentle, unhurried breath"},
    {"proud", "Proud", false, {0.74f, 0.55f, 0.80f, 0.30f, 0.58f, 0.76f}, 1.01f, 0.98f, "assured, grounded tone"},
    {"serene", "Serene", false, {0.55f, 0.14f, 0.50f, 0.15f, 0.54f, 0.70f}, 0.97f, 0.91f, "calm, steady pacing"},
    // Playful & Spicy (13 — unlocked when Avatar Chat Tab is active)
    {"playful", "Playful", false, {0.75f, 0.68f, 0.56f, 0.92f, 0.62f, 0.45f}, 1.05f, 1.05f, "light, bouncy inflection"},
    {"flirty", "Flirty", true, {0.76f, 0.66f, 0.62f, 0.80f, 0.94f, 0.35f}, 1.02f, 0.96f, "warm, teasing lilt"},
    {"naughty", "Naughty", true, {0.58f, 0.80f, 0.82f, 0.96f, 0.82f, 0.30f}, 0.99f, 1.03f, "bold, mischievous smirk"},
    {"mischievous", "Mischievous", true, {0.60f, 0.70f, 0.70f, 0.94f, 0.52f, 0.52f}, 1.04f, 1.06f, "quick, conspiratorial"},
    {"bashful", "Bashful", false, {0.44f, 0.52f, 0.12f, 0.42f, 0.82f, 0.40f}, 1.06f, 0.94f, "soft hesitation, shy pause"},
    {"coy", "Coy", true, {0.56f, 0.48f, 0.32f, 0.74f, 0.85f, 0.38f}, 1.04f, 0.95f, "playful understatement"},
    {"sassy", "Sassy", false, {0.42f, 0.72f, 0.85f, 0.84f, 0.44f, 0.58f}, 1.03f, 1.07f, "sharp, confident snap"},
    {"teasing", "Teasing", true, {0.64f, 0.62f, 0.68f, 0.88f, 0.72f, 0.48f}, 1.03f, 1.02f, "knowing amusement"},
    {"amused", "Amused", true, {0.72f, 0.56f, 0.58f, 0.86f, 0.54f, 0.42f}, 1.04f, 1.03f, "warm, genuinely amused grin"},
    {"smug", "Smug", true, {0.50f, 0.58f, 0.88f, 0.78f, 0.40f, 0.62f}, 0.98f, 0.98f, "knowing, slightly cocky smirk"},
    {"sultry", "Sultry", true, {0.64f, 0.62f, 0.72f, 0.76f, 0.95f, 0.28f}, 0.94f, 0.91f, "low, unhurried seductive drawl"},
    {"dirty_minded", "Dirty-Minded", true, {0.62f, 0.78f, 0.76f, 0.95f, 0.90f, 0.25f}, 0.97f, 0.97f, "bold, unfiltered adult innuendo"},
    {"unhinged", "Unhinged", true, {0.36f, 0.94f, 0.84f, 0.96f, 0.42f, 0.24f}, 1.08f, 1.10f, "feral, chaotic off-the-rails energy"},
    // Analytical (6)
    {"focused", "Focused", false, {0.15f, 0.45f, 0.68f, 0.10f, 0.22f, 0.96f}, 0.99f, 1.02f, "crisp, zero-filler clarity"},
    {"curious", "Curious", false, {0.46f, 0.58f, 0.44f, 0.45f, 0.42f, 0.82f}, 1.04f, 1.01f, "inquisitive upward lift"},
    {"intrigued", "Intrigued", false, {0.38f, 0.62f, 0.54f, 0.40f, 0.46f, 0.86f}, 1.02f, 0.99f, "attentive, leaning in"},
    {"determined", "Determined", false, {0.25f, 0.70f, 0.86f, 0.12f, 0.28f, 0.94f}, 0.97f, 1.04f, "firm, decisive cadence"},
    {"wry", "Wry", false, {0.20f, 0.38f, 0.72f, 0.64f, 0.30f, 0.80f}, 0.96f, 0.97f, "dry, deadpan irony"},
    {"stoic", "Stoic", false, {0.04f, 0.22f, 0.76f, 0.06f, 0.15f, 0.92f}, 0.95f, 0.96f, "even, unshakeable calm"},
    // Vulnerable (6)
    {"sad", "Sad", false, {-0.78f, 0.24f, 0.20f, 0.05f, 0.42f, 0.38f}, 0.93f, 0.89f, "quiet, trailing cadence"},
    {"melancholic", "Melancholic", false, {-0.64f, 0.18f, 0.26f, 0.08f, 0.48f, 0.45f}, 0.94f, 0.88f, "reflective, wistful tone"},
    {"lonely", "Lonely", false, {-0.58f, 0.22f, 0.18f, 0.10f, 0.68f, 0.32f}, 0.95f, 0.90f, "soft longing"},
    {"nostalgic", "Nostalgic", false, {0.12f, 0.26f, 0.34f, 0.22f, 0.66f, 0.44f}, 0.97f, 0.92f, "warm, bittersweet recall"},
    {"pensive", "Pensive", false, {-0.14f, 0.24f, 0.40f, 0.12f, 0.38f, 0.74f}, 0.96f, 0.93f, "measured contemplation"},
    {"apologetic", "Apologetic", false, {-0.34f, 0.42f, 0.16f, 0.08f, 0.62f, 0.60f}, 0.98f, 0.95f, "sincere, gentle accountability"},
    // High-Arousal (9)
    {"frustrated", "Frustrated", false, {-0.58f, 0.82f, 0.70f, 0.08f, 0.18f, 0.72f}, 0.98f, 1.08f, "clipped, urgent tempo"},
    {"anxious", "Anxious", false, {-0.52f, 0.84f, 0.18f, 0.06f, 0.36f, 0.56f}, 1.06f, 1.09f, "quickened, tense breathing"},
    {"skeptical", "Skeptical", false, {-0.18f, 0.48f, 0.74f, 0.24f, 0.16f, 0.86f}, 0.96f, 0.97f, "guarded, probing inflection"},
    {"protective", "Protective", false, {0.28f, 0.76f, 0.90f, 0.08f, 0.78f, 0.88f}, 0.95f, 1.02f, "steady, fierce resolve"},
    {"defiant", "Defiant", true, {-0.22f, 0.86f, 0.94f, 0.36f, 0.24f, 0.74f}, 0.97f, 1.06f, "unapologetic intensity"},
    {"startled", "Startled", false, {-0.16f, 0.92f, 0.24f, 0.18f, 0.30f, 0.48f}, 1.09f, 1.10f, "sudden sharp intake"},
    {"gallows", "Gallows / Dark", true, {-0.28f, 0.52f, 0.78f, 0.82f, 0.30f, 0.58f}, 0.94f, 0.96f, "bleak, razor-dark comedic irony"},
    {"annoyed", "Annoyed", true, {-0.48f, 0.74f, 0.76f, 0.34f, 0.20f, 0.66f}, 0.97f, 1.05f, "blunt, exasperated eye-roll"},
    {"fierce", "Fierce", true, {0.10f, 0.90f, 0.95f, 0.42f, 0.48f, 0.82f}, 0.96f, 1.06f, "raw, ride-or-die intensity"},
}};

struct AudioPipelineStatus {
  bool whisperReady = false;
  bool kokoroReady = false;
  bool sileroVadReady = false;
  float lastVadSpeechProb = 0.0f;
};

class WhisperSttEngine {
 public:
  bool init(const std::string& whisper_gguf_path);
  bool is_ready() const noexcept { return ready_; }
  WhisperProsodyFrame transcribe_and_extract_prosody(
      const std::vector<float>& pcm16k_mono,
      std::string& out_transcript);
  void shutdown();
  ~WhisperSttEngine() { shutdown(); }

 private:
  bool ready_ = false;
  void* ctx_ = nullptr;
};

class SileroVadDetector {
 public:
  bool init(const std::string& silero_onnx_path, float threshold = 0.52f);
  bool is_ready() const noexcept { return ready_; }
  bool is_speech_barge_in(const std::vector<float>& pcm16k_frame, float& out_prob);
  void shutdown();
  ~SileroVadDetector() { shutdown(); }

 private:
  bool ready_ = false;
  float threshold_ = 0.52f;
  void* vad_ = nullptr;
};

class KokoroTtsStreamer {
 public:
  bool init(const std::string& kokoro_model_dir);
  bool is_ready() const noexcept { return ready_; }
  std::vector<float> synthesize_clause_with_prosody(
      const TtsProsodyChunk& chunk,
      int speaker_id = 0,
      int* out_sample_rate = nullptr);
  void shutdown();
  ~KokoroTtsStreamer() { shutdown(); }

 private:
  bool ready_ = false;
  void* tts_ = nullptr;
};

AudioPipelineStatus probe_native_audio_pipeline();

}  // namespace lilith::audio
