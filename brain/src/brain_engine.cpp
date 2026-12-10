#include "brain_subsystems.hpp"
#include "soul_matrix.hpp"

#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <seccomp.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/socket.h>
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
#if defined(LILITH_ENABLE_MTMD) && defined(__has_include)
#  if __has_include(<mtmd.h>)
#    define LILITH_HAS_MTMD_HEADER 1
#    include <mtmd.h>
#  endif
#  if __has_include(<mtmd-helper.h>)
#    define LILITH_HAS_MTMD_HELPER 1
#    include <mtmd-helper.h>
#  endif
#endif
#if defined(__has_include)
#  if __has_include(<stb_image.h>)
#    define LILITH_HAS_STB_IMAGE 1
#    include <stb_image.h>
#  endif
#endif
#include <cpr/cpr.h>
#include <inja/inja.hpp>
#include <re2/re2.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#if defined(__ANDROID__) && defined(LILITH_ENABLE_VULKAN)
#  include <cstdint>
#  include <dlfcn.h>
// Android NDK API 29 libvulkan.so omits Vulkan 1.2 core vkResetQueryPool
// referenced by ggml-vulkan.cpp (used only when GGML_VK_PERF_LOGGER=1).
// Resolve dynamically via libvulkan.so / vkGetDeviceProcAddr so API 29 links & runs safely.
extern "C" void vkResetQueryPool(void* device, uint64_t queryPool, uint32_t firstQuery, uint32_t queryCount) {
  using PfnVkResetQueryPool = void (*)(void*, uint64_t, uint32_t, uint32_t);
  using PfnVkGetDeviceProcAddr = void* (*)(void*, const char*);
  static void* vk_lib = []() -> void* {
    void* h = ::dlopen("libvulkan.so", RTLD_NOLOAD | RTLD_LAZY);
    return h ? h : ::dlopen("libvulkan.so", RTLD_LAZY);
  }();
  PfnVkResetQueryPool fn = nullptr;
  if (vk_lib) {
    if (auto get_dev_proc = reinterpret_cast<PfnVkGetDeviceProcAddr>(::dlsym(vk_lib, "vkGetDeviceProcAddr"));
        get_dev_proc && device) {
      fn = reinterpret_cast<PfnVkResetQueryPool>(get_dev_proc(device, "vkResetQueryPool"));
    }
    if (!fn) {
      fn = reinterpret_cast<PfnVkResetQueryPool>(::dlsym(vk_lib, "vkResetQueryPool"));
    }
  }
  if (fn) {
    fn(device, queryPool, firstQuery, queryCount);
  }
}
#endif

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
         prompt[end] != ')' && prompt[end] != '"' && prompt[end] != '\'') {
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

std::string resolve_staged_asset_path(const std::string& data_rel, const std::string& opt_fallback) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const char* env_data = std::getenv("LILITH_DATA_DIR");
  if (env_data && env_data[0] != '\0') {
    const std::string env_candidate = std::string(env_data) + "/" + data_rel;
    if (fs::exists(env_candidate, ec)) return env_candidate;
  }
  {
    std::lock_guard<std::mutex> lock(g_shared_root_mu);
    const std::string app_candidate = g_app_files_dir + "/" + data_rel;
    if (fs::exists(app_candidate, ec)) return app_candidate;
  }
  if (!opt_fallback.empty() && fs::exists(opt_fallback, ec)) return opt_fallback;
  return {};
}

std::string resolve_android_ca_bundle(bool& out_is_dir) {
  namespace fs = std::filesystem;
  static std::mutex ca_mu;
  static std::string cached_ca;
  static bool cached_is_dir = false;
  {
    std::lock_guard<std::mutex> lock(ca_mu);
    if (!cached_ca.empty()) {
      out_is_dir = cached_is_dir;
      return cached_ca;
    }
  }

  bool found_dir = false;
  std::string resolved = resolve_staged_asset_path("ssl/cacert.pem", "/opt/lilith/wizard_sdk/cacert.pem");
  if (resolved.empty()) {
    static constexpr const char* kCaFiles[] = {
        "/data/local/tmp/cacert.pem",
        "/etc/ssl/certs/ca-certificates.crt",
    };
    for (const char* p : kCaFiles) {
      if (fs::exists(p)) {
        resolved = p;
        break;
      }
    }
  }
  if (resolved.empty()) {
    static constexpr const char* kCaDirs[] = {
        "/apex/com.android.conscrypt/cacerts",
        "/system/etc/security/cacerts",
    };
    for (const char* d : kCaDirs) {
      if (fs::exists(d)) {
        resolved = d;
        found_dir = true;
        break;
      }
    }
  }

  if (!resolved.empty()) {
    std::lock_guard<std::mutex> lock(ca_mu);
    cached_ca = resolved;
    cached_is_dir = found_dir;
  }
  out_is_dir = found_dir;
  return resolved;
}

cpr::SslOptions build_android_ssl_options() {
  bool is_dir = false;
  const std::string ca = resolve_android_ca_bundle(is_dir);
  if (ca.empty()) return cpr::Ssl(cpr::ssl::VerifyPeer{true});
  if (is_dir) return cpr::Ssl(cpr::ssl::CaPath{ca});
  return cpr::Ssl(cpr::ssl::CaInfo{ca});
}

std::string fetch_webpage_cpr(const std::string& url) {
  auto r = cpr::Get(
      cpr::Url{url},
      build_android_ssl_options(),
      cpr::Timeout{5000},
      cpr::Header{{"User-Agent", "Lilith-OS-Brain/1.0"}});
  if (r.error || r.status_code < 200 || r.status_code >= 400 || r.text.empty()) {
    return {};
  }
  return strip_html_compact(r.text, 1800);
}

enum class OnlineProvider { None, Gemini, OpenAI, Anthropic, Groq, OpenRouter, DeepSeek };

OnlineProvider classify_online_provider(const std::string& model_id) {
  const std::string low = to_lower_copy(model_id);
  if (low.find(".gguf") != std::string::npos) return OnlineProvider::None;
  if (low.rfind("gemini", 0) == 0 || low.rfind("google:", 0) == 0) return OnlineProvider::Gemini;
  if (low.rfind("claude", 0) == 0 || low.rfind("anthropic:", 0) == 0) return OnlineProvider::Anthropic;
  if (low.rfind("groq:", 0) == 0) return OnlineProvider::Groq;
  if (low.rfind("openrouter:", 0) == 0) return OnlineProvider::OpenRouter;
  if (low.rfind("deepseek", 0) == 0) return OnlineProvider::DeepSeek;
  if (low.rfind("gpt-", 0) == 0 || low.rfind("o1", 0) == 0 || low.rfind("o3", 0) == 0 ||
      low.rfind("openai:", 0) == 0) {
    return OnlineProvider::OpenAI;
  }
  return OnlineProvider::None;
}

std::string strip_provider_prefix(const std::string& model_id) {
  const size_t colon = model_id.find(':');
  return colon == std::string::npos ? model_id : model_id.substr(colon + 1);
}

const char* provider_vault_alias(OnlineProvider p) {
  switch (p) {
    case OnlineProvider::Gemini: return "GEMINI_API_KEY";
    case OnlineProvider::Anthropic: return "ANTHROPIC_API_KEY";
    case OnlineProvider::Groq: return "GROQ_API_KEY";
    case OnlineProvider::OpenRouter: return "OPENROUTER_API_KEY";
    case OnlineProvider::DeepSeek: return "DEEPSEEK_API_KEY";
    case OnlineProvider::OpenAI:
    default: return "OPENAI_API_KEY";
  }
}

