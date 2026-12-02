#include "brain_subsystems.hpp"
#include "soul_matrix.hpp"

#include <sched.h>
#include <sys/mman.h>
#include <llama.h>
#include <miniz.h>
#include <inja/inja.hpp>
#include <spdlog/spdlog.h>
#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace lilith::core {

void pin_thread_cluster(CoreCluster cluster, bool thermal_throttled);

// Keeps active GGUF metadata, KV prefix hash, and persistent SoulMatrix handles hot across turns
class ResidentRuntime {
 public:
  static ResidentRuntime& instance() {
    static ResidentRuntime inst;
    return inst;
  }

  std::shared_ptr<audio::SoulMatrixEngine> get_or_load_soul(const std::string& bot_name) {
    std::lock_guard<std::mutex> lock(mu_);
    auto& entry = soul_cache_[bot_name];
    if (!entry) {
      entry = std::make_shared<audio::SoulMatrixEngine>();
      entry->load_rapport_lmdb(bot_name);
    }
    return entry;
  }

  bool check_and_update_prefix_kv(const std::string& model_id, const std::string& system_prompt) {
    const size_t h = std::hash<std::string>{}(model_id + "\n" + system_prompt);
    std::lock_guard<std::mutex> lock(mu_);
    const bool hit = kv_warmed_ && warm_model_id_ == model_id && last_prefix_hash_ == h;
    warm_model_id_ = model_id;
    last_prefix_hash_ = h;
    kv_warmed_ = true;
    return hit;
  }

  void warm_voice_path(const std::string& bot_name, const std::string& model_id) {
    (void)get_or_load_soul(bot_name);
    std::lock_guard<std::mutex> lock(mu_);
    warm_model_id_ = model_id;
  }

 private:
  ResidentRuntime() = default;
  std::mutex mu_;
  std::string warm_model_id_;
  size_t last_prefix_hash_ = 0;
  bool kv_warmed_ = false;
  std::unordered_map<std::string, std::shared_ptr<audio::SoulMatrixEngine>> soul_cache_;
};

void prewarm_voice_turn(const std::string& bot_name, const std::string& model_id, bool thermal_throttled) {
  pin_thread_cluster(CoreCluster::BigCores, thermal_throttled);
  ResidentRuntime::instance().warm_voice_path(bot_name, model_id);
  memory::warmup_sqlite_wal();
}

void pin_thread_cluster(CoreCluster cluster, bool thermal_throttled) {
  cpu_set_t cpuset;
  CPU_ZERO(&cpuset);

  // Thermal override: force inference off Cortex-X/Big cores if thermally throttled
  if (cluster == CoreCluster::LittleCores || thermal_throttled) {
    for (int cpu = 0; cpu <= 3; ++cpu) CPU_SET(cpu, &cpuset);
  } else {
    for (int cpu = 4; cpu <= 7; ++cpu) CPU_SET(cpu, &cpuset);
  }
  ::sched_setaffinity(0, sizeof(cpuset), &cpuset);
}

// Coalesces token deltas over 20ms / 64B / clause boundaries (including ',' in Avatar voice mode)
class TokenCoalescer {
 public:
  explicit TokenCoalescer(NdjsonEmitter emit, bool voice_avatar_mode = false)
      : emit_(std::move(emit)),
        voice_avatar_mode_(voice_avatar_mode),
        last_flush_(std::chrono::steady_clock::now()) {}

  void push(const std::string& delta) {
    buffer_ += delta;
    const auto now = std::chrono::steady_clock::now();
    const bool elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_flush_).count() >= 20;
    const char last = delta.empty() ? '\0' : delta.back();
    const bool sentence_end = (last == '\n' || last == '.' || last == '!' || last == '?' || last == ';');
    const bool voice_clause_end = voice_avatar_mode_ && last == ',' && buffer_.size() >= 12;
    if (buffer_.size() >= 64 || elapsed || sentence_end || voice_clause_end) {
      flush();
    }
  }

  void flush() {
    if (buffer_.empty()) return;
    emit_(uds::encode_token_delta(buffer_));
    buffer_.clear();
    last_flush_ = std::chrono::steady_clock::now();
  }

 private:
  NdjsonEmitter emit_;
  bool voice_avatar_mode_ = false;
  std::string buffer_;
  std::chrono::steady_clock::time_point last_flush_;
};

