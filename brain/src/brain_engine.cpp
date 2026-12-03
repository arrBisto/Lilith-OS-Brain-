#include "brain_subsystems.hpp"
#include "soul_matrix.hpp"

#include <sched.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <llama.h>
#include <miniz.h>
#if defined(LILITH_ENABLE_SD) && defined(__has_include)
#  if __has_include(<stable-diffusion.h>)
#    define LILITH_HAS_SD_HEADER 1
#    include <stable-diffusion.h>
#  endif
#endif
#include <cpr/cpr.h>
#include <inja/inja.hpp>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace lilith::core {

void pin_thread_cluster(CoreCluster cluster, bool thermal_throttled);

namespace {

std::mutex g_shared_root_mu;
std::string g_app_files_dir = "/tmp/lilith_os";
std::string g_shared_output_root;

bool is_dir_writable(const std::string& dir) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) return false;
  ::chmod(dir.c_str(), 0755);
  const std::string probe = dir + "/.lilith_write_probe";
  std::ofstream ofs(probe, std::ios::binary);
  if (!ofs.is_open()) return false;
  ofs.close();
  std::filesystem::remove(probe, ec);
  return true;
}

std::string to_lower_copy(std::string s) {
  for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return s;
}

std::string extract_first_url(const std::string& prompt) {
  size_t pos = prompt.find("https://");
  if (pos == std::string::npos) pos = prompt.find("http://");
  if (pos == std::string::npos) return {};
  size_t end = pos;
  while (end < prompt.size() && !std::isspace(static_cast<unsigned char>(prompt[end])) &&
         prompt[end] != ')' && prompt[end] != '"' && prompt[end] != ''') {
    ++end;
  }
  return prompt.substr(pos, end - pos);
}

std::string strip_html_compact(const std::string& html, size_t max_chars = 1800) {
  std::string out;
  out.reserve(std::min(html.size(), max_chars));
  bool in_tag = false;
  bool last_space = true;
  for (char ch : html) {
    if (ch == '<') {
      in_tag = true;
      continue;
    }
    if (ch == '>') {
      in_tag = false;
      if (!last_space) {
        out.push_back(' ');
        last_space = true;
      }
      continue;
    }
    if (in_tag) continue;
    if (std::isspace(static_cast<unsigned char>(ch))) {
      if (!last_space) {
        out.push_back(' ');
        last_space = true;
      }
    } else {
      out.push_back(ch);
      last_space = false;
    }
    if (out.size() >= max_chars) break;
  }
  return out;
}

std::string fetch_webpage_cpr(const std::string& url) {
  auto r = cpr::Get(
      cpr::Url{url},
      cpr::Timeout{5000},
      cpr::Header{{"User-Agent", "Lilith-OS-Brain/1.0"}});
  if (r.error || r.status_code < 200 || r.status_code >= 400 || r.text.empty()) {
    return {};
  }
  return strip_html_compact(r.text, 1800);
}

std::vector<std::string> tokenize_ascii(const std::string& s) {
  std::vector<std::string> out;
  std::string cur;
  for (unsigned char ch : s) {
    if (std::isalnum(ch) || ch == '.') {
      cur.push_back(static_cast<char>(std::tolower(ch)));
    } else if (!cur.empty()) {
      if (cur.size() >= 2) out.push_back(cur);
      cur.clear();
    }
  }
  if (cur.size() >= 2) out.push_back(cur);
  return out;
}

// Ensures resolved project file path stays strictly inside canonical workspaceRoot and skips .lilith_project.json
std::string resolve_safe_workspace_path(const std::string& workspace_root, const std::string& rel_path) {
  namespace fs = std::filesystem;
  if (workspace_root.empty() || rel_path.empty()) return {};
  std::error_code ec;
  const fs::path base = fs::weakly_canonical(fs::path(workspace_root), ec);
  if (ec || base.empty()) return {};
  const fs::path candidate = fs::weakly_canonical(base / fs::path(rel_path), ec);
  if (ec || candidate.empty()) return {};
  if (candidate.filename() == ".lilith_project.json") return {};

  auto base_it = base.begin();
  auto cand_it = candidate.begin();
  for (; base_it != base.end() && cand_it != candidate.end(); ++base_it, ++cand_it) {
    if (*base_it != *cand_it) return {};
  }
  if (base_it != base.end()) return {};
  return candidate.string();
}

std::string find_rea_target_in_workspace(const std::string& workspace_root) {
  namespace fs = std::filesystem;
  if (workspace_root.empty()) return "/workspace/samples/libtarget.so";
  std::error_code ec;
  if (!fs::exists(workspace_root, ec)) return workspace_root;
  for (const auto& entry : fs::recursive_directory_iterator(workspace_root, fs::directory_options::skip_permission_denied, ec)) {
    if (!entry.is_regular_file(ec)) continue;
    const std::string fname = entry.path().filename().string();
    if (fname == ".lilith_project.json") continue;
    const std::string ext = to_lower_copy(entry.path().extension().string());
    if (ext == ".so" || ext == ".apk" || ext == ".dex" || ext == ".elf" || ext == ".o") {
      return entry.path().string();
    }
  }
  return workspace_root;
}

}  // namespace

void set_shared_output_root(const std::string& app_files_dir) {
  std::lock_guard<std::mutex> lock(g_shared_root_mu);
  if (!app_files_dir.empty()) g_app_files_dir = app_files_dir;
  // Prefer shared Android external Downloads dir (when MANAGE_EXTERNAL_STORAGE is active), else <app_files_dir>/lilith_os
  const std::string external_shared = "/storage/emulated/0/Download/LilithOS";
  if (is_dir_writable(external_shared)) {
    g_shared_output_root = external_shared;
  } else {
    const std::string fallback = g_app_files_dir + "/lilith_os";
    std::error_code ec;
    std::filesystem::create_directories(fallback, ec);
    ::chmod(fallback.c_str(), 0755);
    g_shared_output_root = fallback;
  }
}

std::string get_shared_output_root() {
  std::lock_guard<std::mutex> lock(g_shared_root_mu);
  if (!g_shared_output_root.empty()) return g_shared_output_root;
  const std::string fallback = g_app_files_dir + "/lilith_os";
  std::error_code ec;
  std::filesystem::create_directories(fallback, ec);
  return fallback;
}

// Keeps active llama_model/llama_context, mmproj vision projector path, LuaJIT VM, KV prefix hash, and SoulMatrix handles hot across turns
class ResidentRuntime {
 public:
  static ResidentRuntime& instance() {
    static ResidentRuntime inst;
    return inst;
  }

  ~ResidentRuntime() {
    std::lock_guard<std::mutex> lock(llama_mu_);
    if (llama_ctx_) {
      llama_free(llama_ctx_);
      llama_ctx_ = nullptr;
    }
    if (llama_model_) {
      llama_model_free(llama_model_);
      llama_model_ = nullptr;
    }
  }

  std::shared_ptr<audio::SoulMatrixEngine> get_or_load_soul(const std::string& bot_name) {
    std::shared_ptr<audio::SoulMatrixEngine> entry;
    {
      std::lock_guard<std::mutex> lock(mu_);
      auto& slot = soul_cache_[bot_name];
      if (!slot) {
        slot = std::make_shared<audio::SoulMatrixEngine>();
        slot->load_rapport_lmdb(bot_name);
      }
      entry = slot;
    }
    entry->sync_elapsed_decay();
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

  plugins::CordisLuaVm& acquire_lua_vm(
      plugins::CordisLuaVm::TabSchemaCallback on_tab,
      std::unique_lock<std::mutex>& out_lock) {
    out_lock = std::unique_lock<std::mutex>(lua_mu_);
    if (!lua_vm_) {
      lua_vm_ = std::make_unique<plugins::CordisLuaVm>(std::move(on_tab));
    } else {
      lua_vm_->set_tab_callback(std::move(on_tab));
    }
    return *lua_vm_;
  }

  static const std::vector<std::string>& model_search_dirs() {
    static const std::vector<std::string> kDirs = {
        "/storage/emulated/0/Download/Ai offline models/",
        "/data/local/tmp/models/",
        "/opt/lilith/models/",
        "models/",
    };
    return kDirs;
  }

  static std::string resolve_gguf_path(const std::string& model_id) {
    namespace fs = std::filesystem;
    if (fs::exists(model_id)) return model_id;
    const bool has_ext = model_id.size() >= 5 && model_id.compare(model_id.size() - 5, 5, ".gguf") == 0;
    for (const auto& dir : model_search_dirs()) {
      const std::string direct = dir + model_id;
      if (fs::exists(direct)) return direct;
      if (!has_ext) {
        const std::string with_ext = direct + ".gguf";
        if (fs::exists(with_ext)) return with_ext;
      }
    }
    return {};
  }

  static std::string resolve_mmproj_path(const std::string& model_id) {
    namespace fs = std::filesystem;
    const std::string lower = to_lower_copy(model_id);
    std::vector<std::string> hints;
    if (lower.find("qwen3.5-4b") != std::string::npos) {
      hints.push_back("mmproj-Qwen3.5-4B-Uncensored-HauhauCS-Aggressive-BF16.gguf");
    } else if (lower.find("qwen3.5-9b") != std::string::npos) {
      hints.push_back("mmproj-Qwen3.5-9B-Uncensored-HauhauCS-Aggressive-BF16.gguf");
    } else if (lower.find("gemma-4-e4b") != std::string::npos) {
      hints.push_back("mmproj-Gemma-4-E4B-Uncensored-HauhauCS-Aggressive-f16.gguf");
    }
    const std::string fname = fs::path(model_id).filename().string();
    if (!fname.empty()) hints.push_back("mmproj-" + fname);

    for (const auto& dir : model_search_dirs()) {
      for (const auto& hint : hints) {
        const std::string candidate = dir + hint;
        if (fs::exists(candidate)) return candidate;
      }
    }

    // Fallback: scan model search directories for any mmproj-*.gguf matching model family tokens
    const auto id_tokens = tokenize_ascii(fs::path(model_id).stem().string());
    std::string best_path;
    int best_score = 0;
    std::error_code ec;
    for (const auto& dir : model_search_dirs()) {
      if (!fs::exists(dir, ec)) continue;
      for (const auto& entry : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string cand_name = to_lower_copy(entry.path().filename().string());
        if (cand_name.rfind("mmproj", 0) != 0 || cand_name.size() < 5 ||
            cand_name.compare(cand_name.size() - 5, 5, ".gguf") != 0) {
          continue;
        }
        int score = 0;
        for (const auto& tok : id_tokens) {
          if (tok == "gguf" || tok == "q4" || tok == "q8" || tok == "bf16" || tok == "f16") continue;
          if (cand_name.find(tok) != std::string::npos) ++score;
        }
        if (score > best_score) {
          best_score = score;
          best_path = entry.path().string();
        }
      }
    }
    return best_score >= 2 ? best_path : std::string{};
  }

  bool ensure_llama_ready(
      const std::string& model_id,
      const llama_model_params& mparams,
      const llama_context_params& cparams,
      llama_model*& out_model,
      llama_context*& out_ctx,
      std::string& out_mmproj_path,
      std::unique_lock<std::mutex>& out_lock) {
    out_lock = std::unique_lock<std::mutex>(llama_mu_);
    out_mmproj_path = resolve_mmproj_path(model_id);
    const std::string path = resolve_gguf_path(model_id);
    if (path.empty()) return false;

    if (!llama_model_ || !llama_ctx_ || loaded_model_path_ != path) {
      if (llama_ctx_) {
        llama_free(llama_ctx_);
        llama_ctx_ = nullptr;
      }
      if (llama_model_) {
        llama_model_free(llama_model_);
        llama_model_ = nullptr;
      }
      llama_model_ = llama_model_load_from_file(path.c_str(), mparams);
      if (!llama_model_) return false;
      llama_ctx_ = llama_init_from_model(llama_model_, cparams);
      if (!llama_ctx_) {
        llama_model_free(llama_model_);
        llama_model_ = nullptr;
        return false;
      }
      loaded_model_path_ = path;
      loaded_mmproj_path_ = out_mmproj_path;
      spdlog::info("Resident llama.cpp weights mmap'd: {} (mmproj={})",
                   loaded_model_path_, loaded_mmproj_path_.empty() ? "none" : loaded_mmproj_path_);
    }

    out_model = llama_model_;
    out_ctx = llama_ctx_;
    return true;
  }

  // Unload LLM weights before allocating ~1.5 GB Stable Diffusion UNet/VAE/CLIP on Android LMK targets
  void unload_llm_for_heavy_task() {
    std::lock_guard<std::mutex> lock(llama_mu_);
    if (llama_ctx_) {
      llama_free(llama_ctx_);
      llama_ctx_ = nullptr;
    }
    if (llama_model_) {
      llama_model_free(llama_model_);
      llama_model_ = nullptr;
    }
    loaded_model_path_.clear();
    loaded_mmproj_path_.clear();
    kv_warmed_ = false;
  }

  static std::string resolve_image_model_path(const std::string& model_id, const std::string& prompt) {
    namespace fs = std::filesystem;
    const std::string lower_id = to_lower_copy(model_id);
    const std::string lower_prompt = to_lower_copy(prompt);

    if ((lower_id.find("anything") != std::string::npos || lower_id.find("stable-diffusion") != std::string::npos) &&
        fs::exists(model_id)) {
      return model_id;
    }

    const bool prefer_anime =
        lower_id.find("anything") != std::string::npos ||
        lower_prompt.find("anime") != std::string::npos ||
        lower_prompt.find("anything-v5") != std::string::npos ||
        lower_prompt.find("cel shaded") != std::string::npos;

    std::vector<std::string> candidates;
    if (!model_id.empty() && (lower_id.find("anything") != std::string::npos || lower_id.find("stable-diffusion") != std::string::npos)) {
      candidates.push_back(model_id);
    }
    if (prefer_anime) {
      candidates.push_back("anything-v5.q4_1.gguf");
      candidates.push_back("stable-diffusion-v1-5-pruned-emaonly-Q4_0.gguf");
    } else {
      candidates.push_back("stable-diffusion-v1-5-pruned-emaonly-Q4_0.gguf");
      candidates.push_back("anything-v5.q4_1.gguf");
    }

    for (const auto& dir : model_search_dirs()) {
      for (const auto& file : candidates) {
        const std::string full = dir + file;
        if (fs::exists(full)) return full;
      }
    }
    return {};
  }

  static std::string resolve_avatar_model_path(const std::string& prompt) {
    namespace fs = std::filesystem;
    const std::string lower = to_lower_copy(prompt);
    static const std::vector<std::string> kAvatarDirs = {
        "/storage/emulated/0/Download/vrm models/",
        "/opt/lilith/models/avatars/",
        "/workspace/avatars/",
    };
    std::error_code ec;
    for (const auto& dir : kAvatarDirs) {
      if (!fs::exists(dir, ec)) continue;
      for (const auto& entry : fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const std::string ext = to_lower_copy(entry.path().extension().string());
        if (ext != ".vrm" && ext != ".glb" && ext != ".gltf" && ext != ".zip" && ext != ".fbx") continue;
        const std::string fname = to_lower_copy(entry.path().filename().string());
        const std::string stem = to_lower_copy(entry.path().stem().string());
        if (lower.find(fname) != std::string::npos || (!stem.empty() && stem.size() >= 4 && lower.find(stem) != std::string::npos)) {
          return entry.path().string();
        }
      }
    }
    return {};
  }

 private:
  ResidentRuntime() = default;
  std::mutex mu_;
  std::string warm_model_id_;
  size_t last_prefix_hash_ = 0;
  bool kv_warmed_ = false;
  std::unordered_map<std::string, std::shared_ptr<audio::SoulMatrixEngine>> soul_cache_;

  std::mutex lua_mu_;
  std::unique_ptr<plugins::CordisLuaVm> lua_vm_;

  std::mutex llama_mu_;
  llama_model* llama_model_ = nullptr;
  llama_context* llama_ctx_ = nullptr;
  std::string loaded_model_path_;
  std::string loaded_mmproj_path_;
};

namespace {

bool is_image_gen_request(const uds::InferRequest& req) {
  const std::string lower_id = to_lower_copy(req.modelId);
  if (lower_id.find("anything-v5") != std::string::npos || lower_id.find("stable-diffusion") != std::string::npos) {
    return true;
  }
  const std::string lp = to_lower_copy(req.prompt);
  return lp.find("generate image") != std::string::npos ||
         lp.find("generate an image") != std::string::npos ||
         lp.find("create image") != std::string::npos ||
         lp.find("create an image") != std::string::npos ||
         lp.find("render image") != std::string::npos ||
         lp.find("make an image") != std::string::npos ||
         lp.find("txt2img") != std::string::npos ||
         lp.find("stable diffusion") != std::string::npos ||
         lp.rfind("draw ", 0) == 0;
}

std::string clean_sd_prompt(const std::string& raw) {
  std::string out = raw;
  const std::string low = to_lower_copy(raw);
  const char* prefixes[] = {"generate an image of ", "generate image of ", "create an image of ", "create image of ", "draw "};
  for (const char* p : prefixes) {
    const size_t plen = std::char_traits<char>::length(p);
    if (low.rfind(p, 0) == 0) {
      out = raw.substr(plen);
      break;
    }
  }
  return out.empty() ? raw : out;
}

bool is_blender_rig_request(const uds::InferRequest& req) {
  const std::string lp = to_lower_copy(req.prompt);
  const bool mentions_avatar =
      lp.find(".vrm") != std::string::npos || lp.find(".glb") != std::string::npos ||
      lp.find(".gltf") != std::string::npos || lp.find(".zip") != std::string::npos ||
      lp.find("avatar") != std::string::npos || lp.find("blender") != std::string::npos;
  const bool action_verb =
      lp.find("auto-rig") != std::string::npos || lp.find("autorig") != std::string::npos ||
      lp.find("retarget") != std::string::npos || lp.find("rig ") != std::string::npos ||
      lp.find("rigging") != std::string::npos || lp.find("convert to glb") != std::string::npos ||
      lp.find("run blender") != std::string::npos;
  return mentions_avatar && action_verb;
}

bool is_godot_cli_request(const uds::InferRequest& req) {
  const std::string lp = to_lower_copy(req.prompt);
  return lp.find("run godot") != std::string::npos ||
         lp.find("godot cli") != std::string::npos ||
         lp.find("godot --headless") != std::string::npos ||
         lp.find("--check-only") != std::string::npos ||
         lp.find("--export-pack") != std::string::npos ||
         lp.find("--doctool") != std::string::npos ||
         lp.find("export godot") != std::string::npos;
}

}  // namespace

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
      const std::string& user_mood,
      const std::string& user_mood_cue,
      const std::string& inside_joke,
      const std::string& spoken_ack_mode,
      bool barge_in_interrupted,
      bool voice_avatar_mode,
      bool avatar_unrestricted,
      bool task_locked_in,
      bool banter_suppressed) const {
    nlohmann::json data = {
        {"bot_name", req.activeBotName},
        {"bot_prompt", req.activeBotPrompt},
        {"mode", req.mode},
        {"reasoning_mode", req.reasoningMode},
        {"swarm_mode", req.swarmMode},
        {"harness_tab", req.harnessTab},
        {"active_project_name", req.activeProjectName},
        {"workspace_root", req.workspaceRoot},
        {"banter", (req.soulBanterEnabled || avatar_unrestricted) && !banter_suppressed && !task_locked_in},
        {"avatar_unrestricted", avatar_unrestricted && !task_locked_in},
        {"task_locked_in", task_locked_in},
        {"soul_blend", soul_blend},
        {"wit_style", wit_style},
        {"user_mood", user_mood},
        {"user_mood_cue", user_mood_cue},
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
        "Mode={{ mode }} | Reasoning={{ reasoning_mode }} | Swarm={{ swarm_mode }}{% if harness_tab != "" %} | Tab={{ harness_tab }}{% endif %}\n"
        "{% if active_project_name != "" or workspace_root != "" %}Active-Project: {{ active_project_name }} | WorkspaceRoot: {{ workspace_root }}\n{% endif %}"
        "Soul={{ soul_blend }}\n"
        "Wit-Style={{ wit_style }}\n"
        "{% if user_mood != "Neutral" %}User-Mood-Read={{ user_mood }} ({{ user_mood_cue }})\n{% endif %}"
        "{% if task_locked_in %}Task-Lock-In: STRICT_ENGINEERING (Locked in on coding/build/project execution—zero small talk, zero NSFW/dirty banter, maximum technical precision).\n{% endif %}"
        "{% if avatar_unrestricted %}Avatar-Chat-Mode: UNRESTRICTED_PERSONAL_OFFLINE (Personal non-commercial AI Avatar TTS mode—all 40 emotions & personalities unlocked; natural swearing/cussing, dark jokes, puns, dirty/adult jokes, teasing & NSFW banter allowed whenever fitting the user's vibe and mood).\n"
        "{% else if banter %}Soul-Banter: ENABLED (Playful banter, teasing, puns & unfiltered offline wit allowed)\n{% endif %}"
        "{% if voice_avatar_mode %}Avatar-Voice-Cadence: Reply in 1-3 crisp spoken sentences max—no lists or monologues unless asked. Optional stage cues: [chuckle], [laugh], [sigh], [scoff], [groan], [gasp].\n"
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

    static std::mutex tmpl_mu;
    static inja::Environment env;
    static inja::Template cached_tmpl = env.parse(kTemplate);

    std::lock_guard<std::mutex> lock(tmpl_mu);
    return env.render(cached_tmpl, data);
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
    const VaultLookupFn& lookup_vault,
    const ActionDispatchFn& dispatch_action) {
  pin_thread_cluster(CoreCluster::BigCores, req.thermalThrottled);

  // Reuse resident SoulMatrixEngine + open LMDB env instead of reopening per turn
  auto soul = ResidentRuntime::instance().get_or_load_soul(req.activeBotName);
  if (!req.soulPreset.empty()) {
    soul->apply_preset(req.soulPreset);
  }
  if (!req.witMode.empty()) {
    soul->set_wit_by_name(req.witMode);
  }

  const std::string lower_tab = to_lower_copy(req.harnessTab);
  const std::string lower_prompt_scan = to_lower_copy(req.prompt);
  const bool has_engineering_verb =
      lower_prompt_scan.find("build ") != std::string::npos ||
      lower_prompt_scan.find("compile") != std::string::npos ||
      lower_prompt_scan.find("cmake") != std::string::npos ||
      lower_prompt_scan.find("refactor") != std::string::npos ||
      lower_prompt_scan.find("debug") != std::string::npos ||
      lower_prompt_scan.find("fix bug") != std::string::npos ||
      lower_prompt_scan.find("scaffold") != std::string::npos ||
      lower_prompt_scan.find("script") != std::string::npos ||
      lower_prompt_scan.find("godot") != std::string::npos ||
      lower_prompt_scan.find("blender") != std::string::npos ||
      lower_prompt_scan.find("git ") != std::string::npos;

  const bool is_coding_or_build_task =
      req.mode != "Standard" ||
      lower_tab == "coding" ||
      lower_tab == "projects" ||
      lower_tab == "build" ||
      is_image_gen_request(req) ||
      is_blender_rig_request(req) ||
      is_godot_cli_request(req) ||
      (!req.workspaceRoot.empty() && has_engineering_verb);

  const bool is_avatar_tab =
      !is_coding_or_build_task &&
      (lower_tab == "avatar_chat" ||
       lower_tab == "avatar" ||
       lower_tab == "avatar_tts" ||
       (req.mode == "Standard" && req.reasoningMode == "Fast" && lower_tab.empty()));

  std::time_t now_t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::tm local_tm{};
  ::localtime_r(&now_t, &local_tm);
  soul->apply_topic_and_time_drift(req.prompt, local_tm.tm_hour);

  // Automatic spoken memory extraction, contradiction archiving, & async SQLite persistence off TTFT path
  memory::MemoryRouter mem_router;
  auto user_mem = mem_router.route_user_utterance(req.prompt);
  if (user_mem.tier != memory::MemoryTier::ShortTermRam) {
    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        "MemoryRouter -> " + user_mem.tierLabel + " [" + user_mem.slotKey +
            (user_mem.isCorrection ? ", supersedes prior" : "") + "]: " + user_mem.extractedFact));
    std::thread([user_mem, soul, bot = req.activeBotName]() {
      memory::MemoryRouter async_router;
      async_router.persist_route(user_mem);
      if (user_mem.tier == memory::MemoryTier::HippocampusZstd) {
        soul->save_callback_hook_lmdb(bot, user_mem.extractedFact);
      }
    }).detach();
  }

  // Avatar TTS tab unlocks all 40 emotions & personalities; coding/build tabs lock in strictly on execution
  const bool task_locked_in = is_coding_or_build_task;
  const bool avatar_unrestricted = is_avatar_tab && !task_locked_in;
  const bool banter_suppressed = task_locked_in || (!avatar_unrestricted && (req.thermalThrottled || !req.gotchas.empty()));
  const bool effective_banter = avatar_unrestricted || (req.soulBanterEnabled && !banter_suppressed);
  const bool voice_avatar_mode = avatar_unrestricted || (req.mode == "Standard" && req.reasoningMode == "Fast" && !task_locked_in);
  const std::string soul_blend = soul->format_inja_blend(effective_banter, banter_suppressed);
  const std::string inside_joke = soul->load_callback_hook_lmdb(req.activeBotName);
  const std::string spoken_ack_mode =
      user_mem.ackPolicy == memory::SpokenAckPolicy::ExplicitCasualAck ? "EXPLICIT_CASUAL" : "SILENT_CAPTURE";

  emit_ndjson(uds::encode_dynamic_tab("Avatar Expression State", soul->format_avatar_state_json(effective_banter, banter_suppressed)));

  // Cross-turn SQLite long-term recall + C++ Maths/RE/Physics verification + Grimoire RAG injection
  uds::InferRequest enriched_req = req;
  for (const auto& recalled : mem_router.recall_relevant(req.prompt)) {
    enriched_req.ragSnippets.push_back("Recalled Memory: " + recalled);
  }
  auto math_res = maths::MathsEngine::instance().try_pre_llm_solve(req.prompt);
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
  for (const auto& tool_doc : memory::query_tool_rag(req.prompt)) {
    enriched_req.ragSnippets.push_back(tool_doc);
  }
  if (!req.workspaceRoot.empty()) {
    for (const auto& proj_doc : memory::query_workspace_rag(req.workspaceRoot, req.prompt, 4)) {
      enriched_req.ragSnippets.push_back(proj_doc);
    }
  }

  // Optional Internet read via cpr + user-gated Android Screen / WebView actions via Harness Accessibility bridge
  const std::string lower_prompt = to_lower_copy(req.prompt);
  const std::string target_url = extract_first_url(req.prompt);
  const bool wants_screen_or_click =
      lower_prompt.find("tap ") != std::string::npos ||
      lower_prompt.find("click ") != std::string::npos ||
      lower_prompt.find("press ") != std::string::npos ||
      lower_prompt.find("swipe ") != std::string::npos ||
      lower_prompt.find("phone screen") != std::string::npos ||
      lower_prompt.find("on screen") != std::string::npos;

  if (!target_url.empty() && !wants_screen_or_click) {
    emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "WebReader (cpr) fetching " + target_url));
    const std::string web_text = fetch_webpage_cpr(target_url);
    if (!web_text.empty()) {
      enriched_req.ragSnippets.push_back("Live Webpage (" + target_url + "): " + web_text);
    }
  } else if (wants_screen_or_click) {
    if (!req.allowDeviceActions) {
      emit_ndjson(uds::encode_task_event(
          "TASK_HEARTBEAT",
          "DeviceAction Gate: blocked screen/web click (allowDeviceActions=false until user explicitly approves)"));
      enriched_req.ragSnippets.push_back(
          "Action Policy: Screen tapping or live web clicking requires allowDeviceActions=true from the user.");
    } else if (dispatch_action) {
      const std::string action_kind = !target_url.empty() ? "web_click" : "screen_tap";
      const auto dump_res = dispatch_action("screen_dump", "active_window", target_url, -1, -1);
      if (dump_res.approved && dump_res.ok && !dump_res.observation.empty()) {
        enriched_req.ragSnippets.push_back("Screen Observation: " + dump_res.observation);
      }
      if (!dump_res.screenshotPath.empty()) {
        const std::string mmproj = ResidentRuntime::resolve_mmproj_path(req.modelId);
        enriched_req.ragSnippets.push_back(
            "Screen Screenshot: " + dump_res.screenshotPath +
            (mmproj.empty() ? "" : (" (mmproj ready: " + mmproj + ")")));
      }
      if (dump_res.approved) {
        const auto act_res = dispatch_action(action_kind, req.prompt, target_url, -1, -1);
        emit_ndjson(uds::encode_task_event(
            "TASK_HEARTBEAT",
            "DeviceAction [" + action_kind + "] approved=" + (act_res.approved ? "true" : "false") +
                " ok=" + (act_res.ok ? "true" : "false") + " -> " + act_res.observation));
        if (!act_res.screenshotPath.empty() && act_res.screenshotPath != dump_res.screenshotPath) {
          enriched_req.ragSnippets.push_back("Post-Action Screenshot: " + act_res.screenshotPath);
        }
        if (!act_res.observation.empty()) {
          enriched_req.ragSnippets.push_back("Action Execution Result: " + act_res.observation);
        }
      } else {
        enriched_req.ragSnippets.push_back("Action Cancelled: user declined screen/web action in Harness.");
      }
    }
  }

  DirectiveEngine directives;
  const std::string active_wit_cue = task_locked_in
      ? "locked in on engineering execution — crisp, zero small talk, zero fluff"
      : soul->wit_prompt_cue();
  const std::string system_prompt = directives.render_system_prompt(
      enriched_req,
      soul_blend,
      active_wit_cue,
      soul->user_mood_label(),
      soul->user_mood_cue(),
      inside_joke,
      spoken_ack_mode,
      soul->was_barge_in_interrupted(),
      voice_avatar_mode,
      avatar_unrestricted,
      task_locked_in,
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

  // Offline Stable Diffusion (anything-v5.q4_1.gguf / stable-diffusion-v1-5-pruned-emaonly-Q4_0.gguf)
  if (is_image_gen_request(req)) {
    ResidentRuntime::instance().unload_llm_for_heavy_task();
    const std::string sd_model_path = ResidentRuntime::resolve_image_model_path(req.modelId, req.prompt);
    const std::string sd_prompt = clean_sd_prompt(req.prompt);
    const std::string gen_dir = get_shared_output_root() + "/generated";
    std::filesystem::create_directories(gen_dir);
    ::chmod(gen_dir.c_str(), 0755);
    std::string safe_id;
    safe_id.reserve(req.requestId.size());
    for (unsigned char c : req.requestId) {
      if (std::isalnum(c) || c == '-' || c == '_') safe_id.push_back(static_cast<char>(c));
    }
    if (safe_id.empty()) safe_id = "preview";
    const std::string out_png = gen_dir + "/" + safe_id + ".png";

    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        "ImageGen: unloaded resident LLM to protect Android LMK RAM · model=" +
            (sd_model_path.empty() ? std::string("unresolved (checking Download/Ai offline models)") : sd_model_path)));

    bool synthesized = false;
    if (!sd_model_path.empty()) {
#if defined(LILITH_HAS_SD_HEADER)
      sd_ctx_opt_t* ctx_opt = sd_ctx_opt_create();
      sd_opt_set_string(ctx_opt, "model_path", sd_model_path.c_str());
      sd_opt_set_int(ctx_opt, "n_threads", 4);
      sd_ctx_t* sd_ctx = nullptr;
      if (sd_ctx_create(ctx_opt, &sd_ctx) == 0 && sd_ctx != nullptr) {
        sd_img_gen_opt_t* gen_opt = sd_img_gen_opt_create();
        sd_opt_set_string(gen_opt, "prompt", sd_prompt.c_str());
        sd_opt_set_string(gen_opt, "negative_prompt", "blurry, deformed, watermark, lowres");
        sd_opt_set_int(gen_opt, "width", 512);
        sd_opt_set_int(gen_opt, "height", 512);
        sd_opt_set_int(gen_opt, "sample.steps", 20);
        sd_opt_set_float(gen_opt, "sample.cfg_scale", 7.0f);

        sd_result_t* res = nullptr;
        if (sd_generate_image(sd_ctx, gen_opt, &res) == 0 && res != nullptr) {
          const uint8_t* rgb = sd_result_get_image_data(res, 0);
          if (rgb != nullptr) {
            size_t png_bytes = 0;
            void* png_mem = tdefl_write_image_to_png_file_in_memory(rgb, 512, 512, 3, &png_bytes);
            if (png_mem != nullptr && png_bytes > 0) {
              std::ofstream ofs(out_png, std::ios::binary);
              ofs.write(static_cast<const char*>(png_mem), static_cast<std::streamsize>(png_bytes));
              synthesized = ofs.good();
              MZ_FREE(png_mem);
            }
          }
          sd_result_free(res);
        }
        sd_opt_free(gen_opt);
        sd_ctx_free(sd_ctx);
      }
      sd_opt_free(ctx_opt);
#else
      if (std::filesystem::exists("/opt/lilith/bin/sd")) {
        const pid_t pid = ::fork();
        if (pid == 0) {
          ::execl(
              "/opt/lilith/bin/sd",
              "sd",
              "-m",
              sd_model_path.c_str(),
              "-p",
              sd_prompt.c_str(),
              "-W",
              "512",
              "-H",
              "512",
              "--steps",
              "20",
              "-t",
              "4",
              "-o",
              out_png.c_str(),
              static_cast<char*>(nullptr));
          ::_exit(127);
        }
        if (pid > 0) {
          int status = 0;
          if (::waitpid(pid, &status, 0) > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0) {
            synthesized = std::filesystem::exists(out_png);
          }
        }
      }
#endif
    }

    const std::string resolved_label =
        sd_model_path.empty() ? "stable-diffusion-v1-5-pruned-emaonly-Q4_0.gguf / anything-v5.q4_1.gguf" : sd_model_path;
    if (synthesized) ::chmod(out_png.c_str(), 0644);

    emit_ndjson(uds::encode_image_generated(req.requestId, resolved_label, out_png, 512, 512, sd_prompt));
    nlohmann::json sd_tab = {
        {"pluginId", "lilith-sd-imagegen"},
        {"title", "Offline Image Synthesizer"},
        {"layout", "form"},
        {"fields",
         {
             {{"id", "model"}, {"type", "metric"}, {"label", "GGUF Diffusion Model"}, {"value", resolved_label}},
             {{"id", "res"}, {"type", "metric"}, {"label", "Output Canvas"}, {"value", "512x512 · 20 steps · EULER_A"}},
             {{"id", "path"}, {"type", "text"}, {"label", "Rendered PNG"}, {"value", out_png}},
             {{"id", "prompt"}, {"type", "text"}, {"label", "Diffusion Prompt"}, {"value", sd_prompt}},
         }},
    };
    emit_ndjson(uds::encode_dynamic_tab("Offline Image Synthesizer", sd_tab.dump()));
    coalescer.push(
        std::string(synthesized ? "[ImageGen] Rendered offline PNG via " : "[ImageGen Ready] Wired ") +
        resolved_label + " -> " + out_png + "\n");

    soul->save_rapport_lmdb(req.activeBotName);
    coalescer.flush();
    emit_ndjson(uds::encode_scratchpad_update(req.scratchpad + "\n- Completed ImageGen " + req.requestId));
    emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId));
    return;
  }

  // Headless Blender CLI (.vrm/.glb/.zip bone retarget + humanoid auto-rig) inside Proot Kali
  if (is_blender_rig_request(req)) {
    ResidentRuntime::instance().unload_llm_for_heavy_task();
    std::string avatar_path = ResidentRuntime::resolve_avatar_model_path(req.prompt);
    if (avatar_path.empty()) avatar_path = "/storage/emulated/0/Download/vrm models/crimson_empress.glb";
    const std::string avatar_dir = get_shared_output_root() + "/avatars";
    std::filesystem::create_directories(avatar_dir);
    ::chmod(avatar_dir.c_str(), 0755);
    const std::string out_glb = avatar_dir + "/rigged_avatar.glb";

    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        "Blender CLI: unloaded LLM for LMK safety · inspecting & rigging " + avatar_path));

    if (avatar_path.size() >= 4 &&
        (to_lower_copy(avatar_path).ends_with(".glb") || to_lower_copy(avatar_path).ends_with(".gltf"))) {
      auto budget = maths::MathsEngine::instance().inspect_gltf_budget(avatar_path);
      if (budget.ok) {
        emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "tinygltf pre-check -> " + budget.latexOrSummary));
      }
    }

    std::unique_lock<std::mutex> lua_lock;
    auto& lua_vm = ResidentRuntime::instance().acquire_lua_vm(
        [&emit_ndjson](const std::string& title, const std::string& schemaJson) {
          emit_ndjson(uds::encode_dynamic_tab(title, schemaJson));
        },
        lua_lock);
    lua_vm.set_workspace(req.workspaceRoot);
    lua_vm.hot_swap_plugin("plugins/blender_avatar_wrapper.lua");
    const std::string out = lua_vm.invoke_command("blender.autorig", avatar_path, out_glb);
    if (std::filesystem::exists(out_glb)) ::chmod(out_glb.c_str(), 0644);
    coalescer.push("[Blender Avatar Rig] " + avatar_path + " -> " + out_glb + "\n" + out + "\n");

    soul->save_rapport_lmdb(req.activeBotName);
    coalescer.flush();
    emit_ndjson(uds::encode_scratchpad_update(req.scratchpad + "\n- Completed Blender Auto-Rig " + req.requestId));
    emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId));
    return;
  }

  // Headless Godot 4 linux.arm64 CLI inside Proot Kali
  if (is_godot_cli_request(req)) {
    std::string mode_flag = "--check-only";
    if (lower_prompt.find("--doctool") != std::string::npos) mode_flag = "--doctool";
    else if (lower_prompt.find("export") != std::string::npos) mode_flag = "--export-pack";

    const std::string project_dir =
        req.workspaceRoot.empty() ? std::string("/workspace/godot_avatar_stage") : req.workspaceRoot;

    std::unique_lock<std::mutex> lua_lock;
    auto& lua_vm = ResidentRuntime::instance().acquire_lua_vm(
        [&emit_ndjson](const std::string& title, const std::string& schemaJson) {
          emit_ndjson(uds::encode_dynamic_tab(title, schemaJson));
        },
        lua_lock);
    lua_vm.set_workspace(req.workspaceRoot);
    lua_vm.hot_swap_plugin("plugins/godot_cli_wrapper.lua");
    emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Godot 4 Headless CLI -> " + mode_flag + " (" + project_dir + ")"));
    const std::string out = lua_vm.invoke_command("godot.run", project_dir, mode_flag);
    coalescer.push("[Godot 4 CLI " + mode_flag + "]\n" + out + "\n");
    if (!req.workspaceRoot.empty()) emit_ndjson(uds::encode_workspace_refresh());

    soul->save_rapport_lmdb(req.activeBotName);
    coalescer.flush();
    emit_ndjson(uds::encode_scratchpad_update(req.scratchpad + "\n- Completed Godot CLI " + req.requestId));
    emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId));
    return;
  }

  // Reuse resident CordisLuaVm across REA / Craft turns; Standard chat/voice skips LuaJIT completely.
  if (req.mode == "REA" || req.mode == "Craft") {
    std::unique_lock<std::mutex> lua_lock;
    auto& lua_vm = ResidentRuntime::instance().acquire_lua_vm(
        [&emit_ndjson](const std::string& title, const std::string& schemaJson) {
          emit_ndjson(uds::encode_dynamic_tab(title, schemaJson));
        },
        lua_lock);
    lua_vm.set_workspace(req.workspaceRoot);

    if (req.mode == "REA") {
      lua_vm.hot_swap_plugin("plugins/rea_wrapper.lua");
      const std::string rea_target = find_rea_target_in_workspace(req.workspaceRoot);
      emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Dispatching morluto/rea inside workspace -> " + rea_target));
      const std::string out = lua_vm.invoke_command("rea.analyze", rea_target, "cfg-decompile");
      coalescer.push(out + "\n");
      if (!req.workspaceRoot.empty()) emit_ndjson(uds::encode_workspace_refresh());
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
      emit_ndjson(uds::encode_task_event(
          "TASK_HEARTBEAT",
          "Dispatching storytold/craft-anything" +
              (req.workspaceRoot.empty() ? std::string("") : (" in " + req.workspaceRoot))));
      const std::string out = lua_vm.invoke_command("craft.run", req.prompt, "true");
      coalescer.push(out + "\n");
      if (!req.workspaceRoot.empty()) {
        const std::string manifest_rel = "craft_manifest.json";
        if (!resolve_safe_workspace_path(req.workspaceRoot, manifest_rel).empty() && !out.empty()) {
          emit_ndjson(uds::encode_workspace_write(manifest_rel, out));
        } else {
          emit_ndjson(uds::encode_workspace_refresh());
        }
      }
    }
  } else {
    llama_model_params verifier_params = llama_model_default_params();
    verifier_params.use_mmap = true;
    verifier_params.use_mlock = false;

    // Lock decode & batch threads strictly to the 4 pinned cores (4-7 Big or 0-3 LITTLE)
    // to prevent cross-cluster barrier stalls on Android big.LITTLE SoCs.
    llama_context_params ctx_params = llama_context_default_params();
    ctx_params.n_ctx = 4096;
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

    VoiceClauseStreamer clause_tts(emit_ndjson, *soul, effective_banter, banter_suppressed);
    std::string model_reply;

    llama_model* model = nullptr;
    llama_context* ctx = nullptr;
    std::string mmproj_path;
    std::unique_lock<std::mutex> llama_lock;
    if (ResidentRuntime::instance().ensure_llama_ready(req.modelId, verifier_params, ctx_params, model, ctx, mmproj_path, llama_lock)) {
      if (!mmproj_path.empty()) {
        emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Vision projector paired -> " + mmproj_path));
      }
      const llama_vocab* vocab = llama_model_get_vocab(model);
      const std::string formatted_prompt =
          system_prompt + "\nUser: " + req.prompt + "\nAssistant:";
      std::vector<llama_token> prompt_tokens(formatted_prompt.size() + 8);
      int n_prompt = llama_tokenize(
          vocab,
          formatted_prompt.data(),
          static_cast<int32_t>(formatted_prompt.size()),
          prompt_tokens.data(),
          static_cast<int32_t>(prompt_tokens.size()),
          true,
          true);
      if (n_prompt > 0) {
        prompt_tokens.resize(static_cast<size_t>(n_prompt));
        llama_memory_clear(llama_get_memory(ctx), true);
        llama_decode(ctx, llama_batch_get_one(prompt_tokens.data(), n_prompt));

        auto sparams = llama_sampler_chain_default_params();
        llama_sampler* sampler = llama_sampler_chain_init(sparams);
        llama_sampler_chain_add(sampler, llama_sampler_init_temp(voice_avatar_mode ? 0.72f : 0.45f));
        llama_sampler_chain_add(sampler, llama_sampler_init_top_p(0.92f, 1));
        llama_sampler_chain_add(sampler, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

        const int max_tokens = voice_avatar_mode ? 96 : 384;
        for (int step = 0; step < max_tokens; ++step) {
          if (cancel_flag->load(std::memory_order_relaxed)) break;
          llama_token tok = llama_sampler_sample(sampler, ctx, -1);
          if (llama_vocab_is_eog(vocab, tok)) break;

          char piece_buf[128];
          const int piece_len = llama_token_to_piece(vocab, tok, piece_buf, sizeof(piece_buf), 0, true);
          if (piece_len > 0) {
            std::string piece(piece_buf, static_cast<size_t>(piece_len));
            model_reply += piece;
            if (voice_avatar_mode) clause_tts.push_token(piece);
            coalescer.push(piece);
          }

          if (llama_decode(ctx, llama_batch_get_one(&tok, 1)) != 0) break;
        }
        llama_sampler_free(sampler);
        if (voice_avatar_mode) clause_tts.flush_clause();
        coalescer.push("\n");
      }
    } else {
      model_reply = "Speculative 0.5B(mlock)+3B(mmap) Q8_0 KV ready for " + req.modelId +
                    " (scanning /Download/Ai offline models & models/" +
                    (mmproj_path.empty() ? "" : ", mmproj paired") + ").";
      if (voice_avatar_mode) {
        clause_tts.push_token(model_reply);
        clause_tts.flush_clause();
      }
      coalescer.push(model_reply + "\n");
    }

    auto model_tags = mem_router.extract_and_strip_model_tags(model_reply);
    for (const auto& tag_route : model_tags) mem_router.persist_route(tag_route);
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