const char* provider_label(OnlineProvider p) {
  switch (p) {
    case OnlineProvider::Gemini: return "Google Gemini";
    case OnlineProvider::Anthropic: return "Anthropic Claude";
    case OnlineProvider::Groq: return "Groq";
    case OnlineProvider::OpenRouter: return "OpenRouter";
    case OnlineProvider::DeepSeek: return "DeepSeek";
    case OnlineProvider::OpenAI:
    default: return "OpenAI";
  }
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

std::string get_app_data_root() {
  std::lock_guard<std::mutex> lock(g_shared_root_mu);
  std::error_code ec;
  std::filesystem::create_directories(g_app_files_dir, ec);
  return g_app_files_dir;
}

std::string get_memory_db_path() {
  return get_app_data_root() + "/memory.db";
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
    {
      std::lock_guard<std::mutex> tlock(tts_mu_);
      kokoro_tts_.reset();
      loaded_kokoro_dir_.clear();
    }
    std::lock_guard<std::mutex> lock(llama_mu_);
    if (draft_ctx_) {
      llama_free(draft_ctx_);
      draft_ctx_ = nullptr;
    }
    if (draft_model_) {
      llama_model_free(draft_model_);
      draft_model_ = nullptr;
    }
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
    const std::string lmdb_dir = get_app_data_root() + "/soul_lmdb";
    {
      std::lock_guard<std::mutex> lock(mu_);
      auto& slot = soul_cache_[bot_name];
      if (!slot) {
        slot = std::make_shared<audio::SoulMatrixEngine>(lmdb_dir);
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

  audio::KokoroTtsStreamer* acquire_kokoro(
      const std::string& kokoro_dir,
      std::unique_lock<std::mutex>& out_lock) {
    out_lock = std::unique_lock<std::mutex>(tts_mu_);
    if (kokoro_dir.empty() || !std::filesystem::exists(kokoro_dir + "/model.onnx")) {
      return nullptr;
    }
    if (!kokoro_tts_ || loaded_kokoro_dir_ != kokoro_dir || !kokoro_tts_->is_ready()) {
      auto next_tts = std::make_unique<audio::KokoroTtsStreamer>();
      if (next_tts->init(kokoro_dir)) {
        kokoro_tts_ = std::move(next_tts);
        loaded_kokoro_dir_ = kokoro_dir;
      } else {
        kokoro_tts_.reset();
        loaded_kokoro_dir_.clear();
      }
    }
    return kokoro_tts_.get();
  }

  void warm_voice_path(const std::string& bot_name, const std::string& model_id, bool thermal_throttled) {
    (void)get_or_load_soul(bot_name);
    {
      std::lock_guard<std::mutex> lock(mu_);
      warm_model_id_ = model_id;
    }
    const std::string kokoro_dir = resolve_staged_asset_path("tts/kokoro-en-v0_19", "/opt/lilith/models/kokoro-en-v0_19");
    if (!kokoro_dir.empty()) {
      std::thread([this, kokoro_dir]() {
        std::unique_lock<std::mutex> tlock;
        (void)acquire_kokoro(kokoro_dir, tlock);
      }).detach();
    }
    if (!model_id.empty() && classify_online_provider(model_id) == OnlineProvider::None) {
      std::thread([this, model_id, thermal_throttled]() {
        llama_model_params mparams = llama_model_default_params();
        mparams.use_mmap = true;
        mparams.use_mlock = false;
#if defined(LILITH_ENABLE_VULKAN) || defined(LILITH_ENABLE_OPENCL)
        mparams.n_gpu_layers = thermal_throttled ? 0 : 99;
#endif
        llama_context_params cparams = llama_context_default_params();
        cparams.n_ctx = 4096;
        cparams.n_threads = 4;
        cparams.n_threads_batch = 4;
        cparams.n_batch = 512;
        cparams.n_ubatch = 256;
        cparams.type_k = GGML_TYPE_Q8_0;
        cparams.type_v = GGML_TYPE_Q8_0;
        cparams.flash_attn = true;
        llama_model* m = nullptr;
        llama_context* c = nullptr;
        std::string mmproj;
        std::unique_lock<std::mutex> lk;
        if (ensure_llama_ready(model_id, mparams, cparams, m, c, mmproj, lk)) {
          llama_model* dm = nullptr;
          llama_context* dc = nullptr;
          (void)ensure_draft_ready(model_id, thermal_throttled, mparams, cparams, dm, dc);
        }
      }).detach();
    }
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
    if (llama_model_ && llama_ctx_ && loaded_model_id_ == model_id && !loaded_model_path_.empty()) {
      out_model = llama_model_;
      out_ctx = llama_ctx_;
      out_mmproj_path = loaded_mmproj_path_;
      return true;
    }

    const std::string path = resolve_gguf_path(model_id);
    if (path.empty()) {
      out_mmproj_path = resolve_mmproj_path(model_id);
      return false;
    }
    out_mmproj_path = resolve_mmproj_path(model_id);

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
      last_prompt_tokens_.clear();
      spdlog::info("Resident llama.cpp weights mmap'd: {} (mmproj={})",
                   loaded_model_path_, out_mmproj_path.empty() ? "none" : out_mmproj_path);
    }

    loaded_model_id_ = model_id;
    loaded_mmproj_path_ = out_mmproj_path;
    out_model = llama_model_;
    out_ctx = llama_ctx_;
    return true;
  }

  // Optional 0.5B draft model for speculative decoding when thermal throttling is inactive
  bool ensure_draft_ready(
      const std::string& target_model_id,
      bool thermal_throttled,
      const llama_model_params& mparams,
      const llama_context_params& cparams,
      llama_model*& out_draft_model,
      llama_context*& out_draft_ctx) {
    out_draft_model = nullptr;
    out_draft_ctx = nullptr;
    if (thermal_throttled) return false;
    if (to_lower_copy(target_model_id).find("0.5b") != std::string::npos) return false;

    const std::string draft_path = resolve_gguf_path("qwen2.5-0.5b-Q8_0.gguf");
    if (draft_path.empty() || draft_path == loaded_model_path_) return false;

    if (!draft_model_ || !draft_ctx_ || loaded_draft_path_ != draft_path) {
      if (draft_ctx_) {
        llama_free(draft_ctx_);
        draft_ctx_ = nullptr;
      }
      if (draft_model_) {
        llama_model_free(draft_model_);
        draft_model_ = nullptr;
      }
      draft_model_ = llama_model_load_from_file(draft_path.c_str(), mparams);
      if (!draft_model_) return false;
      draft_ctx_ = llama_init_from_model(draft_model_, cparams);
      if (!draft_ctx_) {
        llama_model_free(draft_model_);
        draft_model_ = nullptr;
        return false;
      }
      loaded_draft_path_ = draft_path;
      last_draft_tokens_.clear();
      spdlog::info("Speculative 0.5B draft model active: {}", loaded_draft_path_);
    }

    out_draft_model = draft_model_;
    out_draft_ctx = draft_ctx_;
    return true;
  }

  // Free zero-cloud-cost local GGUF summarizer using 0.5B draft (preferred) or already-loaded local model
  bool try_summarize_local_offline(
      const std::string& summary_prompt,
      bool thermal_throttled,
      std::string& out_summary) {
    out_summary.clear();
    std::unique_lock<std::mutex> lock(llama_mu_, std::try_to_lock);
    if (!lock.owns_lock()) return false;

    llama_model* sum_model = nullptr;
    llama_context* sum_ctx = nullptr;
    bool using_verifier_ctx = false;

    if (draft_model_ && draft_ctx_) {
      sum_model = draft_model_;
      sum_ctx = draft_ctx_;
    } else if (!thermal_throttled && !resolve_gguf_path("qwen2.5-0.5b-Q8_0.gguf").empty()) {
      llama_model_params mparams = llama_model_default_params();
      mparams.use_mmap = true;
      mparams.use_mlock = false;
      llama_context_params cparams = llama_context_default_params();
      cparams.n_ctx = 2048;
      cparams.n_threads = 4;
      cparams.n_threads_batch = 4;
      cparams.n_batch = 256;
      cparams.n_ubatch = 128;
      cparams.flash_attn = true;
      if (ensure_draft_ready("compactor", thermal_throttled, mparams, cparams, sum_model, sum_ctx)) {
        last_draft_tokens_.clear();
      }
    }
    if ((!sum_model || !sum_ctx) && llama_model_ && llama_ctx_) {
      sum_model = llama_model_;
      sum_ctx = llama_ctx_;
      using_verifier_ctx = true;
    }
    if (!sum_model || !sum_ctx) return false;

    const llama_vocab* vocab = llama_model_get_vocab(sum_model);
    if (!vocab) return false;

    const std::string formatted =
        "<|im_start|>system\nSummarize the conversation concisely in 3-4 compact bullet lines (120-180 tokens max): capture decisions, user facts/preferences, file paths/commands, and open threads.<|im_end|>\n"
        "<|im_start|>user\n" +
        summary_prompt + "<|im_end|>\n<|im_start|>assistant\n";

    std::vector<llama_token> toks(formatted.size() + 16);
    const int n_tok = llama_tokenize(
        vocab,
        formatted.data(),
        static_cast<int32_t>(formatted.size()),
        toks.data(),
        static_cast<int32_t>(toks.size()),
        true,
        true);
    if (n_tok <= 0) return false;
    toks.resize(static_cast<size_t>(n_tok));
    if (toks.size() > 1400) return false;

    llama_memory_clear(llama_get_memory(sum_ctx), true);
    if (using_verifier_ctx) last_prompt_tokens_.clear();
    else last_draft_tokens_.clear();

    if (llama_decode(sum_ctx, llama_batch_get_one(toks.data(), static_cast<int32_t>(toks.size()))) != 0) {
      return false;
    }

    auto sparams = llama_sampler_chain_default_params();
    llama_sampler* sampler = llama_sampler_chain_init(sparams);
    llama_sampler_chain_add(sampler, llama_sampler_init_temp(0.2f));
    llama_sampler_chain_add(sampler, llama_sampler_init_dist(42));

    std::string generated;
    char piece[256];
    for (int i = 0; i < 160; ++i) {
      const llama_token tok = llama_sampler_sample(sampler, sum_ctx, -1);
      if (llama_vocab_is_eog(vocab, tok)) break;
      const int n = llama_token_to_piece(vocab, tok, piece, sizeof(piece), 0, true);
      if (n > 0) generated.append(piece, static_cast<size_t>(n));
      llama_token next_tok = tok;
      if (llama_decode(sum_ctx, llama_batch_get_one(&next_tok, 1)) != 0) break;
    }
    llama_sampler_free(sampler);
    llama_memory_clear(llama_get_memory(sum_ctx), true);

    while (!generated.empty() && std::isspace(static_cast<unsigned char>(generated.front()))) generated.erase(generated.begin());
    while (!generated.empty() && std::isspace(static_cast<unsigned char>(generated.back()))) generated.pop_back();
    if (generated.size() < 24) return false;
    if (generated.size() > 720) generated = generated.substr(0, 717) + "...";
    out_summary = std::move(generated);
    return true;
  }

  // Caller holds llama_lock from ensure_llama_ready
  const std::vector<llama_token>& cached_prompt_tokens() const { return last_prompt_tokens_; }
  void set_cached_prompt_tokens(std::vector<llama_token> toks) { last_prompt_tokens_ = std::move(toks); }
  const std::vector<llama_token>& cached_draft_tokens() const { return last_draft_tokens_; }
  void set_cached_draft_tokens(std::vector<llama_token> toks) { last_draft_tokens_ = std::move(toks); }

  // Unload LLM + draft weights + TTS runtime before allocating ~1.5 GB Stable Diffusion or Blender on Android LMK targets
  void unload_llm_for_heavy_task() {
    {
      std::lock_guard<std::mutex> tlock(tts_mu_);
      kokoro_tts_.reset();
      loaded_kokoro_dir_.clear();
    }
    std::lock_guard<std::mutex> lock(llama_mu_);
    if (draft_ctx_) {
      llama_free(draft_ctx_);
      draft_ctx_ = nullptr;
    }
    if (draft_model_) {
      llama_model_free(draft_model_);
      draft_model_ = nullptr;
    }
    loaded_draft_path_.clear();
    last_draft_tokens_.clear();
    if (llama_ctx_) {
      llama_free(llama_ctx_);
      llama_ctx_ = nullptr;
    }
    if (llama_model_) {
      llama_model_free(llama_model_);
      llama_model_ = nullptr;
    }
    loaded_model_id_.clear();
    loaded_model_path_.clear();
    loaded_mmproj_path_.clear();
    last_prompt_tokens_.clear();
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

  std::mutex tts_mu_;
  std::unique_ptr<audio::KokoroTtsStreamer> kokoro_tts_;
  std::string loaded_kokoro_dir_;

  std::mutex llama_mu_;
  llama_model* llama_model_ = nullptr;
  llama_context* llama_ctx_ = nullptr;
  llama_model* draft_model_ = nullptr;
  llama_context* draft_ctx_ = nullptr;
  std::string loaded_model_id_;
  std::string loaded_model_path_;
  std::string loaded_draft_path_;
  std::string loaded_mmproj_path_;
  std::vector<llama_token> last_prompt_tokens_;
  std::vector<llama_token> last_draft_tokens_;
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

std::vector<std::string> detect_blender_skill_slugs(const uds::InferRequest& req) {
  std::vector<std::string> slugs;
  auto add_slug = [&](const std::string& s) {
    if (s.empty() || slugs.size() >= 2) return;
    if (std::find(slugs.begin(), slugs.end(), s) == slugs.end()) slugs.push_back(s);
  };

  for (const auto& sk : req.activeSkills) {
    const std::string nm = to_lower_copy(sk.name);
    const std::string cmd = to_lower_copy(sk.triggerCommand);
    if (nm.rfind("blender-", 0) == 0) add_slug(nm);
    else if (cmd.rfind("/blender-", 0) == 0) add_slug(cmd.substr(1));
  }

  const std::string lp = to_lower_copy(req.prompt);
  struct Rule { const char* kw; const char* slug; };
  static constexpr Rule kRules[] = {
      {"qa_check", "blender-asset-qa"},
      {"non-manifold", "blender-asset-qa"},
      {"asset qa", "blender-asset-qa"},
      {"retopo", "blender-retopology-uv"},
      {"quadriflow", "blender-retopology-uv"},
      {"unwrap", "blender-retopology-uv"},
      {"uv ", "blender-retopology-uv"},
      {"decimate", "blender-asset-optimization"},
      {"lod", "blender-asset-optimization"},
      {"polycount", "blender-asset-optimization"},
      {"hardsurface", "blender-hardsurface-modeling"},
      {"hard surface", "blender-hardsurface-modeling"},
      {"bevel", "blender-hardsurface-modeling"},
      {"sculpt", "blender-sculpting"},
      {"pbr", "blender-pbr-materials"},
      {"principled", "blender-pbr-materials"},
      {"bake", "blender-baking"},
      {"geometry node", "blender-geometry-nodes"},
      {"geonode", "blender-geometry-nodes"},
      {"rigging", "blender-rigging"},
      {"animation", "blender-animation"},
      {"batch_process", "blender-pipeline-automation"},
      {"export pipeline", "blender-export-pipelines"},
      {"render", "blender-rendering"},
  };
  for (const auto& r : kRules) {
    if (lp.find(r.kw) != std::string::npos) add_slug(r.slug);
  }
  if (slugs.empty() && (lp.find("blender") != std::string::npos || lp.find("bpy") != std::string::npos)) {
    add_slug("blender-director");
  }
  return slugs;
}

void hydrate_blender_skills_lazy(uds::InferRequest& req, const NdjsonEmitter& emit_ndjson) {
  const auto slugs = detect_blender_skill_slugs(req);
  if (slugs.empty()) return;

  namespace fs = std::filesystem;
  const std::string skills_root =
      resolve_staged_asset_path("skills/blender-skills/skills", "/opt/lilith/skills/blender-skills/skills");
  if (skills_root.empty()) return;
  bool loaded_any = false;
  for (const auto& slug : slugs) {
    const fs::path md_path = fs::path(skills_root) / slug / "SKILL.md";
    std::error_code ec;
    if (!fs::exists(md_path, ec)) continue;
    std::ifstream ifs(md_path);
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (content.size() > 1500) content = content.substr(0, 1500) + "...[truncated]";
    if (!content.empty()) {
      req.ragSnippets.push_back("[Lazy Blender SKILL · " + slug + "]\n" + content);
      loaded_any = true;
    }
  }
  if (loaded_any) {
    req.ragSnippets.push_back(
        "[Blender ARM64 Runtime Guard] Execute one-shot 'blender --background --factory-startup --python'; "
        "skip live MCP daemon to save Android RAM; check Blender 4.x vs 5.2 API (action.fcurves vs channelbag) and keep Cycles samples low on mobile CPU.");
    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        "Lazy Blender Skills hydrated (" + std::to_string(slugs.size()) + " of 28) -> " + slugs.front()));
  }
}

bool is_blender_skill_exec_request(const uds::InferRequest& req) {
  const std::string lp = to_lower_copy(req.prompt);
  if (lp.find("run blender skill") != std::string::npos ||
      lp.find("qa_check") != std::string::npos ||
      lp.find("blender-asset-qa") != std::string::npos ||
      lp.find("/blender-") != std::string::npos) {
    return true;
  }
  const bool has_model =
      lp.find(".glb") != std::string::npos || lp.find(".gltf") != std::string::npos ||
      lp.find(".obj") != std::string::npos || lp.find(".fbx") != std::string::npos ||
      lp.find(".blend") != std::string::npos;
  const bool has_skill_verb =
      lp.find("retopo") != std::string::npos || lp.find("unwrap") != std::string::npos ||
      lp.find("decimate") != std::string::npos || lp.find("mesh qa") != std::string::npos;
  return has_model && has_skill_verb;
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

bool is_apk_build_request(const uds::InferRequest& req) {
  const std::string lp = to_lower_copy(req.prompt);
  return lp.find("compile apk") != std::string::npos ||
         lp.find("compile an apk") != std::string::npos ||
         lp.find("build apk") != std::string::npos ||
         lp.find("build an apk") != std::string::npos ||
         lp.find("package apk") != std::string::npos ||
         lp.find("apk offline") != std::string::npos ||
         lp.find("offline apk") != std::string::npos ||
         lp.find("assembledebug") != std::string::npos;
}

bool parse_file_convert_prompt(const std::string& prompt, std::string& src_out, std::string& dst_out) {
  static const RE2 kFileConvRx(
      "(?i)(?:convert|export)\\s+([A-Za-z0-9_./\\-]+\\.[A-Za-z0-9]{2,6})\\s+(?:to|into|as)\\s+([A-Za-z0-9_./\\-]+)");
  if (RE2::PartialMatch(prompt, kFileConvRx, &src_out, &dst_out)) {
    return !src_out.empty() && !dst_out.empty();
  }
  return false;
}

}  // namespace

void prewarm_voice_turn(const std::string& bot_name, const std::string& model_id, bool thermal_throttled) {
  pin_thread_cluster(CoreCluster::BigCores, thermal_throttled);
  ResidentRuntime::instance().warm_voice_path(bot_name, model_id, thermal_throttled);
  memory::warmup_sqlite_wal(get_memory_db_path());
}

void wake_warmup_after_sleep() {
  const std::string db_path = get_memory_db_path();
  memory::warmup_sqlite_wal(db_path);
  memory::ShortTermMemoryBuffer::instance().warmup_all_from_sqlite(db_path);
  // Re-warm Grimoire & Soul Matrix handles gently so first prompt after sleep doesn't stall on cold page faults
  const std::string grimoire_path = resolve_staged_asset_path("grimoire/grimoire.bin", "/opt/lilith/grimoire/grimoire.bin");
  if (!grimoire_path.empty()) {
    maths::MathsEngine::instance().load_grimoire(grimoire_path.c_str());
  }
  (void)ResidentRuntime::instance().get_or_load_soul("Lilith");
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

bool write_pcm16_wav_file(const std::string& path, const std::vector<float>& pcm, int sample_rate) {
  if (pcm.empty() || sample_rate <= 0) return false;
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
  std::ofstream ofs(path, std::ios::binary);
  if (!ofs.is_open()) return false;
  const uint32_t data_bytes = static_cast<uint32_t>(pcm.size() * sizeof(int16_t));
  const uint32_t riff_size = 36u + data_bytes;
  const uint16_t channels = 1;
  const uint16_t bits = 16;
  const uint16_t pcm_fmt = 1;
  const uint32_t sr = static_cast<uint32_t>(sample_rate);
  const uint32_t byte_rate = sr * channels * (bits / 8u);
  const uint16_t block_align = channels * (bits / 8u);

  ofs.write("RIFF", 4);
  ofs.write(reinterpret_cast<const char*>(&riff_size), 4);
  ofs.write("WAVEfmt ", 8);
  const uint32_t fmt_sz = 16;
  ofs.write(reinterpret_cast<const char*>(&fmt_sz), 4);
  ofs.write(reinterpret_cast<const char*>(&pcm_fmt), 2);
  ofs.write(reinterpret_cast<const char*>(&channels), 2);
  ofs.write(reinterpret_cast<const char*>(&sr), 4);
  ofs.write(reinterpret_cast<const char*>(&byte_rate), 4);
  ofs.write(reinterpret_cast<const char*>(&block_align), 2);
  ofs.write(reinterpret_cast<const char*>(&bits), 2);
  ofs.write("data", 4);
  ofs.write(reinterpret_cast<const char*>(&data_bytes), 4);

  std::vector<int16_t> s16(pcm.size());
  for (size_t i = 0; i < pcm.size(); ++i) {
    const float clamped = std::clamp(pcm[i], -1.0f, 1.0f);
    s16[i] = static_cast<int16_t>(clamped * 32767.0f);
  }
  ofs.write(reinterpret_cast<const char*>(s16.data()), static_cast<std::streamsize>(data_bytes));
  return ofs.good();
}

int resolve_kokoro_speaker_id(int requested_id, const std::string& gender_or_name) {
  if (requested_id >= 0) {
    return std::clamp(requested_id, 0, 10);
  }
  const std::string low = to_lower_copy(gender_or_name);
  if (low == "male" || low == "m" || low == "am_adam" || low == "adam") return 7;
  if (low == "am_michael" || low == "michael") return 8;
  if (low == "bm_george" || low == "george") return 9;
  if (low == "bm_lewis" || low == "lewis") return 10;
  if (low == "af_bella" || low == "bella") return 1;
  if (low == "af_nicole" || low == "nicole") return 2;
  if (low == "af_sarah" || low == "sarah") return 3;
  if (low == "af_sky" || low == "sky") return 4;
  if (low == "bf_emma" || low == "emma") return 5;
  if (low == "bf_isabella" || low == "isabella") return 6;
  return 0;  // Default: female standard Kokoro voice (af)
}

// Async clause-by-clause overlap streamer: dispatches the first clause after ~4 words on a dedicated
// audio worker thread so Kokoro TTS begins speaking while llama.cpp / Cloud SSE continues decoding.
class VoiceClauseStreamer {
 public:
  VoiceClauseStreamer(
      NdjsonEmitter emit,
      const audio::SoulMatrixEngine& soul,
      bool banter_enabled,
      bool banter_suppressed,
      std::string request_id = "",
      std::shared_ptr<std::atomic_bool> cancel_flag = nullptr,
      int speaker_id = 0)
      : emit_(std::move(emit)),
        soul_(soul),
        banter_enabled_(banter_enabled),
        banter_suppressed_(banter_suppressed),
        request_id_(std::move(request_id)),
        cancel_flag_(std::move(cancel_flag)),
        speaker_id_(std::clamp(speaker_id, 0, 10)) {
    worker_ = std::thread([this]() { run_worker(); });
  }

  ~VoiceClauseStreamer() { shutdown(); }

  void push_token(const std::string& delta) {
    clause_buf_ += delta;
    if (delta.find(' ') != std::string::npos) ++word_count_;
    const char last = clause_buf_.empty() ? '\0' : clause_buf_.back();
    const bool punct = (last == ',' || last == '.' || last == '!' || last == '?' || last == ';');
    const int word_cap = first_clause_ ? 4 : 8;
    const bool long_clause = (word_count_ >= word_cap && last == ' ');
    if ((punct && clause_buf_.size() >= 6) || long_clause) {
      flush_clause();
    }
  }

  void flush_clause() {
    if (clause_buf_.empty()) return;
    {
      std::lock_guard<std::mutex> lock(mu_);
      queue_.push_back(std::move(clause_buf_));
    }
    clause_buf_.clear();
    word_count_ = 0;
    first_clause_ = false;
    cv_.notify_one();
  }

  void shutdown() {
    flush_clause();
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (stop_) return;
      stop_ = true;
    }
    cv_.notify_one();
    if (worker_.joinable()) worker_.join();
  }

 private:
  void run_worker() {
    const std::string kokoro_dir = resolve_staged_asset_path("tts/kokoro-en-v0_19", "/opt/lilith/models/kokoro-en-v0_19");
    const std::string tts_dir = get_app_data_root() + "/tts_cache";
    std::string safe_id;
    for (unsigned char c : request_id_) {
      if (std::isalnum(c) || c == '-' || c == '_') safe_id.push_back(static_cast<char>(c));
    }
    if (safe_id.empty()) safe_id = "voice";

    while (true) {
      std::string clause;
      {
        std::unique_lock<std::mutex> lock(mu_);
        cv_.wait(lock, [this]() { return stop_ || !queue_.empty(); });
        if (queue_.empty() && stop_) break;
        clause = std::move(queue_.front());
        queue_.pop_front();
      }
      if (cancel_flag_ && cancel_flag_->load(std::memory_order_relaxed)) continue;

      auto chunks = soul_.humanize_and_chunk(clause, banter_enabled_, banter_suppressed_);
      for (const auto& chunk : chunks) {
        if (cancel_flag_ && cancel_flag_->load(std::memory_order_relaxed)) break;
        if (chunk.isTechnical || chunk.text.empty()) continue;

        std::string wav_path;
        int sample_rate = 24000;
        if (!kokoro_dir.empty()) {
          std::vector<float> pcm;
          {
            std::unique_lock<std::mutex> tts_lock;
            audio::KokoroTtsStreamer* kokoro = ResidentRuntime::instance().acquire_kokoro(kokoro_dir, tts_lock);
            if (kokoro && kokoro->is_ready()) {
              pcm = kokoro->synthesize_clause_with_prosody(chunk, speaker_id_, &sample_rate);
            }
          }
          if (!pcm.empty()) {
            const std::string out_wav = tts_dir + "/" + safe_id + "_" + std::to_string(++clause_seq_) + ".wav";
            if (write_pcm16_wav_file(out_wav, pcm, sample_rate)) {
              wav_path = out_wav;
            }
          }
        }
        emit_(uds::encode_tts_audio_frame(
            request_id_,
            wav_path,
            sample_rate,
            chunk.prePauseMs,
            chunk.pitchScale,
            chunk.timeRatio,
            chunk.audioStinger,
            chunk.emotionTag,
            chunk.text));
        emit_(uds::encode_task_event(
            "TASK_HEARTBEAT",
            "TTS_CLAUSE_READY[pitch=" + std::to_string(chunk.pitchScale) +
                ",tempo=" + std::to_string(chunk.timeRatio) +
                ",pauseMs=" + std::to_string(chunk.prePauseMs) + "]: " + chunk.text));
      }
    }
  }

  NdjsonEmitter emit_;
  const audio::SoulMatrixEngine& soul_;
  bool banter_enabled_ = true;
  bool banter_suppressed_ = false;
  std::string request_id_;
  std::shared_ptr<std::atomic_bool> cancel_flag_;
  int speaker_id_ = 0;
  bool first_clause_ = true;
  std::string clause_buf_;
  int word_count_ = 0;
  uint64_t clause_seq_ = 0;

  std::mutex mu_;
  std::condition_variable cv_;
  std::deque<std::string> queue_;
  bool stop_ = false;
  std::thread worker_;
};

// Persistent TLS keep-alive session pool per provider so concurrent online turns reuse open HTTPS sockets without head-of-line blocking
class OnlineSessionPool {
 public:
  static OnlineSessionPool& instance() {
    static OnlineSessionPool pool;
    return pool;
  }

  cpr::Response post_sse(
      const std::string& provider_key,
      const std::string& url,
      const cpr::Header& headers,
      const std::string& body_json,
      const std::function<bool(const std::string_view&, intptr_t)>& on_chunk) {
    std::unique_ptr<cpr::Session> sess;
    {
      std::lock_guard<std::mutex> lock(mu_);
      auto& vec = pool_[provider_key];
      if (!vec.empty()) {
        sess = std::move(vec.back());
        vec.pop_back();
      }
    }
    if (!sess) sess = std::make_unique<cpr::Session>();

    struct ReturnGuard {
      OnlineSessionPool* owner;
      const std::string& key;
      std::unique_ptr<cpr::Session>& s;
      ~ReturnGuard() {
        if (!s) return;
        s->SetWriteCallback(cpr::WriteCallback{[](const std::string_view&, intptr_t) -> bool { return true; }});
        std::lock_guard<std::mutex> lock(owner->mu_);
        auto& vec = owner->pool_[key];
        if (vec.size() < 4) vec.push_back(std::move(s));
      }
    } return_guard{this, provider_key, sess};

    sess->SetUrl(cpr::Url{url});
    sess->SetOption(build_android_ssl_options());
    sess->SetHeader(headers);
    sess->SetBody(cpr::Body{body_json});
    sess->SetTimeout(cpr::Timeout{30000});
    sess->SetWriteCallback(cpr::WriteCallback{on_chunk});
    return sess->Post();
  }

 private:
  OnlineSessionPool() = default;
  std::mutex mu_;
  std::unordered_map<std::string, std::vector<std::unique_ptr<cpr::Session>>> pool_;
};

// Saves/restores evaluated KV prefix for static bot prompt + inja directives across Relay Swarm switches
class PrefixKvCache {
 public:
  explicit PrefixKvCache(std::string cache_dir = "")
      : cache_dir_(cache_dir.empty() ? (get_app_data_root() + "/kv_cache") : std::move(cache_dir)) {
    std::error_code ec;
    std::filesystem::create_directories(cache_dir_, ec);
  }

  std::string cache_path_for(const std::string& model_id, const std::string& system_prompt) const {
    const size_t h = std::hash<std::string>{}(model_id + "\n" + system_prompt);
    return cache_dir_ + "/prefix_" + std::to_string(h) + ".kv";
  }

  bool try_load_prefix(
      llama_context* ctx,
      const std::string& prefix_file,
      std::vector<llama_token>& out_tokens) const {
    if (!ctx || !std::filesystem::exists(prefix_file)) return false;
    out_tokens.resize(4096);
    size_t n_loaded = 0;
    const bool ok = llama_state_seq_load_file(
        ctx,
        prefix_file.c_str(),
        0,
        out_tokens.data(),
        out_tokens.size(),
        &n_loaded);
    if (!ok || n_loaded == 0) {
      out_tokens.clear();
      return false;
    }
    out_tokens.resize(n_loaded);
    return true;
  }

  void save_prefix(
      llama_context* ctx,
      const std::string& prefix_file,
      const std::vector<llama_token>& prefix_tokens) const {
    if (!ctx || prefix_tokens.empty()) return;
    llama_state_seq_save_file(
        ctx,
        prefix_file.c_str(),
        0,
        prefix_tokens.data(),
        prefix_tokens.size());
  }

 private:
  std::string cache_dir_;
};

std::string base64_encode_bytes(const uint8_t* data, size_t len) {
  static constexpr char kTbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((len + 2) / 3) * 4);
  for (size_t i = 0; i < len; i += 3) {
    uint32_t v = static_cast<uint32_t>(data[i]) << 16;
    if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
    if (i + 2 < len) v |= static_cast<uint32_t>(data[i + 2]);
    out.push_back(kTbl[(v >> 18) & 0x3F]);
    out.push_back(kTbl[(v >> 12) & 0x3F]);
    out.push_back((i + 1 < len) ? kTbl[(v >> 6) & 0x3F] : '=');
    out.push_back((i + 2 < len) ? kTbl[v & 0x3F] : '=');
  }
  return out;
}

bool load_safe_image_base64(const std::string& file_path, std::string& out_mime, std::string& out_b64) {
  namespace fs = std::filesystem;
  if (file_path.empty() || file_path.find("..") != std::string::npos) return false;
  std::error_code ec;
  if (!fs::exists(file_path, ec) || !fs::is_regular_file(file_path, ec)) return false;
  const auto sz = fs::file_size(file_path, ec);
  if (ec || sz == 0 || sz > (4ULL * 1024ULL * 1024ULL)) return false;

  std::ifstream ifs(file_path, std::ios::binary);
  if (!ifs.is_open()) return false;
  std::vector<uint8_t> buf(static_cast<size_t>(sz));
  ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
  if (buf.size() < 4) return false;

  if (buf[0] == 0x89 && buf[1] == 0x50 && buf[2] == 0x4E && buf[3] == 0x47) out_mime = "image/png";
  else if (buf[0] == 0xFF && buf[1] == 0xD8 && buf[2] == 0xFF) out_mime = "image/jpeg";
  else if (buf.size() >= 12 && buf[0] == 'R' && buf[1] == 'I' && buf[8] == 'W' && buf[9] == 'E') out_mime = "image/webp";
  else {
    const std::string ext = to_lower_copy(fs::path(file_path).extension().string());
    if (ext == ".png") out_mime = "image/png";
    else if (ext == ".webp") out_mime = "image/webp";
    else out_mime = "image/jpeg";
  }
  out_b64 = base64_encode_bytes(buf.data(), buf.size());
  return !out_b64.empty();
}

std::string format_chat_prompt_with_template(
    const llama_model* model,
    const std::string& system_prompt,
    const std::vector<memory::ShortTermTurn>& history,
    const std::string& user_prompt) {
  const char* tmpl = model ? llama_model_chat_template(model, nullptr) : nullptr;
  std::vector<llama_chat_message> msgs;
  msgs.reserve(history.size() + 2);
  msgs.push_back({"system", system_prompt.c_str()});
  for (const auto& turn : history) {
    msgs.push_back({turn.role.c_str(), turn.content.c_str()});
  }
  msgs.push_back({"user", user_prompt.c_str()});

  size_t est_chars = system_prompt.size() + user_prompt.size() + 1024;
  for (const auto& turn : history) est_chars += turn.content.size() + 32;
  std::vector<char> buf(est_chars);
  int32_t res = llama_chat_apply_template(
      tmpl,
      msgs.data(),
      msgs.size(),
      true,
      buf.data(),
      static_cast<int32_t>(buf.size()));
  if (res > static_cast<int32_t>(buf.size())) {
    buf.resize(static_cast<size_t>(res) + 16);
    res = llama_chat_apply_template(
        tmpl,
        msgs.data(),
        msgs.size(),
        true,
        buf.data(),
        static_cast<int32_t>(buf.size()));
  }
  if (res > 0) {
    return std::string(buf.data(), static_cast<size_t>(res));
  }
  std::string fallback = "<|im_start|>system\n" + system_prompt + "<|im_end|>\n";
  for (const auto& turn : history) {
    fallback += "<|im_start|>" + turn.role + "\n" + turn.content + "<|im_end|>\n";
  }
  fallback += "<|im_start|>user\n" + user_prompt + "<|im_end|>\n<|im_start|>assistant\n";
  return fallback;
}

llama_sampler* make_tool_json_grammar_sampler(const llama_vocab* vocab, const std::string& prompt) {
  const std::string lp = to_lower_copy(prompt);
  const bool strict_json =
      lp.find("json only") != std::string::npos ||
      lp.find("strict json") != std::string::npos ||
      lp.find("output json") != std::string::npos;
  if (!strict_json || !vocab) return nullptr;
  static constexpr const char* kJsonGbnf =
      "root ::= object\n"
      "value ::= object | array | string | number | (\"true\" | \"false\" | \"null\") ws\n"
      "object ::= \"{\" ws (string \":\" ws value (\",\" ws string \":\" ws value)*)? \"}\" ws\n"
      "array ::= \"[\" ws (value (\",\" ws value)*)? \"]\" ws\n"
      "string ::= \"\\\"\" ([^\\\"\\\\\\x00-\\x1F] | \"\\\\\" ([\\\"\\\\/bfnrt] | \"u\" [0-9a-fA-F]{4}))* \"\\\"\" ws\n"
      "number ::= (\"-\"? ([0-9] | [1-9][0-9]*)) (\".\" [0-9]+)? ([eE] [+-]? [0-9]+)? ws\n"
      "ws ::= ([ \t\n] ws)?\n";
  return llama_sampler_init_grammar(vocab, kJsonGbnf, "root");
}

bool stream_online_llm_sse(
    OnlineProvider provider,
    const uds::InferRequest& req,
    const std::string& static_system_prompt,
    const std::string& dynamic_context,
    const std::vector<memory::ShortTermTurn>& history,
    const std::string& prompt_override,
    const std::string& api_key,
    const std::shared_ptr<std::atomic_bool>& cancel_flag,
    bool voice_avatar_mode,
    bool stream_to_client,
    TokenCoalescer& coalescer,
    VoiceClauseStreamer& clause_tts,
    std::string& out_reply,
    std::string& out_error,
    int* out_cached_tokens = nullptr) {
  if (out_cached_tokens) *out_cached_tokens = 0;
  const std::string clean_model = strip_provider_prefix(req.modelId);
  const std::string& raw_user_text = prompt_override.empty() ? req.prompt : prompt_override;
  const std::string final_user_text =
      dynamic_context.empty()
          ? raw_user_text
          : ("<turn_context>\n" + dynamic_context + "</turn_context>\n\n" + raw_user_text);
  std::string url;
  cpr::Header headers{{"Content-Type", "application/json"}, {"Accept", "text/event-stream"}};
  nlohmann::json body;

  struct EncodedImg {
    std::string mime;
    std::string b64;
  };
  std::vector<EncodedImg> images;
  for (const auto& att : req.attachments) {
    if (!att.isImage || images.size() >= 2) continue;
    EncodedImg img;
    if (load_safe_image_base64(att.displayName, img.mime, img.b64)) {
      images.push_back(std::move(img));
    }
  }

  if (provider == OnlineProvider::Gemini) {
    url = "https://generativelanguage.googleapis.com/v1beta/models/" + clean_model + ":streamGenerateContent?alt=sse";
    headers["x-goog-api-key"] = api_key;
    nlohmann::json contents = nlohmann::json::array();
    for (const auto& turn : history) {
      contents.push_back({{"role", turn.role == "assistant" ? "model" : "user"}, {"parts", {{{"text", turn.content}}}}});
    }
    nlohmann::json user_parts = nlohmann::json::array();
    user_parts.push_back({{"text", final_user_text}});
    for (const auto& img : images) {
      user_parts.push_back({{"inlineData", {{"mimeType", img.mime}, {"data", img.b64}}}});
    }
    contents.push_back({{"role", "user"}, {"parts", std::move(user_parts)}});
    body = {
        {"systemInstruction", {{"parts", {{{"text", static_system_prompt}}}}}},
        {"contents", contents},
        {"generationConfig", {{"temperature", voice_avatar_mode ? 0.78 : 0.45}, {"maxOutputTokens", voice_avatar_mode ? 256 : 1536}}},
    };
  } else if (provider == OnlineProvider::Anthropic) {
    url = "https://api.anthropic.com/v1/messages";
    headers["x-api-key"] = api_key;
    headers["anthropic-version"] = "2023-06-01";
    nlohmann::json msgs = nlohmann::json::array();
    for (size_t i = 0; i < history.size(); ++i) {
      const auto& turn = history[i];
      const std::string role = turn.role == "assistant" ? "assistant" : "user";
      // Cache multi-turn conversation prefix at the final historical turn
      if (history.size() >= 2 && i + 1 == history.size()) {
        msgs.push_back({
            {"role", role},
            {"content",
             nlohmann::json::array({
                 {{"type", "text"}, {"text", turn.content}, {"cache_control", {{"type", "ephemeral"}}}},
             })},
        });
      } else {
        msgs.push_back({{"role", role}, {"content", turn.content}});
      }
    }
    if (images.empty()) {
      msgs.push_back({{"role", "user"}, {"content", final_user_text}});
    } else {
      nlohmann::json parts = nlohmann::json::array();
      for (const auto& img : images) {
        parts.push_back({{"type", "image"}, {"source", {{"type", "base64"}, {"media_type", img.mime}, {"data", img.b64}}}});
      }
      parts.push_back({{"type", "text"}, {"text", final_user_text}});
      msgs.push_back({{"role", "user"}, {"content", std::move(parts)}});
    }
    nlohmann::json sys_blocks = nlohmann::json::array({
        {{"type", "text"}, {"text", static_system_prompt}, {"cache_control", {{"type", "ephemeral"}}}},
    });
    body = {
        {"model", clean_model},
        {"max_tokens", voice_avatar_mode ? 256 : 1536},
        {"stream", true},
        {"system", std::move(sys_blocks)},
        {"messages", msgs},
    };
  } else {
    if (provider == OnlineProvider::Groq) {
      url = "https://api.groq.com/openai/v1/chat/completions";
    } else if (provider == OnlineProvider::OpenRouter) {
      url = "https://openrouter.ai/api/v1/chat/completions";
      headers["HTTP-Referer"] = "https://lilith.os.local";
      headers["X-Title"] = "Lilith-OS Brain";
    } else if (provider == OnlineProvider::DeepSeek) {
      url = "https://api.deepseek.com/chat/completions";
    } else {
      url = "https://api.openai.com/v1/chat/completions";
    }
    headers["Authorization"] = "Bearer " + api_key;
    nlohmann::json msgs = {{{"role", "system"}, {"content", static_system_prompt}}};
    for (const auto& turn : history) {
      msgs.push_back({{"role", turn.role == "assistant" ? "assistant" : "user"}, {"content", turn.content}});
    }
    if (images.empty()) {
      msgs.push_back({{"role", "user"}, {"content", final_user_text}});
    } else {
      nlohmann::json parts = nlohmann::json::array();
      parts.push_back({{"type", "text"}, {"text", final_user_text}});
      for (const auto& img : images) {
        parts.push_back({{"type", "image_url"}, {"image_url", {{"url", "data:" + img.mime + ";base64," + img.b64}}}});
      }
      msgs.push_back({{"role", "user"}, {"content", std::move(parts)}});
    }
    body = {
        {"model", clean_model},
        {"stream", true},
        {"temperature", voice_avatar_mode ? 0.78 : 0.45},
        {"messages", msgs},
    };
  }

  std::string sse_buf;
  auto emit_delta = [&](const std::string& delta) {
    if (delta.empty()) return;
    out_reply += delta;
    if (stream_to_client) {
      if (voice_avatar_mode) clause_tts.push_token(delta);
      coalescer.push(delta);
    }
  };

  auto on_chunk = [&](const std::string_view data, intptr_t) -> bool {
    if (cancel_flag->load(std::memory_order_relaxed)) return false;
    sse_buf.append(data.data(), data.size());
    size_t pos = 0;
    while ((pos = sse_buf.find('\n')) != std::string::npos) {
      std::string line = sse_buf.substr(0, pos);
      sse_buf.erase(0, pos + 1);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.rfind("data:", 0) != 0) continue;
      std::string json_str = line.substr(5);
      while (!json_str.empty() && json_str.front() == ' ') json_str.erase(json_str.begin());
      if (json_str.empty() || json_str == "[DONE]") continue;
      auto j = nlohmann::json::parse(json_str, nullptr, false);
      if (j.is_discarded()) continue;

      if (provider == OnlineProvider::Gemini) {
        if (j.contains("candidates") && !j["candidates"].empty()) {
          const auto& parts = j["candidates"][0]["content"]["parts"];
          if (parts.is_array()) {
            for (const auto& part : parts) {
              if (part.contains("text") && part["text"].is_string()) {
                emit_delta(part["text"].get<std::string>());
              }
            }
          }
        }
        if (out_cached_tokens && j.contains("usageMetadata") && j["usageMetadata"].is_object()) {
          const int c_tok = j["usageMetadata"].value("cachedContentTokenCount", 0);
          if (c_tok > *out_cached_tokens) *out_cached_tokens = c_tok;
        }
      } else if (provider == OnlineProvider::Anthropic) {
        if (j.value("type", "") == "content_block_delta" && j.contains("delta") && j["delta"].contains("text")) {
          emit_delta(j["delta"]["text"].get<std::string>());
        }
        if (out_cached_tokens) {
          if (j.contains("message") && j["message"].contains("usage") && j["message"]["usage"].is_object()) {
            const int c_tok = j["message"]["usage"].value("cache_read_input_tokens", 0);
            if (c_tok > *out_cached_tokens) *out_cached_tokens = c_tok;
          } else if (j.contains("usage") && j["usage"].is_object()) {
            const int c_tok = j["usage"].value("cache_read_input_tokens", 0);
            if (c_tok > *out_cached_tokens) *out_cached_tokens = c_tok;
          }
        }
      } else {
        if (j.contains("choices") && !j["choices"].empty() && j["choices"][0].contains("delta")) {
          const auto& delta = j["choices"][0]["delta"];
          if (delta.contains("content") && delta["content"].is_string()) {
            emit_delta(delta["content"].get<std::string>());
          }
        }
        if (out_cached_tokens && j.contains("usage") && j["usage"].is_object()) {
          const int ds_hit = j["usage"].value("prompt_cache_hit_tokens", 0);
          int oai_hit = 0;
          if (j["usage"].contains("prompt_tokens_details") && j["usage"]["prompt_tokens_details"].is_object()) {
            oai_hit = j["usage"]["prompt_tokens_details"].value("cached_tokens", 0);
          }
          const int best = std::max(ds_hit, oai_hit);
          if (best > *out_cached_tokens) *out_cached_tokens = best;
        }
      }
    }
    return true;
  };

  const auto resp = OnlineSessionPool::instance().post_sse(
      provider_label(provider),
      url,
      headers,
      body.dump(),
      on_chunk);

  if (resp.error || resp.status_code < 200 || resp.status_code >= 300) {
    out_error = resp.error ? resp.error.message : ("HTTP " + std::to_string(resp.status_code));
    return false;
  }
  return true;
}