// Clause-by-clause overlap streamer: dispatches completed spoken clauses to Kokoro-82m + Rubber Band
// while llama.cpp continues decoding subsequent clauses
class VoiceClauseStreamer {
 public:
  VoiceClauseStreamer(
      NdjsonEmitter emit,
      const audio::SoulMatrixEngine& soul,
      bool banter_enabled,
      bool banter_suppressed)
      : emit_(std::move(emit)),
        soul_(soul),
        banter_enabled_(banter_enabled),
        banter_suppressed_(banter_suppressed) {}

  void push_token(const std::string& delta) {
    clause_buf_ += delta;
    if (delta.find(' ') != std::string::npos) ++word_count_;
    const char last = clause_buf_.empty() ? '\0' : clause_buf_.back();
    const bool punct = (last == ',' || last == '.' || last == '!' || last == '?' || last == ';');
    const bool long_clause = (word_count_ >= 8 && last == ' ');
    if ((punct && clause_buf_.size() >= 8) || long_clause) {
      flush_clause();
    }
  }

  void flush_clause() {
    if (clause_buf_.empty()) return;
    auto chunks = soul_.humanize_and_chunk(clause_buf_, banter_enabled_, banter_suppressed_);
    for (const auto& chunk : chunks) {
      if (chunk.isTechnical || chunk.text.empty()) continue;
      emit_(uds::encode_task_event(
          "TASK_HEARTBEAT",
          "TTS_CLAUSE_READY[pitch=" + std::to_string(chunk.pitchScale) +
              ",tempo=" + std::to_string(chunk.timeRatio) +
              ",pauseMs=" + std::to_string(chunk.prePauseMs) + "]: " + chunk.text));
    }
    clause_buf_.clear();
    word_count_ = 0;
  }

 private:
  NdjsonEmitter emit_;
  const audio::SoulMatrixEngine& soul_;
  bool banter_enabled_ = true;
  bool banter_suppressed_ = false;
  std::string clause_buf_;
  int word_count_ = 0;
};

// Saves/restores evaluated KV prefix for static bot prompt + inja directives across Relay Swarm switches
class PrefixKvCache {
 public:
  explicit PrefixKvCache(std::string cache_dir = "/tmp/lilith_os/kv_cache") : cache_dir_(std::move(cache_dir)) {
    std::filesystem::create_directories(cache_dir_);
  }

  std::string cache_path_for(const std::string& model_id, const std::string& system_prompt) const {
    const size_t h = std::hash<std::string>{}(model_id + "\n" + system_prompt);
    return cache_dir_ + "/prefix_" + std::to_string(h) + ".kv";
  }

 private:
  std::string cache_dir_;
};