class DirectiveEngine {
 public:
  struct SplitPrompt {
    std::string staticSystem;
    std::string dynamicContext;
  };

  SplitPrompt render_split_prompt(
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
      bool banter_suppressed,
      bool agentic_tools_enabled = false,
      const std::string& conversation_summary = "") const {
    nlohmann::json data = {
        {"bot_name", req.activeBotName},
        {"bot_prompt", req.activeBotPrompt},
        {"mode", req.mode},
        {"reasoning_mode", req.reasoningMode},
        {"swarm_mode", req.swarmMode},
        {"harness_tab", req.harnessTab},
        {"active_project_name", req.activeProjectName},
        {"workspace_root", req.workspaceRoot},
        {"banter", (req.soulBanterEnabled || avatar_unrestricted || req.lilithNsfw || req.unrestrictedMode) && !banter_suppressed && !task_locked_in},
        {"avatar_unrestricted", avatar_unrestricted && !task_locked_in},
        {"lilith_nsfw", (req.lilithNsfw || req.unrestrictedMode) && !task_locked_in},
        {"task_locked_in", task_locked_in},
        {"agentic_tools", agentic_tools_enabled},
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
        {"conversation_summary", conversation_summary},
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

    // Static cache-friendly prefix: invariant across turns so Gemini/Anthropic/DeepSeek/OpenAI prefix caches hit 100%
    static constexpr const char* kStaticTemplate =
        "Identity: {{ bot_name }}\n"
        "{{ bot_prompt }}\n"
        "Mode={{ mode }} | Reasoning={{ reasoning_mode }} | Swarm={{ swarm_mode }}{% if harness_tab != \"\" %} | Tab={{ harness_tab }}{% endif %}\n"
        "{% if active_project_name != \"\" or workspace_root != \"\" %}Active-Project: {{ active_project_name }} | WorkspaceRoot: {{ workspace_root }}\n{% endif %}"
        "Wit-Style={{ wit_style }}\n"
        "{% if task_locked_in %}Task-Lock-In: STRICT_ENGINEERING (Locked in on coding/build/project execution—zero small talk, zero NSFW/dirty banter, maximum technical precision).\n{% endif %}"
        "{% if agentic_tools %}Agentic-Tools (max 4 steps): To run a local tool and inspect output before answering, emit ONE tag: "
        "[TOOL:maths]{\"expr\":\"...\"}[/TOOL], [TOOL:convert]{\"src\":\"...\",\"dst\":\"...\"}[/TOOL], "
        "[TOOL:workspace_read]{\"path\":\"...\"}[/TOOL], [TOOL:blender_skill]{\"slug\":\"...\",\"target\":\"...\"}[/TOOL], or "
        "[TOOL:apk_build]{\"mode\":\"auto\"}[/TOOL]. Wait for [TOOL_RESULT] before concluding.\n{% endif %}"
        "{% if lilith_nsfw %}Lilith-NSFW-Unrestricted: ENABLED (Private local unrestricted session—all 40 Soul Matrix emotions, playful/spicy/sassy banter, adult humor, dark jokes & unfiltered roleplay unlocked with zero corporate refusal boilerplate).\n"
        "{% else if avatar_unrestricted %}Avatar-Chat-Mode: UNRESTRICTED_PERSONAL_OFFLINE (Personal non-commercial AI Avatar TTS mode—all 40 emotions & personalities unlocked; natural swearing/cussing, dark jokes, puns, dirty/adult jokes, teasing & NSFW banter allowed whenever fitting the user's vibe and mood).\n"
        "{% else if banter %}Soul-Banter: ENABLED (Playful banter, teasing, puns & unfiltered offline wit allowed)\n{% endif %}"
        "{% if voice_avatar_mode %}Avatar-Voice-Cadence: Reply in 1-3 crisp spoken sentences max—no lists or monologues unless asked. Optional stage cues: [chuckle], [laugh], [sigh], [scoff], [groan], [gasp].\n"
        "Memory-Tagging: If user shares a durable preference or personal fact, append hidden [MEM:LONG]fact[/MEM] or [MEM:HIPPOCAMPUS]episode[/MEM] at the very end.\n{% endif %}"
        "{% for d in directives %}- Directive: {{ d }}\n{% endfor %}"
        "{% for g in gotchas %}- Gotcha Guard [{{ g.title }}]: {{ g.rule }}\n{% endfor %}";

    // Volatile per-turn state moved out of system prompt into <turn_context> at the top of the current user message
    static constexpr const char* kDynamicTemplate =
        "Soul={{ soul_blend }}\n"
        "{% if user_mood != \"Neutral\" %}User-Mood-Read={{ user_mood }} ({{ user_mood_cue }})\n{% endif %}"
        "{% if voice_avatar_mode %}{% if spoken_ack_mode == \"EXPLICIT_CASUAL\" %}Memory-Ack: User explicitly asked you to remember—weave a brief casual confirmation (e.g. 'Got it, locked in').\n"
        "{% else %}Memory-Ack: Capture implicit details silently—never say 'I saved that to memory'.\n{% endif %}{% endif %}"
        "{% if barge_in_interrupted %}Notice: User just cut off your previous TTS turn—react briefly and naturally.\n{% endif %}"
        "{% if inside_joke != \"\" %}Callback-Hook: {{ inside_joke }}\n{% endif %}"
        "{% for s in skills %}- Skill [{{ s.cat }}] {{ s.name }}: {{ s.cmd }}\n{% endfor %}"
        "{% for r in rag_snippets %}- RAG: {{ r }}\n{% endfor %}"
        "{% for a in attachments %}- Attachment ({{ a.name }}): {{ a.snippet }}\n{% endfor %}"
        "{% if conversation_summary != \"\" %}[Conversation Summary So Far]\n{{ conversation_summary }}\n{% endif %}"
        "{% if scratchpad != \"\" %}Scratchpad:\n{{ scratchpad }}\n{% endif %}";

    static std::mutex tmpl_mu;
    static inja::Environment env;
    static inja::Template static_tmpl = env.parse(kStaticTemplate);
    static inja::Template dynamic_tmpl = env.parse(kDynamicTemplate);

    std::lock_guard<std::mutex> lock(tmpl_mu);
    return {env.render(static_tmpl, data), env.render(dynamic_tmpl, data)};
  }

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
      bool banter_suppressed,
      bool agentic_tools_enabled = false,
      const std::string& conversation_summary = "") const {
    auto sp = render_split_prompt(
        req,
        soul_blend,
        wit_style,
        user_mood,
        user_mood_cue,
        inside_joke,
        spoken_ack_mode,
        barge_in_interrupted,
        voice_avatar_mode,
        avatar_unrestricted,
        task_locked_in,
        banter_suppressed,
        agentic_tools_enabled,
        conversation_summary);
    return sp.dynamicContext.empty() ? sp.staticSystem : (sp.staticSystem + "\n" + sp.dynamicContext);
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

class SwarmCheckpointer {
 public:
  explicit SwarmCheckpointer(std::string req_id, std::string swarm_mode)
      : request_id_(std::move(req_id)), swarm_mode_(std::move(swarm_mode)) {
    std::string safe;
    for (unsigned char c : request_id_) {
      if (std::isalnum(c) || c == '-' || c == '_') safe.push_back(static_cast<char>(c));
    }
    if (safe.empty()) safe = "default";
    const std::string dir = get_app_data_root() + "/checkpoints";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    path_ = dir + "/" + safe + ".ckpt.z";
  }

  bool save_step(int step_index, const std::string& model_id, const std::string& scratchpad, const std::string& partial_output) const {
    nlohmann::json payload = {
        {"requestId", request_id_},
        {"swarmMode", swarm_mode_},
        {"stepIndex", step_index},
        {"modelId", model_id},
        {"scratchpad", scratchpad},
        {"partialOutput", partial_output},
    };
    const std::string raw = payload.dump();
    mz_ulong dst_len = mz_compressBound(static_cast<mz_ulong>(raw.size()));
    std::vector<uint8_t> out(8 + dst_len);
    const uint64_t orig_sz = static_cast<uint64_t>(raw.size());
    std::memcpy(out.data(), &orig_sz, 8);
    if (mz_compress2(
            out.data() + 8,
            &dst_len,
            reinterpret_cast<const unsigned char*>(raw.data()),
            static_cast<mz_ulong>(raw.size()),
            MZ_DEFAULT_LEVEL) != MZ_OK) {
      return false;
    }
    out.resize(8 + dst_len);
    std::ofstream ofs(path_, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return ofs.good();
  }

  bool try_load(SwarmCheckpoint& out_ckpt) const {
    std::error_code ec;
    if (!std::filesystem::exists(path_, ec)) return false;
    const auto fsz = std::filesystem::file_size(path_, ec);
    if (ec || fsz <= 8 || fsz > (8ULL * 1024ULL * 1024ULL)) return false;
    std::ifstream ifs(path_, std::ios::binary);
    if (!ifs.is_open()) return false;
    std::vector<uint8_t> comp(static_cast<size_t>(fsz));
    ifs.read(reinterpret_cast<char*>(comp.data()), static_cast<std::streamsize>(comp.size()));
    uint64_t orig_sz = 0;
    std::memcpy(&orig_sz, comp.data(), 8);
    if (orig_sz == 0 || orig_sz > (16ULL * 1024ULL * 1024ULL)) return false;
    mz_ulong dst_len = static_cast<mz_ulong>(orig_sz);
    std::string raw(static_cast<size_t>(orig_sz), '\0');
    if (mz_uncompress(
            reinterpret_cast<unsigned char*>(raw.data()),
            &dst_len,
            comp.data() + 8,
            static_cast<mz_ulong>(comp.size() - 8)) != MZ_OK) {
      return false;
    }
    auto j = nlohmann::json::parse(raw, nullptr, false);
    if (j.is_discarded()) return false;
    out_ckpt.requestId = j.value("requestId", request_id_);
    out_ckpt.swarmMode = j.value("swarmMode", swarm_mode_);
    out_ckpt.stepIndex = j.value("stepIndex", 0);
    out_ckpt.scratchpadSnapshot = j.value("scratchpad", "");
    return true;
  }

 private:
  std::string request_id_;
  std::string swarm_mode_;
  std::string path_;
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
      is_blender_skill_exec_request(req) ||
      is_godot_cli_request(req) ||
      is_apk_build_request(req) ||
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

  const std::string short_session_key =
      req.activeBotName + "|" + (req.workspaceRoot.empty() ? req.harnessTab : req.workspaceRoot);

  // Automatic spoken memory extraction, contradiction archiving, & async SQLite persistence off TTFT path
  memory::MemoryRouter mem_router;
  const std::string mem_db_path = get_memory_db_path();
  auto user_mem = mem_router.route_user_utterance(req.prompt);
  if (user_mem.tier != memory::MemoryTier::ShortTermRam) {
    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        "MemoryRouter -> " + user_mem.tierLabel + " [" + user_mem.slotKey +
            (user_mem.isCorrection ? ", supersedes prior" : "") + "]: " + user_mem.extractedFact));
    std::thread([user_mem, soul, mem_db_path, bot = req.activeBotName, ws = req.workspaceRoot]() {
      memory::MemoryRouter async_router;
      async_router.persist_route(user_mem, mem_db_path, bot, ws);
      if (user_mem.tier == memory::MemoryTier::HippocampusZstd) {
        soul->save_callback_hook_lmdb(bot, user_mem.extractedFact);
      }
    }).detach();
  }

  // Avatar TTS / lilithNsfw / unrestrictedMode unlocks all 40 emotions & personalities; coding/build tabs lock in strictly
  const bool force_unrestricted = req.lilithNsfw || req.unrestrictedMode;
  const bool task_locked_in = is_coding_or_build_task;
  const bool avatar_unrestricted = (force_unrestricted || is_avatar_tab) && !task_locked_in;
  const bool banter_suppressed =
      task_locked_in || (!avatar_unrestricted && !force_unrestricted && (req.thermalThrottled || !req.gotchas.empty()));
  const bool effective_banter = avatar_unrestricted || force_unrestricted || (req.soulBanterEnabled && !banter_suppressed);
  const bool voice_avatar_mode = avatar_unrestricted || (req.mode == "Standard" && req.reasoningMode == "Fast" && !task_locked_in);
  const bool agentic_tools_enabled =
      !voice_avatar_mode && (req.reasoningMode == "Agentic" || req.reasoningMode == "Deep Think" || task_locked_in);
  const std::string soul_blend = soul->format_inja_blend(effective_banter, banter_suppressed);
  const std::string inside_joke = soul->load_callback_hook_lmdb(req.activeBotName);
  const std::string spoken_ack_mode =
      user_mem.ackPolicy == memory::SpokenAckPolicy::ExplicitCasualAck ? "EXPLICIT_CASUAL" : "SILENT_CAPTURE";

  emit_ndjson(uds::encode_dynamic_tab("Avatar Expression State", soul->format_avatar_state_json(effective_banter, banter_suppressed)));

  // Restore prior session from SQLite on restart, then run zero-cloud-cost rolling compaction if threshold exceeded
  memory::ShortTermMemoryBuffer::instance().load_session_from_sqlite(short_session_key, mem_db_path);

  auto extract_compact_digest = [](const std::string& prior_summary,
                                   const std::vector<memory::ShortTermTurn>& turns,
                                   const std::string& focus_hint) -> std::string {
    std::vector<std::string> bullets;
    if (!prior_summary.empty()) {
      std::string prior = prior_summary;
      if (prior.size() > 260) prior = prior.substr(0, 257) + "...";
      bullets.push_back(prior);
    }
    for (const auto& t : turns) {
      std::string line = t.content;
      std::replace(line.begin(), line.end(), '\n', ' ');
      while (!line.empty() && std::isspace(static_cast<unsigned char>(line.front()))) line.erase(line.begin());
      if (line.empty()) continue;
      if (line.size() > 120) line = line.substr(0, 117) + "...";
      bullets.push_back(std::string("- ") + (t.role == "assistant" ? "Assistant: " : "User: ") + line);
      if (bullets.size() >= 6) break;
    }
    std::string digest;
    if (!focus_hint.empty()) digest += "Focus: " + focus_hint + "\n";
    for (size_t i = 0; i < bullets.size(); ++i) {
      if (i > 0) digest += "\n";
      digest += bullets[i];
    }
    if (digest.size() > 720) digest = digest.substr(0, 717) + "...";
    return digest;
  };

  auto run_session_compaction = [&](size_t keep_recent_turns,
                                    size_t max_pop_turns,
                                    const std::string& focus_hint,
                                    bool& out_used_local_llm,
                                    size_t& out_promoted_lt) -> std::string {
    out_used_local_llm = false;
    out_promoted_lt = 0;
    const std::string prior_sum = memory::ShortTermMemoryBuffer::instance().session_summary(short_session_key);
    const auto aged_turns = memory::ShortTermMemoryBuffer::instance().pop_oldest_for_compaction(
        short_session_key, keep_recent_turns, max_pop_turns);
    if (aged_turns.empty()) return prior_sum;

    std::string sum_input;
    if (!focus_hint.empty()) sum_input += "Focus priority: " + focus_hint + "\n";
    if (!prior_sum.empty()) sum_input += "Previous summary:\n" + prior_sum + "\n";
    sum_input += "Turns to compact:\n";
    for (const auto& t : aged_turns) {
      std::string clipped = t.content.substr(0, 320);
      std::replace(clipped.begin(), clipped.end(), '\n', ' ');
      sum_input += (t.role == "assistant" ? "Assistant: " : "User: ") + clipped + "\n";
    }
    if (sum_input.size() > 2600) sum_input = sum_input.substr(0, 2600);

    std::string digest;
    if (ResidentRuntime::instance().try_summarize_local_offline(sum_input, req.thermalThrottled, digest)) {
      out_used_local_llm = true;
    } else {
      digest = extract_compact_digest(prior_sum, aged_turns, focus_hint);
    }

    if (!digest.empty()) {
      out_promoted_lt = mem_router.persist_compaction_digest(
          short_session_key, digest, aged_turns, mem_db_path, req.activeBotName, req.workspaceRoot);
      memory::ShortTermMemoryBuffer::instance().apply_compacted_summary(short_session_key, digest);
      memory::ShortTermMemoryBuffer::instance().save_session_to_sqlite(short_session_key, mem_db_path);
    }
    return digest;
  };

  const bool is_manual_compact = [&]() {
    std::string trimmed = req.prompt;
    while (!trimmed.empty() && std::isspace(static_cast<unsigned char>(trimmed.front()))) trimmed.erase(trimmed.begin());
    const std::string low = to_lower_copy(trimmed);
    return low == "/compact" || low.rfind("/compact ", 0) == 0 || low.rfind("/compact\n", 0) == 0;
  }();

  if (!is_manual_compact) {
    const size_t cur_turns = memory::ShortTermMemoryBuffer::instance().session_turn_count(short_session_key);
    const size_t cur_chars = memory::ShortTermMemoryBuffer::instance().session_chars(short_session_key);
    if (cur_turns > 10 || cur_chars > 3200) {
      const size_t keep_recent = (voice_avatar_mode && !task_locked_in) ? 4 : 6;
      bool used_local_llm = false;
      size_t lt_promoted = 0;
      const std::string digest = run_session_compaction(keep_recent, 8, "", used_local_llm, lt_promoted);
      if (!digest.empty()) {
        emit_ndjson(uds::encode_task_event(
            "TASK_HEARTBEAT",
            "Auto-Compactor: summarized aged turns -> Hippocampus (zstd) + Long-Term (" +
                std::to_string(lt_promoted) + " facts, " + (used_local_llm ? "local GGUF $0)" : "extractive $0)")));
      }
    }
  }

  std::string conversation_summary = memory::ShortTermMemoryBuffer::instance().session_summary(short_session_key);

  // Scoped SQLite FTS5 + sqlite-vec hybrid recall + short-term sliding turn window; skip heavy disk RAG on fast voice chat
  const auto short_history = memory::ShortTermMemoryBuffer::instance().recent_turns(
      short_session_key,
      voice_avatar_mode && !task_locked_in ? 6 : 10,
      voice_avatar_mode && !task_locked_in ? 2200 : 4000);

  uds::InferRequest enriched_req = req;
  for (const auto& recalled : mem_router.recall_relevant(
           req.prompt,
           mem_db_path,
           4,
           req.activeBotName,
           task_locked_in ? req.workspaceRoot : "")) {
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
  if (!voice_avatar_mode || task_locked_in) {
    for (const auto& sheet : maths::MathsEngine::instance().search_grimoire_domain(req.prompt, 2)) {
      enriched_req.ragSnippets.push_back("Grimoire Cheat Sheet: " + sheet);
    }
    const std::string tool_rag_path =
        resolve_staged_asset_path("rag/godot_blender_rag.jsonl", "/opt/lilith/rag/godot_blender_rag.jsonl");
    if (!tool_rag_path.empty()) {
      for (const auto& tool_doc : memory::query_tool_rag(req.prompt, tool_rag_path)) {
        enriched_req.ragSnippets.push_back(tool_doc);
      }
    }
    hydrate_blender_skills_lazy(enriched_req, emit_ndjson);
    if (!req.workspaceRoot.empty()) {
      for (const auto& proj_doc : memory::query_workspace_rag(req.workspaceRoot, req.prompt, 4)) {
        enriched_req.ragSnippets.push_back(proj_doc);
      }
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
        enriched_req.attachments.push_back(
            uds::Attachment{dump_res.screenshotPath, true, 0, "Harness pre-action screen capture"});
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
          enriched_req.attachments.push_back(
              uds::Attachment{act_res.screenshotPath, true, 0, "Harness post-action screen capture"});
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
  auto render_split_prompt = [&](const uds::InferRequest& target_req) {
    return directives.render_split_prompt(
        target_req,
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
        banter_suppressed,
        agentic_tools_enabled,
        conversation_summary);
  };
  const auto initial_split_prompt = render_split_prompt(enriched_req);
  const std::string& system_prompt = initial_split_prompt.staticSystem;
  const std::string& dynamic_context = initial_split_prompt.dynamicContext;
  soul->clear_barge_in();

  LoopBreaker breaker(req.loopBreakerMaxAttempts);
  TokenCoalescer coalescer(emit_ndjson, voice_avatar_mode);
  SwarmCheckpointer checkpointer(req.requestId, req.swarmMode);
  SwarmCheckpoint recovered_ckpt;
  if (checkpointer.try_load(recovered_ckpt) && recovered_ckpt.stepIndex > 0) {
    enriched_req.scratchpad += "\n[Resumed Checkpoint Step " + std::to_string(recovered_ckpt.stepIndex) + "]";
    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        "SwarmCheckpointer restored prior zlib snapshot step=" + std::to_string(recovered_ckpt.stepIndex)));
  }

  // RAII periodic keepalive emitting TASK_HEARTBEAT every 15s during long APK/Blender/GGUF operations
  struct HeartbeatKeepalive {
    std::atomic_bool done{false};
    std::thread th;
    HeartbeatKeepalive(const NdjsonEmitter& emit, std::string label) {
      th = std::thread([this, emit, label = std::move(label)]() {
        int ticks = 0;
        while (!done.load(std::memory_order_relaxed)) {
          for (int i = 0; i < 30 && !done.load(std::memory_order_relaxed); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
          }
          if (done.load(std::memory_order_relaxed)) break;
          emit(uds::encode_task_event("TASK_HEARTBEAT", label + " (keepalive " + std::to_string(++ticks * 15) + "s)"));
        }
      });
    }
    ~HeartbeatKeepalive() {
      done.store(true, std::memory_order_relaxed);
      if (th.joinable()) th.join();
    }
  };

  // Executes a Cordis Lua Proot tool with automatic GotchaInterceptor inspection + LoopBreaker mitigation retry
  auto run_lua_with_gotcha_retry = [&](const std::string& plugin_path,
                                       const std::string& cmd,
                                       const std::string& arg1,
                                       std::string arg2) -> std::string {
    HeartbeatKeepalive keepalive(emit_ndjson, "Running " + cmd);
    std::unique_lock<std::mutex> lua_lock;
    auto& lua_vm = ResidentRuntime::instance().acquire_lua_vm(
        [&emit_ndjson](const std::string& title, const std::string& schemaJson) {
          emit_ndjson(uds::encode_dynamic_tab(title, schemaJson));
        },
        lua_lock);
    lua_vm.set_workspace(req.workspaceRoot);
    lua_vm.hot_swap_plugin(plugin_path);

    std::string out = lua_vm.invoke_command(cmd, arg1, arg2);
    auto diag = memory::inspect_tool_failure(out, enriched_req.gotchas);
    if (diag.matched) {
      emit_ndjson(uds::encode_gotcha_record(
          diag.title, diag.signature, "Detected during " + cmd + " (" + arg1 + ")", diag.mitigation, diag.severity));
      if (breaker.record_attempt(cmd + ":" + diag.signature)) {
        std::string next_arg2 = arg2;
        if (cmd == "apk.build" && arg2 != "aapt2-direct") next_arg2 = "aapt2-direct";
        else if (cmd == "godot.run" && arg2 == "--export-pack") next_arg2 = "--check-only";
        else if (diag.title == "Proot Worker Socket Offline") std::this_thread::sleep_for(std::chrono::milliseconds(400));

        emit_ndjson(uds::encode_task_event(
            "TASK_HEARTBEAT",
            "Gotcha Auto-Retry [" + cmd + "] (" + diag.title + ") -> " + diag.mitigation));
        const std::string retry_out = lua_vm.invoke_command(cmd, arg1, next_arg2);
        auto retry_diag = memory::inspect_tool_failure(retry_out, enriched_req.gotchas);
        if (!retry_diag.matched) {
          return retry_out + "\n[Auto-Healed via Gotcha Guard: " + diag.mitigation + "]";
        }
        return retry_out + "\n[Gotcha Mitigation Hint: " + retry_diag.mitigation + "]";
      } else {
        out += "\n[LoopBreaker Halted Retry: " + diag.mitigation + "]";
      }
    }
    return out;
  };

  emit_ndjson(uds::encode_task_event("TASK_STARTED", req.requestId + " (" + req.mode + "/" + req.swarmMode + ")"));

  if (cancel_flag->load(std::memory_order_relaxed)) {
    soul->register_barge_in();
    soul->save_rapport_lmdb(req.activeBotName);
    emit_ndjson(uds::encode_task_failed("Cancelled before execution (barge-in recorded)"));
    return;
  }

  // Fast-Path Proot Terminal Execution (modelId == "proot-shell"): zero LLM RAM load, 20s timeout, seccomp net block
  if (req.modelId == "proot-shell") {
    std::string raw_cmd = req.prompt;
    if (raw_cmd.rfind("/proot", 0) == 0) {
      raw_cmd.erase(0, 6);
    }
    while (!raw_cmd.empty() && std::isspace(static_cast<unsigned char>(raw_cmd.front()))) raw_cmd.erase(raw_cmd.begin());

    bool net_blocked = false;
    static const RE2 kNetFlagRe(R"(^\[netBlocked=(true|false)\]\s*(.*)$)");
    std::string flag_val, stripped_cmd;
    if (RE2::FullMatch(raw_cmd, kNetFlagRe, &flag_val, &stripped_cmd)) {
      net_blocked = (flag_val == "true");
      raw_cmd = stripped_cmd;
    }

    if (raw_cmd.empty()) {
      emit_ndjson(uds::encode_task_failed("proot-shell received empty command"));
      return;
    }

    const std::string work_dir = !req.workspaceRoot.empty() ? req.workspaceRoot : get_app_data_root();
    std::string proot_bin = resolve_staged_asset_path("bin/proot", "/opt/lilith/bin/proot");
    if (proot_bin.empty()) {
      proot_bin = resolve_staged_asset_path("proot", "");
    }
    const std::string proot_rootfs = resolve_staged_asset_path("kali-arm64", "/opt/lilith/kali-arm64");

    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        "proot-shell executing in " + work_dir + (net_blocked ? " [seccomp AF_INET/AF_INET6 blocked]" : "")));

    int pipefd[2]{-1, -1};
    if (::pipe(pipefd) != 0) {
      emit_ndjson(uds::encode_task_failed("proot-shell pipe allocation failed"));
      return;
    }

    const pid_t pid = ::fork();
    if (pid == 0) {
      ::setpgid(0, 0);
      ::dup2(pipefd[1], STDOUT_FILENO);
      ::dup2(pipefd[1], STDERR_FILENO);
      ::close(pipefd[0]);
      ::close(pipefd[1]);
      if (!work_dir.empty()) (void)::chdir(work_dir.c_str());

      if (net_blocked) {
        scmp_filter_ctx ctx = seccomp_init(SCMP_ACT_ALLOW);
        if (ctx) {
          seccomp_rule_add(ctx, SCMP_ACT_ERRNO(EACCES), SCMP_SYS(socket), 1, SCMP_CMP(0, SCMP_CMP_EQ, AF_INET));
          seccomp_rule_add(ctx, SCMP_ACT_ERRNO(EACCES), SCMP_SYS(socket), 1, SCMP_CMP(0, SCMP_CMP_EQ, AF_INET6));
          (void)seccomp_load(ctx);
          seccomp_release(ctx);
        }
      }

      if (!proot_bin.empty() && !proot_rootfs.empty()) {
        ::execl(
            proot_bin.c_str(),
            proot_bin.c_str(),
            "-0",
            "-r",
            proot_rootfs.c_str(),
            "-b",
            "/dev",
            "-b",
            "/proc",
            "-b",
            work_dir.c_str(),
            "-w",
            work_dir.c_str(),
            "/bin/sh",
            "-c",
            raw_cmd.c_str(),
            static_cast<char*>(nullptr));
      } else {
        ::execl("/bin/sh", "sh", "-c", raw_cmd.c_str(), static_cast<char*>(nullptr));
        ::execl("/system/bin/sh", "sh", "-c", raw_cmd.c_str(), static_cast<char*>(nullptr));
      }
      ::_exit(127);
    }

    ::close(pipefd[1]);
    if (pid < 0) {
      ::close(pipefd[0]);
      emit_ndjson(uds::encode_task_failed("proot-shell fork failed"));
      return;
    }

    const int flags = ::fcntl(pipefd[0], F_GETFL, 0);
    if (flags >= 0) ::fcntl(pipefd[0], F_SETFL, flags | O_NONBLOCK);

    const auto start_tp = std::chrono::steady_clock::now();
    bool timed_out = false;
    bool cancelled = false;
    bool child_exited = false;
    int exit_status = 0;
    std::array<char, 2048> buf{};

    while (true) {
      if (cancel_flag->load(std::memory_order_relaxed)) {
        cancelled = true;
        ::kill(-pid, SIGKILL);
        break;
      }
      const auto elapsed_ms =
          std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start_tp).count();
      if (elapsed_ms >= 20000) {
        timed_out = true;
        ::kill(-pid, SIGKILL);
        break;
      }

      pollfd pfd{pipefd[0], POLLIN, 0};
      const int pr = ::poll(&pfd, 1, 100);
      if (pr > 0 && (pfd.revents & (POLLIN | POLLHUP))) {
        const ssize_t nread = ::read(pipefd[0], buf.data(), buf.size());
        if (nread > 0) {
          emit_ndjson(uds::encode_token_delta(std::string(buf.data(), static_cast<size_t>(nread))));
        } else if (nread == 0) {
          break;
        }
      }
      if (!child_exited && ::waitpid(pid, &exit_status, WNOHANG) > 0) {
        child_exited = true;
        while (true) {
          const ssize_t tail = ::read(pipefd[0], buf.data(), buf.size());
          if (tail <= 0) break;
          emit_ndjson(uds::encode_token_delta(std::string(buf.data(), static_cast<size_t>(tail))));
        }
        break;
      }
    }
    ::close(pipefd[0]);
    if (!child_exited) (void)::waitpid(pid, &exit_status, 0);

    if (cancelled) {
      emit_ndjson(uds::encode_task_failed("proot-shell cancelled"));
      return;
    }
    if (timed_out) {
      emit_ndjson(uds::encode_token_delta("\n[proot-shell timeout after 20s]\n"));
      emit_ndjson(uds::encode_task_failed("proot-shell exceeded 20s timeout"));
      return;
    }
    const int code = WIFEXITED(exit_status) ? WEXITSTATUS(exit_status) : 1;
    if (code != 0) {
      emit_ndjson(uds::encode_token_delta("\n[exit " + std::to_string(code) + "]\n"));
    }
    emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId + " (proot-shell exit=" + std::to_string(code) + ")"));
    return;
  }

  // Manual /compact Fast-Path (0 cloud tokens burned; flushes aged turns into Hippocampus + Long-Term SQLite)
  if (is_manual_compact) {
    std::string focus_hint = req.prompt;
    while (!focus_hint.empty() && std::isspace(static_cast<unsigned char>(focus_hint.front()))) focus_hint.erase(focus_hint.begin());
    if (focus_hint.size() >= 8) focus_hint.erase(0, 8);
    while (!focus_hint.empty() && std::isspace(static_cast<unsigned char>(focus_hint.front()))) focus_hint.erase(focus_hint.begin());

    const size_t before_turns = memory::ShortTermMemoryBuffer::instance().session_turn_count(short_session_key);
    const size_t keep_recent = before_turns > 4 ? 4 : (before_turns > 2 ? 2 : 0);
    bool used_local_llm = false;
    size_t lt_promoted = 0;
    const std::string digest = run_session_compaction(keep_recent, 24, focus_hint, used_local_llm, lt_promoted);
    const size_t after_turns = memory::ShortTermMemoryBuffer::instance().session_turn_count(short_session_key);

    if (digest.empty()) {
      coalescer.push("[Memory Compactor] Session already compact (" + std::to_string(after_turns) + " active turns in RAM).\n");
    } else {
      emit_ndjson(uds::encode_task_event(
          "TASK_HEARTBEAT",
          "Manual /compact persisted Hippocampus (zstd) + " + std::to_string(lt_promoted) + " Long-Term fact(s) ($0 cloud cost)"));
      coalescer.push(
          std::string("[Memory Compactor · ") + (used_local_llm ? "Local Offline GGUF" : "Offline Extractive") +
          " · $0 Cloud Tokens]\n" +
          "Archived " + std::to_string(before_turns > after_turns ? before_turns - after_turns : 0) +
          " turn(s) -> Hippocampus (zstd + FTS) + " + std::to_string(lt_promoted) +
          " Long-Term SQLite fact(s). Retained " + std::to_string(after_turns) + " recent turn(s).\n\n" +
          "[Conversation Summary So Far]\n" + digest + "\n");
    }
    soul->save_rapport_lmdb(req.activeBotName);
    coalescer.flush();
    emit_ndjson(uds::encode_scratchpad_update(req.scratchpad + "\n- Compacted session " + short_session_key));
    emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId + " (compact)"));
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
    emit_ndjson(uds::encode_scratchpad_update(enriched_req.scratchpad + "\n- Completed ImageGen " + req.requestId));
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

    const std::string out = run_lua_with_gotcha_retry("plugins/blender_avatar_wrapper.lua", "blender.autorig", avatar_path, out_glb);
    if (std::filesystem::exists(out_glb)) ::chmod(out_glb.c_str(), 0644);
    coalescer.push("[Blender Avatar Rig] " + avatar_path + " -> " + out_glb + "\n" + out + "\n");

    soul->save_rapport_lmdb(req.activeBotName);
    coalescer.flush();
    emit_ndjson(uds::encode_scratchpad_update(enriched_req.scratchpad + "\n- Completed Blender Auto-Rig " + req.requestId));
    emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId));
    return;
  }

  // On-demand EL4CTEO/blender-skills one-shot headless execution (no live MCP daemon in RAM)
  if (is_blender_skill_exec_request(req)) {
    ResidentRuntime::instance().unload_llm_for_heavy_task();
    const auto matched_slugs = detect_blender_skill_slugs(req);
    const std::string skill_slug = matched_slugs.empty() ? std::string("blender-asset-qa") : matched_slugs.front();
    std::string model_path = ResidentRuntime::resolve_avatar_model_path(req.prompt);
    if (model_path.empty()) model_path = req.workspaceRoot.empty() ? std::string("/workspace/model.glb") : (req.workspaceRoot + "/model.glb");

    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        "Blender Skill (Headless · LLM unloaded for LMK safety): " + skill_slug + " -> " + model_path));

    const std::string out = run_lua_with_gotcha_retry("plugins/blender_skills_wrapper.lua", "blender.skill", skill_slug, model_path);
    coalescer.push("[Blender Skill · " + skill_slug + "]\n" + out + "\n");
    if (!req.workspaceRoot.empty()) emit_ndjson(uds::encode_workspace_refresh());

    soul->save_rapport_lmdb(req.activeBotName);
    coalescer.flush();
    emit_ndjson(uds::encode_scratchpad_update(enriched_req.scratchpad + "\n- Executed Blender skill " + skill_slug));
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

    emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Godot 4 Headless CLI -> " + mode_flag + " (" + project_dir + ")"));
    const std::string out = run_lua_with_gotcha_retry("plugins/godot_cli_wrapper.lua", "godot.run", project_dir, mode_flag);
    coalescer.push("[Godot 4 CLI " + mode_flag + "]\n" + out + "\n");
    if (!req.workspaceRoot.empty()) emit_ndjson(uds::encode_workspace_refresh());

    soul->save_rapport_lmdb(req.activeBotName);
    coalescer.flush();
    emit_ndjson(uds::encode_scratchpad_update(enriched_req.scratchpad + "\n- Completed Godot CLI " + req.requestId));
    emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId));
    return;
  }

  // 100% Offline On-Device APK Compilation (Gradle --offline or direct AAPT2 -> javac/kotlinc -> d8 -> zipalign -> apksigner)
  if (is_apk_build_request(req)) {
    ResidentRuntime::instance().unload_llm_for_heavy_task();
    const std::string project_dir =
        req.workspaceRoot.empty() ? std::string("/workspace/android_app") : req.workspaceRoot;
    std::string build_mode = "auto";
    if (lower_prompt.find("aapt2") != std::string::npos || lower_prompt.find("direct") != std::string::npos) {
      build_mode = "aapt2-direct";
    } else if (lower_prompt.find("gradle") != std::string::npos) {
      build_mode = "gradle-offline";
    }

    emit_ndjson(uds::encode_task_event(
        "TASK_HEARTBEAT",
        "Offline APK Builder: unloaded resident LLM for LMK safety · compiling " + project_dir + " (" + build_mode + ")"));

    const std::string out = run_lua_with_gotcha_retry("plugins/apk_builder_wrapper.lua", "apk.build", project_dir, build_mode);
    coalescer.push("[Offline APK Compiler]\n" + out + "\n");

    const size_t apk_pos = out.find("APK_OK path=");
    if (apk_pos != std::string::npos) {
      size_t p_start = apk_pos + 12;
      size_t p_end = out.find(' ', p_start);
      const std::string apk_path = (p_end == std::string::npos) ? out.substr(p_start) : out.substr(p_start, p_end - p_start);
      const auto elf_chk = maths::MathsEngine::instance().scan_blob_entropy(apk_path);
      if (elf_chk.ok) coalescer.push("[APK Integrity] " + elf_chk.latexOrSummary + "\n");
    }
    if (!req.workspaceRoot.empty()) emit_ndjson(uds::encode_workspace_refresh());

    soul->save_rapport_lmdb(req.activeBotName);
    coalescer.flush();
    emit_ndjson(uds::encode_scratchpad_update(enriched_req.scratchpad + "\n- Completed Offline APK Compile " + req.requestId));
    emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId));
    return;
  }

  // Universal Offline File Converter (Native C++ <20ms stb_image/dr_wav/miniz/CSV-JSON first, Proot fallback second)
  {
    std::string conv_src, conv_dst;
    if (parse_file_convert_prompt(req.prompt, conv_src, conv_dst)) {
      if (!req.workspaceRoot.empty() && !conv_src.empty() && conv_src[0] != '/') {
        const std::string safe_src = resolve_safe_workspace_path(req.workspaceRoot, conv_src);
        if (!safe_src.empty()) conv_src = safe_src;
      }
      if (!req.workspaceRoot.empty() && !conv_dst.empty() && conv_dst[0] != '/' &&
          conv_dst.find('/') != std::string::npos) {
        const std::string safe_dst = resolve_safe_workspace_path(req.workspaceRoot, conv_dst);
        if (!safe_dst.empty()) conv_dst = safe_dst;
      }

      const auto native_res = maths::MathsEngine::instance().convert_file(conv_src, conv_dst);
      if (native_res.ok) {
        coalescer.push("[File Converter · Native C++] " + native_res.latexOrSummary + "\n");
      } else {
        emit_ndjson(uds::encode_task_event(
            "TASK_HEARTBEAT",
            "File Converter: delegating " + conv_src + " -> " + conv_dst + " to Proot converter"));
        const std::string out = run_lua_with_gotcha_retry("plugins/file_converter_wrapper.lua", "file.convert", conv_src, conv_dst);
        coalescer.push("[File Converter · Proot] " + out + "\n");
      }
      if (!req.workspaceRoot.empty()) emit_ndjson(uds::encode_workspace_refresh());
      soul->save_rapport_lmdb(req.activeBotName);
      coalescer.flush();
      emit_ndjson(uds::encode_scratchpad_update(enriched_req.scratchpad + "\n- Converted " + conv_src + " -> " + conv_dst));
      emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId));
      return;
    }
  }

  std::string final_scratchpad = enriched_req.scratchpad;

  // Reuse resident CordisLuaVm across REA / Craft turns; Standard chat/voice skips LuaJIT completely.
  if (req.mode == "REA" || req.mode == "Craft") {
    if (req.mode == "REA") {
      const std::string rea_target = find_rea_target_in_workspace(req.workspaceRoot);
      emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Dispatching morluto/rea inside workspace -> " + rea_target));
      const std::string out = run_lua_with_gotcha_retry("plugins/rea_wrapper.lua", "rea.analyze", rea_target, "cfg-decompile");
      coalescer.push(out + "\n");
      if (!req.workspaceRoot.empty()) emit_ndjson(uds::encode_workspace_refresh());
    } else {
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
      const std::string out = run_lua_with_gotcha_retry("plugins/craft_anything_wrapper.lua", "craft.run", req.prompt, "true");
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
    const int tts_speaker_id = resolve_kokoro_speaker_id(req.ttsSpeakerId, req.voiceGender);
    VoiceClauseStreamer clause_tts(emit_ndjson, *soul, effective_banter, banter_suppressed, req.requestId, cancel_flag, tts_speaker_id);
    std::string model_reply;
    std::string active_scratchpad = enriched_req.scratchpad;

    auto run_local_llama_turn = [&](const std::string& local_model_id,
                                    const std::string& turn_prompt,
                                    const std::vector<memory::ShortTermTurn>& turn_history,
                                    bool stream_to_client,
                                    int step_idx,
                                    std::string& out_reply) -> bool {
      out_reply.clear();
      llama_model_params verifier_params = llama_model_default_params();
      verifier_params.use_mmap = true;
      verifier_params.use_mlock = false;
#if defined(LILITH_ENABLE_VULKAN) || defined(LILITH_ENABLE_OPENCL)
      verifier_params.n_gpu_layers = req.thermalThrottled ? 0 : 99;
#endif

      // Lock decode & batch threads strictly to the 4 pinned cores (4-7 Big or 0-3 LITTLE)
      llama_context_params ctx_params = llama_context_default_params();
      ctx_params.n_ctx = 4096;
      ctx_params.n_threads = 4;
      ctx_params.n_threads_batch = 4;
      ctx_params.n_batch = 512;
      ctx_params.n_ubatch = 256;
      ctx_params.type_k = GGML_TYPE_Q8_0;
      ctx_params.type_v = GGML_TYPE_Q8_0;
      ctx_params.flash_attn = true;

      llama_model* model = nullptr;
      llama_context* ctx = nullptr;
      std::string mmproj_path;
      std::unique_lock<std::mutex> llama_lock;
      if (!ResidentRuntime::instance().ensure_llama_ready(local_model_id, verifier_params, ctx_params, model, ctx, mmproj_path, llama_lock)) {
        out_reply = "Speculative 0.5B(mlock)+3B(mmap) Q8_0 KV ready for " + local_model_id +
                    " (scanning /Download/Ai offline models & models/" +
                    (mmproj_path.empty() ? "" : ", mmproj paired") + ").";
        if (stream_to_client) {
          if (voice_avatar_mode) clause_tts.push_token(out_reply);
          coalescer.push(out_reply + "\n");
        }
        return false;
      }

      if (!mmproj_path.empty()) {
        emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Vision projector paired -> " + mmproj_path));
      }

      llama_model* draft_model = nullptr;
      llama_context* draft_ctx = nullptr;
      const bool speculative_active = ResidentRuntime::instance().ensure_draft_ready(
          local_model_id, req.thermalThrottled, verifier_params, ctx_params, draft_model, draft_ctx);

      const llama_vocab* vocab = llama_model_get_vocab(model);
      const int max_tokens = voice_avatar_mode ? 96 : 384;
      const size_t safe_prompt_budget =
          ctx_params.n_ctx > static_cast<uint32_t>(max_tokens + 48) ? static_cast<size_t>(ctx_params.n_ctx - max_tokens - 48) : 512;
      const size_t threshold_70pct = (safe_prompt_budget * 70) / 100;

      // Prompt / KV Context Overflow Compaction Guard (>70% n_ctx folds dropped turns into persistent digest)
      uds::InferRequest budgeted_req = enriched_req;
      budgeted_req.scratchpad = active_scratchpad;
      std::vector<memory::ShortTermTurn> compacted_history = turn_history;
      std::vector<memory::ShortTermTurn> dropped_turns;
      std::string budgeted_user_prompt = turn_prompt;
      auto split_ctx = render_split_prompt(budgeted_req);
      std::string active_sys_prompt = split_ctx.staticSystem;
      auto compose_local_user_turn = [&](const std::string& dyn_ctx, const std::string& raw_turn) {
        return dyn_ctx.empty() ? raw_turn : ("<turn_context>\n" + dyn_ctx + "</turn_context>\n\n" + raw_turn);
      };
      std::string formatted_prompt = format_chat_prompt_with_template(
          model, active_sys_prompt, compacted_history, compose_local_user_turn(split_ctx.dynamicContext, budgeted_user_prompt));

      auto tokenize_prompt = [&](const std::string& txt, std::vector<llama_token>& toks) {
        toks.resize(txt.size() + 16);
        int n = llama_tokenize(
            vocab, txt.data(), static_cast<int32_t>(txt.size()), toks.data(), static_cast<int32_t>(toks.size()), true, true);
        if (n > 0) toks.resize(static_cast<size_t>(n));
        else toks.clear();
      };

      std::vector<llama_token> prompt_tokens;
      tokenize_prompt(formatted_prompt, prompt_tokens);
      bool compacted = false;
      while ((prompt_tokens.size() > safe_prompt_budget && compacted_history.size() > 1) ||
             (prompt_tokens.size() > threshold_70pct && compacted_history.size() > 6)) {
        dropped_turns.push_back(std::move(compacted_history.front()));
        compacted_history.erase(compacted_history.begin());
        formatted_prompt = format_chat_prompt_with_template(
            model, active_sys_prompt, compacted_history, compose_local_user_turn(split_ctx.dynamicContext, budgeted_user_prompt));
        tokenize_prompt(formatted_prompt, prompt_tokens);
        compacted = true;
      }
      if (!dropped_turns.empty()) {
        const std::string folded_digest = extract_compact_digest(conversation_summary, dropped_turns, "");
        if (!folded_digest.empty()) {
          conversation_summary = folded_digest;
          memory::ShortTermMemoryBuffer::instance().apply_compacted_summary(short_session_key, folded_digest);
          split_ctx = render_split_prompt(budgeted_req);
          active_sys_prompt = split_ctx.staticSystem;
          formatted_prompt = format_chat_prompt_with_template(
              model, active_sys_prompt, compacted_history, compose_local_user_turn(split_ctx.dynamicContext, budgeted_user_prompt));
          tokenize_prompt(formatted_prompt, prompt_tokens);
          std::thread([short_session_key, folded_digest, dropped_turns, mem_db_path, bot = req.activeBotName, ws = req.workspaceRoot]() {
            memory::MemoryRouter async_router;
            (void)async_router.persist_compaction_digest(short_session_key, folded_digest, dropped_turns, mem_db_path, bot, ws);
            memory::ShortTermMemoryBuffer::instance().save_session_to_sqlite(short_session_key, mem_db_path);
          }).detach();
        }
      }
      while (prompt_tokens.size() > safe_prompt_budget && budgeted_req.ragSnippets.size() > 1) {
        budgeted_req.ragSnippets.pop_back();
        split_ctx = render_split_prompt(budgeted_req);
        active_sys_prompt = split_ctx.staticSystem;
        formatted_prompt = format_chat_prompt_with_template(
            model, active_sys_prompt, compacted_history, compose_local_user_turn(split_ctx.dynamicContext, budgeted_user_prompt));
        tokenize_prompt(formatted_prompt, prompt_tokens);
        compacted = true;
      }
      if (prompt_tokens.size() > safe_prompt_budget && budgeted_user_prompt.size() > 1024) {
        budgeted_user_prompt = budgeted_user_prompt.substr(0, 512) + "\n...[trimmed for n_ctx]...\n" +
                               budgeted_user_prompt.substr(budgeted_user_prompt.size() - 512);
        formatted_prompt = format_chat_prompt_with_template(
            model, active_sys_prompt, compacted_history, compose_local_user_turn(split_ctx.dynamicContext, budgeted_user_prompt));
        tokenize_prompt(formatted_prompt, prompt_tokens);
        compacted = true;
      }
      if (compacted) {
        emit_ndjson(uds::encode_task_event(
            "TASK_HEARTBEAT",
            "Context Guard compacted prompt -> " + std::to_string(prompt_tokens.size()) + " tok (budget " +
                std::to_string(safe_prompt_budget) + ")"));
      }
      if (prompt_tokens.empty()) return false;

      // Offline Multimodal libmtmd image encoding + chunk prefill
      bool vision_prefilled = false;
      llama_pos ctx_pos = static_cast<llama_pos>(prompt_tokens.size());
#if defined(LILITH_HAS_MTMD_HEADER) && defined(LILITH_HAS_STB_IMAGE) && defined(LILITH_HAS_MTMD_HELPER)
      if (!mmproj_path.empty()) {
        std::vector<const mtmd_bitmap*> bitmaps;
        std::vector<unsigned char*> pixel_ptrs;
        for (const auto& att : budgeted_req.attachments) {
          if (!att.isImage || bitmaps.size() >= 2) continue;
          if (!std::filesystem::exists(att.displayName)) continue;
          int img_w = 0, img_h = 0, img_c = 0;
          unsigned char* pixels = stbi_load(att.displayName.c_str(), &img_w, &img_h, &img_c, 3);
          if (!pixels) continue;
          pixel_ptrs.push_back(pixels);
          if (mtmd_bitmap* bmp = mtmd_bitmap_init(static_cast<uint32_t>(img_w), static_cast<uint32_t>(img_h), pixels)) {
            bitmaps.push_back(bmp);
            emit_ndjson(uds::encode_task_event(
                "TASK_HEARTBEAT",
                "mtmd prepared frame (" + std::to_string(img_w) + "x" + std::to_string(img_h) + ")"));
          }
        }
        if (!bitmaps.empty()) {
          mtmd_context_params mctx_params = mtmd_context_params_default();
          mctx_params.use_gpu = !req.thermalThrottled;
          if (mtmd_context* mctx = mtmd_init_from_file(mmproj_path.c_str(), model, mctx_params)) {
            std::string media_prefix;
            const char* marker = mtmd_default_marker();
            for (size_t i = 0; i < bitmaps.size(); ++i) {
              media_prefix += (marker ? marker : "<__media__>");
              media_prefix += "\n";
            }
            const std::string mtmd_prompt = media_prefix + formatted_prompt;
            mtmd_input_text inp_txt{};
            inp_txt.text = mtmd_prompt.c_str();
            inp_txt.add_special = true;
            inp_txt.parse_special = true;
            auto set_text_len_if_present = [](auto& txt, size_t len) {
              if constexpr (requires { txt.text_len; }) {
                txt.text_len = len;
              }
            };
            set_text_len_if_present(inp_txt, mtmd_prompt.size());
            mtmd_input_chunks* chunks = mtmd_input_chunks_init();
            if (chunks && mtmd_tokenize(mctx, chunks, &inp_txt, bitmaps.data(), bitmaps.size()) == 0) {
              llama_memory_clear(llama_get_memory(ctx), true);
              llama_pos n_past = 0;
              if (mtmd_helper_eval_chunks(mctx, ctx, chunks, 0, 0, ctx_params.n_batch, true, &n_past) == 0 && n_past > 0) {
                vision_prefilled = true;
                ctx_pos = n_past;
                ResidentRuntime::instance().set_cached_prompt_tokens({});
                emit_ndjson(uds::encode_task_event(
                    "TASK_HEARTBEAT",
                    "mtmd injected " + std::to_string(bitmaps.size()) + " vision frame(s) -> n_past=" + std::to_string(n_past)));
              }
            }
            if (chunks) mtmd_input_chunks_free(chunks);
            mtmd_free(mctx);
          }
          for (const mtmd_bitmap* bmp : bitmaps) mtmd_bitmap_free(const_cast<mtmd_bitmap*>(bmp));
          for (unsigned char* px : pixel_ptrs) stbi_image_free(px);
        }
      }
#endif

      const bool in_ram_kv_hit = ResidentRuntime::instance().check_and_update_prefix_kv(local_model_id, active_sys_prompt);
      PrefixKvCache kv_cache;
      const std::string prefix_file = kv_cache.cache_path_for(local_model_id, active_sys_prompt);

      if (!vision_prefilled) {
        const auto& prev_ram_tokens = ResidentRuntime::instance().cached_prompt_tokens();
        size_t ram_lcp = 0;
        while (ram_lcp < prev_ram_tokens.size() && ram_lcp < prompt_tokens.size() &&
               prev_ram_tokens[ram_lcp] == prompt_tokens[ram_lcp]) {
          ++ram_lcp;
        }

        size_t eval_offset = 0;
        bool disk_kv_hit = false;
        if (ram_lcp >= 16 && ram_lcp < prompt_tokens.size()) {
          llama_memory_seq_rm(llama_get_memory(ctx), 0, static_cast<llama_pos>(ram_lcp), -1);
          eval_offset = ram_lcp;
        } else {
          std::vector<llama_token> disk_prefix_tokens;
          disk_kv_hit = kv_cache.try_load_prefix(ctx, prefix_file, disk_prefix_tokens);
          if (disk_kv_hit && disk_prefix_tokens.size() < prompt_tokens.size() &&
              std::equal(disk_prefix_tokens.begin(), disk_prefix_tokens.end(), prompt_tokens.begin())) {
            eval_offset = disk_prefix_tokens.size();
          } else {
            llama_memory_clear(llama_get_memory(ctx), true);
          }
        }

        emit_ndjson(uds::encode_task_event(
            "TASK_HEARTBEAT",
            std::string("Checkpoint ") + std::to_string(step_idx) +
                (ram_lcp >= 16 ? (" · KV=RAM_LCP(" + std::to_string(ram_lcp) + " tok skipped)")
                               : (disk_kv_hit ? " · KV=DISK_HIT" : (in_ram_kv_hit ? " · KV=RAM_REUSE" : " · KV=PREFIX_MISS"))) +
                (speculative_active && !vision_prefilled ? " · Speculative=Batched0.5B(K=4)" : " · SingleDecode")));

        if (eval_offset < prompt_tokens.size()) {
          if (llama_decode(ctx, llama_batch_get_one(
                  prompt_tokens.data() + eval_offset,
                  static_cast<int32_t>(prompt_tokens.size() - eval_offset))) != 0) {
            return false;
          }
        }
        ResidentRuntime::instance().set_cached_prompt_tokens(prompt_tokens);
        if (ram_lcp < 16 && !disk_kv_hit) {
          const size_t save_len = std::min<size_t>(prompt_tokens.size(), 1024);
          std::vector<llama_token> prefix_slice(prompt_tokens.begin(), prompt_tokens.begin() + static_cast<std::ptrdiff_t>(save_len));
          kv_cache.save_prefix(ctx, prefix_file, prefix_slice);
        }
      }

      auto sparams = llama_sampler_chain_default_params();
      llama_sampler* sampler = llama_sampler_chain_init(sparams);
      if (llama_sampler* gbnf = make_tool_json_grammar_sampler(vocab, turn_prompt)) {
        llama_sampler_chain_add(sampler, gbnf);
      }
      llama_sampler_chain_add(sampler, llama_sampler_init_top_k(40));
      llama_sampler_chain_add(sampler, llama_sampler_init_min_p(0.05f, 1));
      llama_sampler_chain_add(sampler, llama_sampler_init_top_p(0.92f, 1));
      llama_sampler_chain_add(sampler, llama_sampler_init_temp(voice_avatar_mode ? 0.72f : 0.45f));
      llama_sampler_chain_add(sampler, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

      const bool use_speculative = speculative_active && !vision_prefilled && draft_ctx != nullptr;
      llama_sampler* draft_sampler = nullptr;
      if (use_speculative) {
        const auto& prev_draft = ResidentRuntime::instance().cached_draft_tokens();
        size_t draft_lcp = 0;
        while (draft_lcp < prev_draft.size() && draft_lcp < prompt_tokens.size() &&
               prev_draft[draft_lcp] == prompt_tokens[draft_lcp]) {
          ++draft_lcp;
        }
        size_t draft_off = 0;
        if (draft_lcp >= 16 && draft_lcp < prompt_tokens.size()) {
          llama_memory_seq_rm(llama_get_memory(draft_ctx), 0, static_cast<llama_pos>(draft_lcp), -1);
          draft_off = draft_lcp;
        } else {
          llama_memory_clear(llama_get_memory(draft_ctx), true);
        }
        if (draft_off < prompt_tokens.size()) {
          llama_decode(draft_ctx, llama_batch_get_one(
              prompt_tokens.data() + draft_off,
              static_cast<int32_t>(prompt_tokens.size() - draft_off)));
        }
        ResidentRuntime::instance().set_cached_draft_tokens(prompt_tokens);
        auto dparams = llama_sampler_chain_default_params();
        draft_sampler = llama_sampler_chain_init(dparams);
        llama_sampler_chain_add(draft_sampler, llama_sampler_init_greedy());
      }

      auto emit_tok_piece = [&](llama_token t) {
        char piece_buf[128];
        const int piece_len = llama_token_to_piece(vocab, t, piece_buf, sizeof(piece_buf), 0, true);
        if (piece_len > 0) {
          std::string piece(piece_buf, static_cast<size_t>(piece_len));
          out_reply += piece;
          if (stream_to_client) {
            if (voice_avatar_mode) clause_tts.push_token(piece);
            coalescer.push(piece);
          }
        }
      };

      constexpr int kDraftK = 4;
      llama_batch spec_batch = llama_batch_init(kDraftK, 0, 1);
      llama_pos draft_pos = static_cast<llama_pos>(prompt_tokens.size());

      int generated = 0;
      while (generated < max_tokens && static_cast<uint32_t>(ctx_pos) < ctx_params.n_ctx) {
        if (cancel_flag->load(std::memory_order_relaxed)) break;

        if (use_speculative && draft_sampler && (max_tokens - generated) >= kDraftK) {
          std::vector<llama_token> draft_toks;
          draft_toks.reserve(kDraftK);
          for (int k = 0; k < kDraftK; ++k) {
            llama_token dt = llama_sampler_sample(draft_sampler, draft_ctx, -1);
            if (llama_vocab_is_eog(vocab, dt)) break;
            draft_toks.push_back(dt);
            if (llama_decode(draft_ctx, llama_batch_get_one(&dt, 1)) != 0) break;
          }

          llama_token v0 = llama_sampler_sample(sampler, ctx, -1);
          if (llama_vocab_is_eog(vocab, v0)) break;
          emit_tok_piece(v0);
          ++generated;

          if (draft_toks.empty() || v0 != draft_toks[0] || draft_toks.size() == 1) {
            if (llama_decode(ctx, llama_batch_get_one(&v0, 1)) != 0) break;
            ++ctx_pos;
            llama_memory_seq_rm(llama_get_memory(draft_ctx), 0, draft_pos, -1);
            if (llama_decode(draft_ctx, llama_batch_get_one(&v0, 1)) != 0) break;
            ++draft_pos;
            continue;
          }

          const int32_t m = static_cast<int32_t>(draft_toks.size());
          spec_batch.n_tokens = m;
          for (int32_t k = 0; k < m; ++k) {
            spec_batch.token[k] = draft_toks[static_cast<size_t>(k)];
            spec_batch.pos[k] = ctx_pos + k;
            spec_batch.n_seq_id[k] = 1;
            spec_batch.seq_id[k][0] = 0;
            spec_batch.logits[k] = 1;
          }
          if (llama_decode(ctx, spec_batch) != 0) break;

          bool mismatch = false;
          bool hit_eog = false;
          for (int32_t k = 0; k < m - 1 && generated < max_tokens; ++k) {
            llama_token vk = llama_sampler_sample(sampler, ctx, k);
            if (llama_vocab_is_eog(vocab, vk)) {
              hit_eog = true;
              break;
            }
            emit_tok_piece(vk);
            ++generated;
            if (vk != draft_toks[static_cast<size_t>(k + 1)]) {
              const llama_pos keep_end = ctx_pos + k + 1;
              llama_memory_seq_rm(llama_get_memory(ctx), 0, keep_end, -1);
              if (llama_decode(ctx, llama_batch_get_one(&vk, 1)) != 0) {
                hit_eog = true;
                break;
              }
              ctx_pos = keep_end + 1;

              const llama_pos draft_keep_end = draft_pos + k + 1;
              llama_memory_seq_rm(llama_get_memory(draft_ctx), 0, draft_keep_end, -1);
              if (llama_decode(draft_ctx, llama_batch_get_one(&vk, 1)) != 0) {
                hit_eog = true;
                break;
              }
              draft_pos = draft_keep_end + 1;
              mismatch = true;
              break;
            }
          }
          if (hit_eog || generated >= max_tokens) break;
          if (!mismatch) {
            ctx_pos += m;
            draft_pos += m;
            llama_token bonus = llama_sampler_sample(sampler, ctx, m - 1);
            if (llama_vocab_is_eog(vocab, bonus)) break;
            emit_tok_piece(bonus);
            ++generated;
            if (llama_decode(ctx, llama_batch_get_one(&bonus, 1)) != 0) break;
            ++ctx_pos;
            if (llama_decode(draft_ctx, llama_batch_get_one(&bonus, 1)) != 0) break;
            ++draft_pos;
          }
          continue;
        }

        llama_token tok = llama_sampler_sample(sampler, ctx, -1);
        if (llama_vocab_is_eog(vocab, tok)) break;
        emit_tok_piece(tok);
        ++generated;
        if (llama_decode(ctx, llama_batch_get_one(&tok, 1)) != 0) break;
        ++ctx_pos;
      }
      llama_batch_free(spec_batch);
      if (draft_sampler) llama_sampler_free(draft_sampler);
      llama_sampler_free(sampler);
      if (stream_to_client && !out_reply.empty()) {
        coalescer.push("\n");
      }
      return true;
    };

    auto run_unified_turn = [&](const std::string& turn_prompt,
                                const std::vector<memory::ShortTermTurn>& turn_history,
                                bool stream_to_client,
                                int step_idx,
                                std::string& out_reply) -> bool {
      std::string effective_model_id = req.modelId;
      const OnlineProvider online_provider = classify_online_provider(req.modelId);
      if (online_provider != OnlineProvider::None) {
        const char* alias = provider_vault_alias(online_provider);
        emit_ndjson(uds::encode_task_event(
            "TASK_HEARTBEAT",
            std::string("Online Router -> ") + provider_label(online_provider) +
                " (" + strip_provider_prefix(req.modelId) + ") · requesting Blind Vault " + alias));
        const auto secret = lookup_vault ? lookup_vault(alias) : uds::VaultSecretResponse{};
        if (secret.found && !secret.secret.empty()) {
          std::string online_err;
          uds::InferRequest step_req = enriched_req;
          step_req.scratchpad = active_scratchpad;
          const auto step_split = render_split_prompt(step_req);
          int cached_tokens = 0;
          if (stream_online_llm_sse(
                  online_provider,
                  step_req,
                  step_split.staticSystem,
                  step_split.dynamicContext,
                  turn_history,
                  turn_prompt,
                  secret.secret,
                  cancel_flag,
                  voice_avatar_mode,
                  stream_to_client,
                  coalescer,
                  clause_tts,
                  out_reply,
                  online_err,
                  &cached_tokens)) {
            if (cached_tokens > 0) {
              emit_ndjson(uds::encode_task_event(
                  "TASK_HEARTBEAT",
                  std::string("Prompt Cache HIT (") + provider_label(online_provider) + "): " +
                      std::to_string(cached_tokens) + " cached input tokens"));
            }
            if (stream_to_client) coalescer.push("\n");
            return true;
          }
          if (req.swarmMode == "Failover" || req.swarmMode == "Hybrid") {
            effective_model_id = "Dolphin3.0-Qwen2.5-3b-Q4_K_M.gguf";
            emit_ndjson(uds::encode_task_event(
                "TASK_HEARTBEAT",
                "Cloud SSE failed (" + online_err + ") -> Failing over to offline " + effective_model_id));
          } else {
            out_reply = "[Online Error] " + online_err;
            if (stream_to_client) coalescer.push(out_reply + "\n");
            return false;
          }
        } else if (req.swarmMode == "Failover" || req.swarmMode == "Hybrid") {
          effective_model_id = "Dolphin3.0-Qwen2.5-3b-Q4_K_M.gguf";
          emit_ndjson(uds::encode_task_event(
              "TASK_HEARTBEAT",
              std::string("Vault alias ") + alias + " missing -> Failing over to offline " + effective_model_id));
        } else {
          emit_ndjson(uds::encode_task_failed(std::string("Blind Vault missing secret alias: ") + alias));
          return false;
        }
      }
      return run_local_llama_turn(effective_model_id, turn_prompt, turn_history, stream_to_client, step_idx, out_reply);
    };

    // Multi-Pass Swarm Orchestration (Relay / Parallel / Hybrid) when outside ultra-low-latency voice chat
    std::string initial_prompt = req.prompt;
    int base_step = 1;
    if (!voice_avatar_mode && !cancel_flag->load(std::memory_order_relaxed)) {
      if (req.swarmMode == "Relay") {
        std::string plan_reply;
        const std::string planner_prompt =
            "Relay Pass 1 (Planner): Summarize constraints, risks, and ordered steps in <=5 bullets for: " + req.prompt;
        (void)run_unified_turn(planner_prompt, short_history, false, 1, plan_reply);
        if (!plan_reply.empty()) {
          active_scratchpad += "\n[Relay Pass 1 Plan]\n" + plan_reply.substr(0, 700);
          (void)checkpointer.save_step(1, req.modelId, active_scratchpad, plan_reply);
          emit_ndjson(uds::encode_scratchpad_update(active_scratchpad));
          emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Relay Swarm Pass 1 checkpointed -> launching Worker Pass 2"));
          base_step = 2;
          initial_prompt = "Execute Relay Pass 2 cleanly using Scratchpad plan for: " + req.prompt;
        }
      } else if (req.swarmMode == "Hybrid") {
        std::string local_plan;
        const std::string local_model = classify_online_provider(req.modelId) == OnlineProvider::None
                                            ? req.modelId
                                            : std::string("Dolphin3.0-Qwen2.5-3b-Q4_K_M.gguf");
        emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Hybrid Swarm Pass 1 (Local Planner): " + local_model));
        (void)run_local_llama_turn(
            local_model,
            "Hybrid Pass 1 (Private Local Planner): Outline key constraints & implementation plan for: " + req.prompt,
            short_history,
            false,
            1,
            local_plan);
        if (!local_plan.empty()) {
          active_scratchpad += "\n[Hybrid Local Plan]\n" + local_plan.substr(0, 700);
          (void)checkpointer.save_step(1, local_model, active_scratchpad, local_plan);
          emit_ndjson(uds::encode_scratchpad_update(active_scratchpad));
          base_step = 2;
        }
      } else if (req.swarmMode == "Parallel") {
        const OnlineProvider op = classify_online_provider(req.modelId);
        if (op != OnlineProvider::None && lookup_vault) {
          const auto secret = lookup_vault(provider_vault_alias(op));
          if (secret.found && !secret.secret.empty()) {
            emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Parallel Swarm: launching 2 concurrent verification/critic branches"));
            auto fut_critic = std::async(std::launch::async, [&]() {
              std::string critic_out, err;
              TokenCoalescer null_coal([](const std::string&) {}, false);
              VoiceClauseStreamer null_tts([](const std::string&) {}, *soul, false, true, "", cancel_flag);
              (void)stream_online_llm_sse(
                  op,
                  enriched_req,
                  system_prompt,
                  dynamic_context,
                  short_history,
                  "Parallel Branch B (Gotcha & Edge-Case Audit): List potential pitfalls, security flaws, or edge cases in <=4 bullets for: " +
                      req.prompt,
                  secret.secret,
                  cancel_flag,
                  false,
                  false,
                  null_coal,
                  null_tts,
                  critic_out,
                  err,
                  nullptr);
              return critic_out;
            });
            std::string audit = fut_critic.get();
            if (!audit.empty()) {
              active_scratchpad += "\n[Parallel Critic Audit]\n" + audit.substr(0, 600);
              (void)checkpointer.save_step(1, req.modelId, active_scratchpad, audit);
              emit_ndjson(uds::encode_scratchpad_update(active_scratchpad));
              base_step = 2;
            }
          }
        } else {
          auto fut_audit = std::async(std::launch::async, [&]() {
            return maths::MathsEngine::instance().try_pre_llm_solve(req.prompt).latexOrSummary;
          });
          const std::string aux = fut_audit.get();
          if (!aux.empty()) active_scratchpad += "\n[Parallel Auxiliary Solver]\n" + aux;
        }
      }
    }

    // Bounded 4-step Agentic ReAct Tool Loop
    auto dispatch_agent_tool = [&](const std::string& name, const std::string& args_json) -> std::string {
      auto j = nlohmann::json::parse(args_json, nullptr, false);
      if (j.is_discarded()) return "ERR: invalid tool JSON";
      if (name == "maths") {
        const std::string expr = j.value("expr", "");
        if (expr.empty()) return "ERR: missing expr";
        auto pre = maths::MathsEngine::instance().try_pre_llm_solve(expr);
        if (pre.ok) return pre.latexOrSummary;
        auto sc = maths::MathsEngine::instance().evaluate_scalar_with_svg(expr);
        return sc.ok ? sc.latexOrSummary : ("ERR: evaluation failed for " + expr);
      }
      if (name == "convert") {
        std::string src = j.value("src", "");
        std::string dst = j.value("dst", "");
        if (!req.workspaceRoot.empty() && !src.empty() && src[0] != '/') {
          src = resolve_safe_workspace_path(req.workspaceRoot, src);
        }
        if (!req.workspaceRoot.empty() && !dst.empty() && dst[0] != '/' && dst.find('/') != std::string::npos) {
          dst = resolve_safe_workspace_path(req.workspaceRoot, dst);
        }
        if (src.empty() || dst.empty()) return "ERR: unsafe or missing src/dst path";
        auto native_res = maths::MathsEngine::instance().convert_file(src, dst);
        if (native_res.ok) return native_res.latexOrSummary;
        return run_lua_with_gotcha_retry("plugins/file_converter_wrapper.lua", "file.convert", src, dst);
      }
      if (name == "workspace_read") {
        const std::string rel = j.value("path", "");
        const std::string safe = resolve_safe_workspace_path(req.workspaceRoot, rel);
        if (safe.empty()) return "ERR: path denied (outside workspaceRoot or protected .lilith_project.json)";
        std::ifstream ifs(safe);
        if (!ifs.is_open()) return "ERR: file not readable: " + rel;
        std::string content(4096, '\0');
        ifs.read(content.data(), static_cast<std::streamsize>(content.size()));
        content.resize(static_cast<size_t>(ifs.gcount()));
        return content;
      }
      if (name == "blender_skill") {
        ResidentRuntime::instance().unload_llm_for_heavy_task();
        const std::string slug = j.value("slug", "blender-asset-qa");
        std::string target = j.value("target", "");
        if (!req.workspaceRoot.empty() && !target.empty() && target[0] != '/') {
          target = resolve_safe_workspace_path(req.workspaceRoot, target);
        }
        if (target.empty()) target = req.workspaceRoot.empty() ? std::string("/workspace/model.glb") : (req.workspaceRoot + "/model.glb");
        return run_lua_with_gotcha_retry("plugins/blender_skills_wrapper.lua", "blender.skill", slug, target);
      }
      if (name == "apk_build") {
        ResidentRuntime::instance().unload_llm_for_heavy_task();
        const std::string mode = j.value("mode", "auto");
        const std::string proj = req.workspaceRoot.empty() ? std::string("/workspace/android_app") : req.workspaceRoot;
        return run_lua_with_gotcha_retry("plugins/apk_builder_wrapper.lua", "apk.build", proj, mode);
      }
      return "ERR: unknown tool " + name;
    };

    std::vector<memory::ShortTermTurn> loop_history = short_history;
    std::string step_prompt = initial_prompt;
    static const RE2 kToolCallRx("(?s)\\[TOOL:([a-z_]+)\\](\\{.*?\\})\\[/TOOL\\]");
    const int max_agent_steps = agentic_tools_enabled ? 4 : 1;

    for (int step = 0; step < max_agent_steps; ++step) {
      if (cancel_flag->load(std::memory_order_relaxed)) break;
      std::string turn_out;
      (void)run_unified_turn(step_prompt, loop_history, true, base_step + step, turn_out);
      model_reply = turn_out;

      std::string tool_name, tool_args;
      if (!agentic_tools_enabled || step + 1 >= max_agent_steps ||
          !RE2::PartialMatch(turn_out, kToolCallRx, &tool_name, &tool_args)) {
        (void)checkpointer.save_step(base_step + step, req.modelId, active_scratchpad, model_reply);
        break;
      }
      if (!breaker.record_attempt("agent_tool:" + tool_name + ":" + tool_args)) {
        emit_ndjson(uds::encode_gotcha_record(
            "Agentic LoopBreaker Triggered",
            tool_name + ":" + tool_args.substr(0, 80),
            "Repeated identical tool call without convergence",
            "Abort tool recursion and synthesize final answer from accumulated Scratchpad",
            "HIGH"));
        break;
      }

      emit_ndjson(uds::encode_task_event(
          "TASK_HEARTBEAT",
          "Agentic Tool Step " + std::to_string(step + 1) + "/4 -> " + tool_name));
      const std::string tool_res = dispatch_agent_tool(tool_name, tool_args);
      active_scratchpad += "\n[Tool " + tool_name + " Result]\n" + tool_res.substr(0, 480);
      (void)checkpointer.save_step(base_step + step, req.modelId, active_scratchpad, tool_res);
      emit_ndjson(uds::encode_scratchpad_update(active_scratchpad));

      loop_history.push_back({"assistant", turn_out, 0});
      step_prompt = "[TOOL_RESULT name=" + tool_name + "]\n" + tool_res +
                    "\n[/TOOL_RESULT]\nContinue or give final concise answer.";
    }

    clause_tts.shutdown();

    auto model_tags = mem_router.extract_and_strip_model_tags(model_reply);
    for (const auto& tag_route : model_tags) {
      mem_router.persist_route(tag_route, mem_db_path, req.activeBotName, req.workspaceRoot);
    }
    if (!model_reply.empty()) {
      memory::ShortTermMemoryBuffer::instance().push_turn(short_session_key, "user", req.prompt);
      memory::ShortTermMemoryBuffer::instance().push_turn(short_session_key, "assistant", model_reply);
      memory::ShortTermMemoryBuffer::instance().save_session_to_sqlite(short_session_key, mem_db_path);
    }
    final_scratchpad = active_scratchpad;
  }

  if (cancel_flag->load(std::memory_order_relaxed)) {
    soul->register_barge_in();
  }
  soul->save_rapport_lmdb(req.activeBotName);

  coalescer.flush();
  emit_ndjson(uds::encode_scratchpad_update(final_scratchpad + "\n- Completed " + req.requestId));
  emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId));
}

}  // namespace lilith::core