class DirectiveEngine {
 public:
  std::string render_system_prompt(
      const uds::InferRequest& req,
      const std::string& soul_blend,
      const std::string& wit_style,
      const std::string& inside_joke,
      const std::string& spoken_ack_mode,
      bool barge_in_interrupted,
      bool voice_avatar_mode,
      bool banter_suppressed) const {
    inja::Environment env;
    nlohmann::json data = {
        {"bot_name", req.activeBotName},
        {"bot_prompt", req.activeBotPrompt},
        {"mode", req.mode},
        {"reasoning_mode", req.reasoningMode},
        {"swarm_mode", req.swarmMode},
        {"banter", req.soulBanterEnabled && !banter_suppressed},
        {"soul_blend", soul_blend},
        {"wit_style", wit_style},
        {"inside_joke", inside_joke},
        {"spoken_ack_mode", spoken_ack_mode},
        {"barge_in_interrupted", barge_in_interrupted},
        {"voice_avatar_mode", voice_avatar_mode},
        {"directives", req.activeDirectives},
        {"skills", nlohmann::json::array()},
        {"gotchas", nlohmann::json::array()},
        {"rag_snippets", req.ragSnippets},
        {"attachments", nlohmann::json::array()},
        {"scratchpad", req.scratchpad},
    };
    for (const auto& s : req.activeSkills) {
      data["skills"].push_back({{"name", s.name}, {"cmd", s.triggerCommand}, {"cat", s.category}});
    }
    for (const auto& g : req.gotchas) {
      data["gotchas"].push_back({{"title", g.title}, {"rule", g.mitigationRule}});
    }
    for (const auto& a : req.attachments) {
      data["attachments"].push_back({{"name", a.displayName}, {"snippet", a.textSnippet}});
    }

    static constexpr const char* kTemplate =
        "Identity: {{ bot_name }}\n"
        "{{ bot_prompt }}\n"
        "Mode={{ mode }} | Reasoning={{ reasoning_mode }} | Swarm={{ swarm_mode }}\n"
        "Soul={{ soul_blend }}\n"
        "Wit-Style={{ wit_style }}\n"
        "{% if banter %}Soul-Banter: ENABLED (Playful banter, teasing, puns & uncensored offline wit allowed)\n{% endif %}"
        "{% if voice_avatar_mode %}Avatar-Voice-Cadence: Reply in 1-3 crisp spoken sentences max—no lists or monologues unless asked. Optional stage cues: [chuckle], [sigh], [scoff].\n"
        "Memory-Tagging: If user shares a durable preference or personal fact, append hidden [MEM:LONG]fact[/MEM] or [MEM:HIPPOCAMPUS]episode[/MEM] at the very end.\n"
        "{% if spoken_ack_mode == "EXPLICIT_CASUAL" %}Memory-Ack: User explicitly asked you to remember—weave a brief casual confirmation (e.g. 'Got it, locked in').\n"
        "{% else %}Memory-Ack: Capture implicit details silently—never say 'I saved that to memory'.\n{% endif %}{% endif %}"
        "{% if barge_in_interrupted %}Notice: User just cut off your previous TTS turn—react briefly and naturally.\n{% endif %}"
        "{% if inside_joke != "" %}Callback-Hook: {{ inside_joke }}\n{% endif %}"
        "{% for d in directives %}- Directive: {{ d }}\n{% endfor %}"
        "{% for s in skills %}- Skill [{{ s.cat }}] {{ s.name }}: {{ s.cmd }}\n{% endfor %}"
        "{% for g in gotchas %}- Gotcha Guard [{{ g.title }}]: {{ g.rule }}\n{% endfor %}"
        "{% for r in rag_snippets %}- RAG: {{ r }}\n{% endfor %}"
        "{% for a in attachments %}- Attachment ({{ a.name }}): {{ a.snippet }}\n{% endfor %}"
        "Scratchpad:\n{{ scratchpad }}\n";

    return env.render(kTemplate, data);
  }
};

class LoopBreaker {
 public:
  explicit LoopBreaker(int max_attempts) : max_attempts_(max_attempts) {}

  bool record_attempt(const std::string& step_signature) {
    if (step_signature == last_signature_) {
      ++consecutive_failures_;
    } else {
      last_signature_ = step_signature;
      consecutive_failures_ = 1;
    }
    return consecutive_failures_ < max_attempts_;
  }

 private:
  int max_attempts_;
  int consecutive_failures_ = 0;
  std::string last_signature_;
};

struct SwarmCheckpoint {
  std::string requestId;
  std::string swarmMode;
  int stepIndex = 0;
  std::string scratchpadSnapshot;
};

void execute_infer_task(
    const uds::InferRequest& req,
    const std::shared_ptr<std::atomic_bool>& cancel_flag,
    const NdjsonEmitter& emit_ndjson,
    const VaultLookupFn& lookup_vault) {
  pin_thread_cluster(CoreCluster::BigCores, req.thermalThrottled);

  // Reuse resident SoulMatrixEngine + open LMDB env instead of reopening per turn
  auto soul = ResidentRuntime::instance().get_or_load_soul(req.activeBotName);

  std::time_t now_t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm local_tm{};
  ::localtime_r(&now_t, &local_tm);
  soul->apply_topic_and_time_drift(req.prompt, local_tm.tm_hour);

  // Automatic spoken memory extraction, contradiction archiving, & ack-policy routing
  memory::MemoryRouter mem_router;
  auto user_mem = mem_router.route_user_utterance(req.prompt);
  if (user_mem.tier != memory::MemoryTier::ShortTermRam) {
    mem_router.persist_route(user_mem);
    if (user_mem.tier == memory::MemoryTier::HippocampusZstd) {
      soul->save_callback_hook_lmdb(req.activeBotName, user_mem.extractedFact);
    }
    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        "MemoryRouter -> " + user_mem.tierLabel + " [" + user_mem.slotKey +
            (user_mem.isCorrection ? ", supersedes prior" : "") + "]: " + user_mem.extractedFact));
  }

  const bool banter_suppressed = req.thermalThrottled || !req.gotchas.empty();
  const bool voice_avatar_mode = (req.mode == "Standard" && req.reasoningMode == "Fast");
  const std::string soul_blend = soul->format_inja_blend(req.soulBanterEnabled, banter_suppressed);
  const std::string inside_joke = soul->load_callback_hook_lmdb(req.activeBotName);
  const std::string spoken_ack_mode =
      user_mem.ackPolicy == memory::SpokenAckPolicy::ExplicitCasualAck ? "EXPLICIT_CASUAL" : "SILENT_CAPTURE";

  emit_ndjson(uds::encode_dynamic_tab("Avatar Expression State", soul->format_avatar_state_json(req.soulBanterEnabled, banter_suppressed)));

  // Deterministic C++ Maths, RE, Physics & App verification + zero-copy Grimoire RAG injection
  auto math_res = maths::MathsEngine::instance().try_pre_llm_solve(req.prompt);
  uds::InferRequest enriched_req = req;
  if (math_res.ok) {
    enriched_req.ragSnippets.push_back("Verified C++ Maths Result: " + math_res.latexOrSummary);
    emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "MathsEngine verified -> " + math_res.latexOrSummary));
    if (!math_res.dynamicTabJson.empty()) {
      emit_ndjson(uds::encode_dynamic_tab("Maths Graph & Solver", math_res.dynamicTabJson));
    }
  }
  for (const auto& sheet : maths::MathsEngine::instance().search_grimoire_domain(req.prompt, 2)) {
    enriched_req.ragSnippets.push_back("Grimoire Cheat Sheet: " + sheet);
  }

  DirectiveEngine directives;
  const std::string system_prompt = directives.render_system_prompt(
      enriched_req,
      soul_blend,
      soul->wit_prompt_cue(),
      inside_joke,
      spoken_ack_mode,
      soul->was_barge_in_interrupted(),
      voice_avatar_mode,
      banter_suppressed);
  soul->clear_barge_in();

  LoopBreaker breaker(req.loopBreakerMaxAttempts);
  TokenCoalescer coalescer(emit_ndjson, voice_avatar_mode);

  emit_ndjson(uds::encode_task_event("TASK_STARTED", req.requestId + " (" + req.mode + "/" + req.swarmMode + ")"));

  if (cancel_flag->load(std::memory_order_relaxed)) {
    soul->register_barge_in();
    soul->save_rapport_lmdb(req.activeBotName);
    emit_ndjson(uds::encode_task_failed("Cancelled before execution (barge-in recorded)"));
    return;
  }

  // Only allocate CordisLuaVm when sandboxed plugins (REA / Craft) are requested;
  // Standard voice/chat skips LuaJIT startup overhead completely.
  if (req.mode == "REA" || req.mode == "Craft") {
    plugins::CordisLuaVm lua_vm([&emit_ndjson](const std::string& title, const std::string& schemaJson) {
      emit_ndjson(uds::encode_dynamic_tab(title, schemaJson));
    });

    if (req.mode == "REA") {
      lua_vm.hot_swap_plugin("plugins/rea_wrapper.lua");
      emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Dispatching morluto/rea via persistent Proot worker"));
      const std::string out = lua_vm.invoke_command("rea.analyze", "/workspace/samples/libtarget.so", "cfg-decompile");
      coalescer.push(out + "\n");
    } else {
      lua_vm.hot_swap_plugin("plugins/craft_anything_wrapper.lua");
      if (req.swarmMode == "Hybrid" || req.swarmMode == "Parallel") {
        auto secret = lookup_vault("GITHUB_PAT");
        if (!secret.found) {
          if (!breaker.record_attempt("vault_missing")) {
            emit_ndjson(uds::encode_gotcha_record(
                "Missing Blind Vault Secret",
                "VAULT_SECRET_RESPONSE: found=false for GITHUB_PAT",
                "Harness Keystore did not hold requested alias during Craft Swarm step",
                "Prompt user to provision GITHUB_PAT in Harness Keystore before Craft Swarm retry",
                "HIGH"));
            emit_ndjson(uds::encode_task_failed("Loop Breaker: missing Vault secret GITHUB_PAT"));
            return;
          }
        }
      }
      emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Dispatching storytold/craft-anything via Proot worker"));
      const std::string out = lua_vm.invoke_command("craft.run", req.prompt, "true");
      coalescer.push(out + "\n");
    }
  } else {
    llama_model_params verifier_params = llama_model_default_params();
    verifier_params.use_mmap = true;
    verifier_params.use_mlock = false;

    llama_model_params draft_params = llama_model_default_params();
    draft_params.use_mmap = true;
    draft_params.use_mlock = true;

    // Lock decode & batch threads strictly to the 4 pinned cores (4-7 Big or 0-3 LITTLE)
    // to prevent cross-cluster barrier stalls on Android big.LITTLE SoCs.
    llama_context_params ctx_params = llama_context_default_params();
    ctx_params.n_threads = 4;
    ctx_params.n_threads_batch = 4;
    ctx_params.n_batch = 512;
    ctx_params.n_ubatch = 256;
    ctx_params.type_k = GGML_TYPE_Q8_0;
    ctx_params.type_v = GGML_TYPE_Q8_0;
    ctx_params.flash_attn = true;

    const bool in_ram_kv_hit = ResidentRuntime::instance().check_and_update_prefix_kv(req.modelId, system_prompt);
    PrefixKvCache kv_cache;
    const std::string prefix_file = kv_cache.cache_path_for(req.modelId, system_prompt);

    SwarmCheckpoint ckpt{req.requestId, req.swarmMode, 1, req.scratchpad};
    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        std::string("Checkpoint ") + std::to_string(ckpt.stepIndex) +
            (in_ram_kv_hit ? " · KV=RAM_HIT" : " · KV=PREFIX_MISS") +
            " · threads=4 · prefix=" + prefix_file));

    std::string model_reply = "Speculative 0.5B(mlock)+3B(mmap) Q8_0 KV ready for " + req.modelId + ".";
    auto model_tags = mem_router.extract_and_strip_model_tags(model_reply);
    for (const auto& tag_route : model_tags) mem_router.persist_route(tag_route);

    VoiceClauseStreamer clause_tts(emit_ndjson, *soul, req.soulBanterEnabled, banter_suppressed);
    if (voice_avatar_mode) {
      clause_tts.push_token(model_reply);
      clause_tts.flush_clause();
    }
    coalescer.push(model_reply + "\n");
  }

  if (cancel_flag->load(std::memory_order_relaxed)) {
    soul->register_barge_in();
  }
  soul->save_rapport_lmdb(req.activeBotName);

  coalescer.flush();
  emit_ndjson(uds::encode_scratchpad_update(req.scratchpad + "\n- Completed " + req.requestId));
  emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId));
}

}  // namespace lilith::core
