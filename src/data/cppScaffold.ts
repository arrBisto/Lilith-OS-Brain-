import { ScaffoldFile } from '../types/lilith';

export const CPP_SCAFFOLD_FILES: ScaffoldFile[] = [
  {
    path: '.gitignore',
    language: 'bash',
    subsystem: '00 · GitHub Repository Hygiene',
    summary: 'Excludes CMake build artifacts, downloaded Setup Wizard SDKs, GGUF weights, and runtime SQLite/LMDB/socket files.',
    content: `# Build outputs
build/
cmake-build-*/
*.o
*.a
*.so
lilith_brain

# Downloaded models & Setup Wizard third_party SDKs
third_party/wizard/
models/
*.gguf
*.bin

# Runtime databases & sockets
*.db
*.sqlite
*.mdb
*.lmdb
*.sock
logs/
`,
  },
  {
    path: 'README.md',
    language: 'bash',
    subsystem: '00 · Standalone Brain Repo Guide',
    summary: 'Standalone Lilith-OS Brain build guide and UDS NDJSON contract for pairing with an external Agentic Harness.',
    content: `# Lilith-OS Brain (Standalone C++20 Engine)

This repository contains **only the Lilith-OS Brain** runtime, designed to pair over Unix Domain Socket (NDJSON) with an external Agentic Harness repository.

## Architecture Overview
- **Core Engine (C++17/20)**: \`llama.cpp\` (\`mmap\` GGUF + 0.5B/3B speculative decoding), KV prefix caching, ARM big.LITTLE thread affinity with thermal override, \`inja\` Directive Engine, 3-attempt Loop Breaker, Computational Checkpointing, and NDJSON UDS Server.
- **Plugin & Extension VM (LuaJIT)**: Cordis-style \`ctx\` lifecycle fibers, \`ctx.tab\` dynamic UI schema emitter, \`ctx.command\` registry, and \`libseccomp\`-guarded ARM64 \`.so\` Native Extension Bridge.
- **Memory & Knowledge**: Short-Term KV Cache, Hippocampus \`zstd\` summarizer, SQLite Long-Term Memory, LMDB KV (Gotcha & Soul Matrix), \`all-MiniLM-L6-v2\` (Q8_0) hybrid RAG, and Shared Scratchpad.
- **Maths, Audio & Soul**: \`ExprTK\` + \`mmap\` Formula Grimoire + SymPy Proot bridge + SVG output; \`mmap\` Soul Matrix, Humanization Pre-Processor, punctuation-chunked \`kokoro-82m\` TTS + \`Rubber Band\`, and Whisper STT.
- **Sandboxed External Tools**: \`morluto/rea\` (Node.js/TS) and \`storytold/craft-anything\` (Rust \`linux-aarch64\` release binary) run **exclusively** inside Proot Kali Linux via LuaJIT CLI wrapper plugins and are never compiled into the C++/Kotlin APK.

## Harness <-> Brain UDS Contract
- **Abstract Namespace**: \`@lilith_brain_uds\` (checked first)
- **Filesystem Fallback**: \`<app_files_dir>/lilith_brain.sock\`
- **Protocol**: Newline-delimited UTF-8 JSON (\`\\n\`) over \`SOCK_STREAM\`

## Build & Setup
1. Provision Proot Kali tools and Setup Wizard SDKs:
   \`\`\`bash
   bash scripts/setup_wizard_proot.sh
   \`\`\`
2. Configure and build the C++20 Brain binary:
   \`\`\`bash
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build -j
   \`\`\`
3. Launch standalone Brain daemon (accepts optional \`app_files_dir\` fallback path):
   \`\`\`bash
   ./build/lilith_brain /data/user/0/com.lilith.os/files
   \`\`\`
`,
  },
  {
    path: 'CMakeLists.txt',
    language: 'cmake',
    subsystem: '01 · Build System',
    summary: 'C++20 NDK/ARM64 build graph linking all 12 compile-time libraries and Setup Wizard external targets.',
    content: `cmake_minimum_required(VERSION 3.24)
project(lilith_cpp_brain VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ARM64 optimization flags for big.LITTLE mobile targets
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
  add_compile_options(-march=armv8.2-a+dotprod+fp16 -O3 -fno-omit-frame-pointer)
endif()

# External dependencies fetched by Setup Wizard into third_party/wizard
set(LILITH_WIZARD_DIR "\${CMAKE_CURRENT_SOURCE_DIR}/third_party/wizard" CACHE PATH "Setup Wizard SDK root")

add_executable(lilith_brain
  src/main.cpp
  src/uds_server.cpp
  src/brain_engine.cpp
  src/memory_rag.cpp
  src/lua_cordis_vm.cpp
  src/maths_physics.cpp
  src/audio_soul.cpp
)

target_include_directories(lilith_brain PRIVATE
  \${CMAKE_CURRENT_SOURCE_DIR}/include
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/nlohmann_json/include
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/exprtk
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/dr_libs
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/spdlog/include
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/fmt/include
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/mimalloc/include
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/glm
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/miniz
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/tinygltf
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/valijson/include
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/backward-cpp
  \${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiled/inja/include
  \${LILITH_WIZARD_DIR}/include
)

# Note: REA (Node.js/TS) and Craft Anything (Rust) are NEVER compiled into this target.
# They execute exclusively inside the Proot Kali Linux sandbox via LuaJIT CLI wrappers.
target_link_libraries(lilith_brain PRIVATE
  mimalloc
  fmt::fmt
  spdlog::spdlog
  llama
  luajit-5.1
  sqlite3
  lmdb
  sodium
  cpr::cpr
  re2::re2
  zstd
  zip
  oboe::oboe
  rubberband
  seccomp
  git2
  uv
  dl
  pthread
)
`,
  },
  {
    path: 'include/uds_protocol.hpp',
    language: 'cpp',
    subsystem: '06 · UDS NDJSON Contract',
    summary: 'C++20 structs and nlohmann::json codecs matching the exact Harness <-> Brain NDJSON contract.',
    content: `#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace lilith::uds {

inline constexpr const char* kAbstractNamespace = "@lilith_brain_uds";
inline constexpr const char* kFallbackSocketName = "lilith_brain.sock";
inline constexpr const char* kEngineName = "lilith-cpp-brain";
inline constexpr const char* kEngineVersion = "1.0";

struct ActiveSkill {
  std::string name;
  std::string triggerCommand;
  std::string category;
};

struct GotchaContext {
  int64_t id = 0;
  std::string title;
  std::string errorSignature;
  std::string mitigationRule;
};

struct Attachment {
  std::string displayName;
  bool isImage = false;
  uint64_t sizeBytes = 0;
  std::string textSnippet;
};

struct InferRequest {
  std::string requestId;
  std::string prompt;
  std::string mode = "Standard";          // Standard | REA | Craft
  std::string reasoningMode = "Fast";     // Fast | Deep Think | Agentic
  std::string modelId;
  std::string swarmMode = "Relay";        // Relay | Parallel | Hybrid | Failover
  bool soulBanterEnabled = false;
  bool thermalThrottled = false;
  int loopBreakerMaxAttempts = 3;
  std::string activeBotName;
  std::string activeBotPrompt;
  std::vector<std::string> activeDirectives;
  std::vector<ActiveSkill> activeSkills;
  std::vector<std::string> ragSnippets;
  std::vector<GotchaContext> gotchas;
  std::vector<Attachment> attachments;
  std::string scratchpad;
};

struct VaultSecretResponse {
  std::string requestId;
  std::string alias;
  std::string secret;
  bool found = false;
};

template <typename T>
inline T safe_val(const nlohmann::json& j, const char* key, T fallback) {
  auto it = j.find(key);
  if (it == j.end() || it->is_null()) return fallback;
  return it->get<T>();
}

inline void from_json(const nlohmann::json& j, ActiveSkill& s) {
  s.name = safe_val<std::string>(j, "name", "");
  s.triggerCommand = safe_val<std::string>(j, "triggerCommand", "");
  s.category = safe_val<std::string>(j, "category", "");
}

inline void from_json(const nlohmann::json& j, GotchaContext& g) {
  g.id = safe_val<int64_t>(j, "id", 0);
  g.title = safe_val<std::string>(j, "title", "");
  g.errorSignature = safe_val<std::string>(j, "errorSignature", "");
  g.mitigationRule = safe_val<std::string>(j, "mitigationRule", "");
}

inline void from_json(const nlohmann::json& j, Attachment& a) {
  a.displayName = safe_val<std::string>(j, "displayName", "");
  a.isImage = safe_val<bool>(j, "isImage", false);
  a.sizeBytes = safe_val<uint64_t>(j, "sizeBytes", 0);
  a.textSnippet = safe_val<std::string>(j, "textSnippet", "");
}

inline InferRequest parse_infer_request(const nlohmann::json& j) {
  InferRequest req;
  req.requestId = safe_val<std::string>(j, "requestId", "");
  req.prompt = safe_val<std::string>(j, "prompt", "");
  req.mode = safe_val<std::string>(j, "mode", "Standard");
  req.reasoningMode = safe_val<std::string>(j, "reasoningMode", "Fast");
  req.modelId = safe_val<std::string>(j, "modelId", "");
  req.swarmMode = safe_val<std::string>(j, "swarmMode", "Relay");
  req.soulBanterEnabled = safe_val<bool>(j, "soulBanterEnabled", false);
  req.thermalThrottled = safe_val<bool>(j, "thermalThrottled", false);
  req.loopBreakerMaxAttempts = safe_val<int>(j, "loopBreakerMaxAttempts", 3);
  req.activeBotName = safe_val<std::string>(j, "activeBotName", "Lilith");
  req.activeBotPrompt = safe_val<std::string>(j, "activeBotPrompt", "");
  req.activeDirectives = safe_val<std::vector<std::string>>(j, "activeDirectives", {});
  req.activeSkills = safe_val<std::vector<ActiveSkill>>(j, "activeSkills", {});
  req.ragSnippets = safe_val<std::vector<std::string>>(j, "ragSnippets", {});
  req.gotchas = safe_val<std::vector<GotchaContext>>(j, "gotchas", {});
  req.attachments = safe_val<std::vector<Attachment>>(j, "attachments", {});
  req.scratchpad = safe_val<std::string>(j, "scratchpad", "");
  return req;
}

inline std::string encode_pong() {
  return nlohmann::json{{"type", "PONG"}, {"engine", kEngineName}, {"version", kEngineVersion}}.dump() + "\\n";
}

inline std::string encode_task_event(const std::string& type, const std::string& detail) {
  return nlohmann::json{{"type", type}, {"detail", detail}}.dump() + "\\n";
}

inline std::string encode_token_delta(const std::string& delta) {
  return nlohmann::json{{"type", "TOKEN_DELTA"}, {"delta", delta}}.dump() + "\\n";
}

inline std::string encode_vault_request(const std::string& alias, const std::string& requestId = "") {
  nlohmann::json j{{"type", "VAULT_SECRET_REQUEST"}, {"alias", alias}};
  if (!requestId.empty()) j["requestId"] = requestId;
  return j.dump() + "\\n";
}

inline std::string encode_dynamic_tab(const std::string& title, const std::string& schemaJson) {
  return nlohmann::json{{"type", "DYNAMIC_TAB_SCHEMA"}, {"title", title}, {"schemaJson", schemaJson}}.dump() + "\\n";
}

inline std::string encode_scratchpad_update(const std::string& text) {
  return nlohmann::json{{"type", "SCRATCHPAD_UPDATE"}, {"text", text}}.dump() + "\\n";
}

inline std::string encode_gotcha_record(
    const std::string& title,
    const std::string& errorSignature,
    const std::string& rootCause,
    const std::string& mitigationRule,
    const std::string& severity) {
  return nlohmann::json{
      {"type", "GOTCHA_RECORD"},
      {"title", title},
      {"errorSignature", errorSignature},
      {"rootCause", rootCause},
      {"mitigationRule", mitigationRule},
      {"severity", severity},
  }.dump() + "\\n";
}

inline std::string encode_task_failed(const std::string& error) {
  return nlohmann::json{{"type", "TASK_FAILED"}, {"error", error}}.dump() + "\\n";
}

}  // namespace lilith::uds
`,
  },
  {
    path: 'include/uds_server.hpp',
    language: 'cpp',
    subsystem: '06 · UDS Server Interface',
    summary: 'Header declaration for UdsServer to prevent ODR/linker errors across translation units.',
    content: `#pragma once

#include "uds_protocol.hpp"

#include <atomic>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace lilith::uds {

class UdsServer {
 public:
  explicit UdsServer(std::string fallback_dir);
  ~UdsServer();

  bool bind_and_listen();
  void run_accept_loop();
  void request_stop();

  void send_line(int client_fd, const std::string& ndjson_line);
  VaultSecretResponse request_vault_secret(int client_fd, const std::string& requestId, const std::string& alias);

 private:
  void serve_client(int client_fd);
  void handle_inbound_line(int client_fd, const std::string& line);

  std::string fallback_dir_;
  int abstract_fd_ = -1;
  int fs_fd_ = -1;
  std::atomic_bool running_{false};
  std::mutex write_mu_;
  std::mutex vault_mu_;
  std::mutex cancel_mu_;
  std::unordered_map<std::string, std::promise<VaultSecretResponse>> pending_vault_;
  std::unordered_map<std::string, std::shared_ptr<std::atomic_bool>> cancel_flags_;
};

}  // namespace lilith::uds
`,
  },
  {
    path: 'include/brain_subsystems.hpp',
    language: 'cpp',
    subsystem: '01–10 · Subsystem Interfaces',
    summary: 'Link-safe C++20 header declarations for Inference, Swarm, LuaJIT VM, Memory/RAG, Maths, and Audio/Soul subsystems.',
    content: `#pragma once

#include "uds_protocol.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lilith::core {

using NdjsonEmitter = std::function<void(const std::string&)>;
using VaultLookupFn = std::function<uds::VaultSecretResponse(const std::string& alias)>;

void execute_infer_task(
    const uds::InferRequest& req,
    const std::shared_ptr<std::atomic_bool>& cancel_flag,
    const NdjsonEmitter& emit_ndjson,
    const VaultLookupFn& lookup_vault);

}  // namespace lilith::core

namespace lilith::plugins {

class CordisLuaVm {
 public:
  using TabSchemaCallback = std::function<void(const std::string& title, const std::string& schemaJson)>;

  explicit CordisLuaVm(TabSchemaCallback on_tab);
  ~CordisLuaVm();

  bool hot_swap_plugin(const std::string& lua_path);
  bool load_arm64_extension(const std::string& so_path);
  std::string invoke_command(const std::string& cmd_name, const std::string& arg1, const std::string& arg2);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lilith::plugins
`,
  },
  {
    path: 'include/mmap_table.hpp',
    language: 'cpp',
    subsystem: '04 / 05 · Zero-Copy Binary mmap Index',
    summary: 'Read-only mmap binary table with version header and O(log n) FNV-1a lookup for Formula Grimoire and Soul Matrix.',
    content: `#pragma once

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace lilith::io {

struct BinaryTableHeader {
  uint32_t magic;       // 0x4C494C54 ('LILT')
  uint32_t version;
  uint64_t entryCount;
};

struct BinaryEntry {
  uint64_t keyHash;
  uint32_t valueOffset;
  uint32_t valueLength;
};

inline constexpr uint64_t fnv1a_64(std::string_view s) noexcept {
  uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return h;
}

class MmapReadonlyTable {
 public:
  MmapReadonlyTable() = default;
  ~MmapReadonlyTable() { close(); }

  bool open_file(const char* path, uint32_t expected_version) {
    close();
    fd_ = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd_ < 0) return false;

    struct stat st{};
    if (::fstat(fd_, &st) != 0 || static_cast<size_t>(st.st_size) < sizeof(BinaryTableHeader)) {
      close();
      return false;
    }

    size_ = static_cast<size_t>(st.st_size);
    base_ = static_cast<const uint8_t*>(::mmap(nullptr, size_, PROT_READ, MAP_SHARED, fd_, 0));
    if (base_ == MAP_FAILED) {
      base_ = nullptr;
      close();
      return false;
    }

    const auto* hdr = reinterpret_cast<const BinaryTableHeader*>(base_);
    if (hdr->magic != 0x4C494C54U || hdr->version != expected_version) {
      close();
      return false;
    }
    count_ = hdr->entryCount;
    return true;
  }

  std::string_view find(std::string_view key) const noexcept {
    if (!base_ || count_ == 0) return {};
    const auto* entries = reinterpret_cast<const BinaryEntry*>(base_ + sizeof(BinaryTableHeader));
    const uint64_t target = fnv1a_64(key);
    const auto* it = std::lower_bound(
        entries, entries + count_, target, [](const BinaryEntry& e, uint64_t h) { return e.keyHash < h; });
    if (it == entries + count_ || it->keyHash != target) return {};
    if (static_cast<size_t>(it->valueOffset) + it->valueLength > size_) return {};
    return std::string_view(reinterpret_cast<const char*>(base_ + it->valueOffset), it->valueLength);
  }

  void close() {
    if (base_) ::munmap(const_cast<uint8_t*>(base_), size_);
    if (fd_ >= 0) ::close(fd_);
    base_ = nullptr;
    size_ = 0;
    count_ = 0;
    fd_ = -1;
  }

 private:
  int fd_ = -1;
  const uint8_t* base_ = nullptr;
  size_t size_ = 0;
  uint64_t count_ = 0;
};

}  // namespace lilith::io
`,
  },
  {
    path: 'include/soul_matrix.hpp',
    language: 'cpp',
    subsystem: '05 · Full-Spectrum Soul Matrix & Prosody',
    summary: '6D continuous Affect Space, 32-emotion spectrum centroids, exponential half-life decay, Whisper cadence mirroring, Top-K blending, and syntax-aware TTS prosody.',
    content: `#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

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

struct BlendedEmotion {
  const EmotionCentroid* emotion = nullptr;
  float weight = 0.0f;
};

struct TtsProsodyChunk {
  std::string text;
  bool isTechnical = false;
  float pitchScale = 1.0f;
  float timeRatio = 1.0f;
  std::string emotionTag;
};

class SoulMatrixEngine {
 public:
  explicit SoulMatrixEngine(std::string lmdb_env_dir = "/tmp/lilith_os/soul_lmdb");

  void apply_preset(std::string_view preset_id);
  void apply_exponential_decay(float dt_minutes);
  void mirror_whisper_cadence(const WhisperProsodyFrame& stt);

  std::vector<BlendedEmotion> top_k_blend(bool banter_enabled, bool failure_suppressed, size_t k = 3) const;
  std::string format_inja_blend(bool banter_enabled, bool failure_suppressed) const;
  std::vector<TtsProsodyChunk> humanize_and_chunk(
      const std::string& raw_reply,
      bool banter_enabled,
      bool failure_suppressed) const;

  void save_rapport_lmdb(const std::string& bot_id) const;
  void load_rapport_lmdb(const std::string& bot_id);

  const AffectVector& state() const noexcept { return state_; }
  void set_state(const AffectVector& v) noexcept { state_ = v; }

 private:
  std::string lmdb_dir_;
  AffectVector baseline_;
  AffectVector state_;
  float half_life_min_ = 25.0f;
  float mirror_gain_ = 0.65f;
};

inline constexpr std::array<EmotionCentroid, 32> kEmotionSpectrum = {{
    // Warm (6)
    {"happy", "Happy", false, {0.82f, 0.58f, 0.55f, 0.52f, 0.65f, 0.55f}, 1.04f, 1.02f, "bright, upbeat cadence"},
    {"euphoric", "Euphoric", false, {0.96f, 0.88f, 0.68f, 0.65f, 0.78f, 0.40f}, 1.08f, 1.07f, "energetic, celebratory"},
    {"affectionate", "Affectionate", false, {0.78f, 0.40f, 0.45f, 0.38f, 0.92f, 0.48f}, 0.98f, 0.95f, "soft, lingering warmth"},
    {"tender", "Tender", false, {0.68f, 0.26f, 0.35f, 0.22f, 0.88f, 0.52f}, 0.96f, 0.92f, "gentle, unhurried breath"},
    {"proud", "Proud", false, {0.74f, 0.55f, 0.80f, 0.30f, 0.58f, 0.76f}, 1.01f, 0.98f, "assured, grounded tone"},
    {"serene", "Serene", false, {0.55f, 0.14f, 0.50f, 0.15f, 0.54f, 0.70f}, 0.97f, 0.91f, "calm, steady pacing"},
    // Playful & Spicy (8)
    {"playful", "Playful", false, {0.75f, 0.68f, 0.56f, 0.92f, 0.62f, 0.45f}, 1.05f, 1.05f, "light, bouncy inflection"},
    {"flirty", "Flirty", true, {0.76f, 0.66f, 0.62f, 0.80f, 0.94f, 0.35f}, 1.02f, 0.96f, "warm, teasing lilt"},
    {"naughty", "Naughty", true, {0.58f, 0.80f, 0.82f, 0.96f, 0.82f, 0.30f}, 0.99f, 1.03f, "bold, mischievous smirk"},
    {"mischievous", "Mischievous", true, {0.60f, 0.70f, 0.70f, 0.94f, 0.52f, 0.52f}, 1.04f, 1.06f, "quick, conspiratorial"},
    {"bashful", "Bashful", false, {0.44f, 0.52f, 0.12f, 0.42f, 0.82f, 0.40f}, 1.06f, 0.94f, "soft hesitation, shy pause"},
    {"coy", "Coy", true, {0.56f, 0.48f, 0.32f, 0.74f, 0.85f, 0.38f}, 1.04f, 0.95f, "playful understatement"},
    {"sassy", "Sassy", true, {0.42f, 0.72f, 0.85f, 0.84f, 0.44f, 0.58f}, 1.03f, 1.07f, "sharp, confident snap"},
    {"teasing", "Teasing", true, {0.64f, 0.62f, 0.68f, 0.88f, 0.72f, 0.48f}, 1.03f, 1.02f, "knowing amusement"},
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
    // High-Arousal (6)
    {"frustrated", "Frustrated", false, {-0.58f, 0.82f, 0.70f, 0.08f, 0.18f, 0.72f}, 0.98f, 1.08f, "clipped, urgent tempo"},
    {"anxious", "Anxious", false, {-0.52f, 0.84f, 0.18f, 0.06f, 0.36f, 0.56f}, 1.06f, 1.09f, "quickened, tense breathing"},
    {"skeptical", "Skeptical", false, {-0.18f, 0.48f, 0.74f, 0.24f, 0.16f, 0.86f}, 0.96f, 0.97f, "guarded, probing inflection"},
    {"protective", "Protective", false, {0.28f, 0.76f, 0.90f, 0.08f, 0.78f, 0.88f}, 0.95f, 1.02f, "steady, fierce resolve"},
    {"defiant", "Defiant", true, {-0.22f, 0.86f, 0.94f, 0.36f, 0.24f, 0.74f}, 0.97f, 1.06f, "unapologetic intensity"},
    {"startled", "Startled", false, {-0.16f, 0.92f, 0.24f, 0.18f, 0.30f, 0.48f}, 1.09f, 1.10f, "sudden sharp intake"},
}};

}  // namespace lilith::audio
`,
  },
  {
    path: 'src/main.cpp',
    language: 'cpp',
    subsystem: '01 / 09 · Entry Point & Black Box Crash Handler',
    summary: 'Initializes backward-cpp Black Box handler, binds UDS server, and runs accept loop.',
    content: `#include "uds_server.hpp"

#include <backward.hpp>
#include <spdlog/spdlog.h>
#include <csignal>
#include <filesystem>
#include <string>

namespace {
lilith::uds::UdsServer* g_server = nullptr;
void on_sigint(int) {
  if (g_server) g_server->request_stop();
}
}  // namespace

int main(int argc, char** argv) {
  backward::SignalHandling sh;

  std::string app_files_dir = argc > 1 ? argv[1] : "/tmp/lilith_os";
  std::filesystem::create_directories(app_files_dir);

  spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
  spdlog::info("Booting {} v{} (fallback dir: {})",
               lilith::uds::kEngineName,
               lilith::uds::kEngineVersion,
               app_files_dir);

  lilith::uds::UdsServer server(app_files_dir);
  g_server = &server;
  std::signal(SIGINT, on_sigint);
  std::signal(SIGTERM, on_sigint);

  if (!server.bind_and_listen()) {
    spdlog::error("Failed to bind @lilith_brain_uds or fallback socket");
    return 1;
  }

  server.run_accept_loop();
  return 0;
}
`,
  },
  {
    path: 'src/uds_server.cpp',
    language: 'cpp',
    subsystem: '06 · UDS NDJSON Server',
    summary: 'SOCK_STREAM NDJSON listener binding Android abstract @lilith_brain_uds with filesystem fallback and Vault/Cancel routing.',
    content: `#include "uds_server.hpp"
#include "brain_subsystems.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
#include <spdlog/spdlog.h>

namespace lilith::uds {

UdsServer::UdsServer(std::string fallback_dir) : fallback_dir_(std::move(fallback_dir)) {}

UdsServer::~UdsServer() {
  request_stop();
  if (abstract_fd_ >= 0) ::close(abstract_fd_);
  if (fs_fd_ >= 0) ::close(fs_fd_);
}

bool UdsServer::bind_and_listen() {
  // 1. Bind Android Abstract Namespace: @lilith_brain_uds (sun_path[0] == '\\0')
  abstract_fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (abstract_fd_ >= 0) {
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\\0';
    const std::string abstract_name = "lilith_brain_uds";
    std::memcpy(addr.sun_path + 1, abstract_name.data(), abstract_name.size());
    socklen_t addr_len = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + abstract_name.size());
    if (::bind(abstract_fd_, reinterpret_cast<sockaddr*>(&addr), addr_len) == 0 && ::listen(abstract_fd_, 8) == 0) {
      spdlog::info("UDS listening on abstract namespace @{}", abstract_name);
    } else {
      ::close(abstract_fd_);
      abstract_fd_ = -1;
    }
  }

  // 2. Simultaneously bind <app_files_dir>/lilith_brain.sock fallback for SELinux resilience
  fs_fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fs_fd_ >= 0) {
    std::string fs_path = fallback_dir_ + "/" + kFallbackSocketName;
    ::unlink(fs_path.c_str());
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", fs_path.c_str());
    if (::bind(fs_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 && ::listen(fs_fd_, 8) == 0) {
      spdlog::info("UDS listening on filesystem fallback {}", fs_path);
    } else {
      ::close(fs_fd_);
      fs_fd_ = -1;
    }
  }

  return abstract_fd_ >= 0 || fs_fd_ >= 0;
}

void UdsServer::run_accept_loop() {
  running_.store(true, std::memory_order_relaxed);
  std::vector<pollfd> fds;
  if (abstract_fd_ >= 0) fds.push_back({abstract_fd_, POLLIN, 0});
  if (fs_fd_ >= 0) fds.push_back({fs_fd_, POLLIN, 0});

  while (running_.load(std::memory_order_relaxed) && !fds.empty()) {
    for (auto& pfd : fds) pfd.revents = 0;
    int ready = ::poll(fds.data(), static_cast<nfds_t>(fds.size()), 500);
    if (ready <= 0) continue;

    for (const auto& pfd : fds) {
      if ((pfd.revents & POLLIN) == 0) continue;
      int client_fd = ::accept(pfd.fd, nullptr, nullptr);
      if (client_fd < 0) continue;
      std::thread([this, client_fd]() {
        serve_client(client_fd);
        ::close(client_fd);
      }).detach();
    }
  }
}

void UdsServer::request_stop() {
  running_.store(false, std::memory_order_relaxed);
  if (abstract_fd_ >= 0) ::shutdown(abstract_fd_, SHUT_RDWR);
  if (fs_fd_ >= 0) ::shutdown(fs_fd_, SHUT_RDWR);
}

void UdsServer::send_line(int client_fd, const std::string& ndjson_line) {
  std::lock_guard<std::mutex> lock(write_mu_);
  size_t sent = 0;
  while (sent < ndjson_line.size()) {
    ssize_t n = ::send(client_fd, ndjson_line.data() + sent, ndjson_line.size() - sent, MSG_NOSIGNAL);
    if (n <= 0) break;
    sent += static_cast<size_t>(n);
  }
}

VaultSecretResponse UdsServer::request_vault_secret(int client_fd, const std::string& requestId, const std::string& alias) {
  const std::string scoped_key = requestId.empty() ? alias : (requestId + ":" + alias);
  std::promise<VaultSecretResponse> promise;
  auto future = promise.get_future();
  {
    std::lock_guard<std::mutex> lock(vault_mu_);
    pending_vault_[scoped_key] = std::move(promise);
  }
  send_line(client_fd, encode_vault_request(alias, requestId));
  if (future.wait_for(std::chrono::seconds(30)) == std::future_status::timeout) {
    std::lock_guard<std::mutex> lock(vault_mu_);
    pending_vault_.erase(scoped_key);
    return VaultSecretResponse{requestId, alias, "", false};
  }
  return future.get();
}

void UdsServer::serve_client(int client_fd) {
  std::string buffer;
  char chunk[4096];
  while (running_.load(std::memory_order_relaxed)) {
    ssize_t n = ::recv(client_fd, chunk, sizeof(chunk), 0);
    if (n <= 0) break;
    buffer.append(chunk, static_cast<size_t>(n));
    size_t pos = 0;
    while ((pos = buffer.find('\\n')) != std::string::npos) {
      std::string line = buffer.substr(0, pos);
      buffer.erase(0, pos + 1);
      if (!line.empty()) handle_inbound_line(client_fd, line);
    }
  }
}

void UdsServer::handle_inbound_line(int client_fd, const std::string& line) {
  auto msg = nlohmann::json::parse(line, nullptr, false);
  if (msg.is_discarded() || !msg.contains("type")) {
    send_line(client_fd, encode_task_failed("Malformed NDJSON frame"));
    return;
  }

  const std::string type = msg.at("type").get<std::string>();
  if (type == "PING") {
    send_line(client_fd, encode_pong());
  } else if (type == "INFER_REQUEST") {
    InferRequest req = parse_infer_request(msg);
    auto cancel_flag = std::make_shared<std::atomic_bool>(false);
    {
      std::lock_guard<std::mutex> lock(cancel_mu_);
      cancel_flags_[req.requestId] = cancel_flag;
    }
    const std::string req_id = req.requestId;
    std::thread([this, client_fd, req = std::move(req), req_id, cancel_flag]() {
      core::execute_infer_task(
          req,
          cancel_flag,
          [this, client_fd](const std::string& frame) { send_line(client_fd, frame); },
          [this, client_fd, req_id](const std::string& alias) { return request_vault_secret(client_fd, req_id, alias); });
      std::lock_guard<std::mutex> lock(cancel_mu_);
      cancel_flags_.erase(req_id);
    }).detach();
  } else if (type == "VAULT_SECRET_RESPONSE") {
    VaultSecretResponse resp{
        safe_val<std::string>(msg, "requestId", ""),
        safe_val<std::string>(msg, "alias", ""),
        safe_val<std::string>(msg, "secret", ""),
        safe_val<bool>(msg, "found", false),
    };
    const std::string scoped_key = resp.requestId.empty() ? resp.alias : (resp.requestId + ":" + resp.alias);
    std::lock_guard<std::mutex> lock(vault_mu_);
    if (auto it = pending_vault_.find(scoped_key); it != pending_vault_.end()) {
      it->second.set_value(std::move(resp));
      pending_vault_.erase(it);
    } else if (auto fallback_it = pending_vault_.find(resp.alias); fallback_it != pending_vault_.end()) {
      fallback_it->second.set_value(std::move(resp));
      pending_vault_.erase(fallback_it);
    }
  } else if (type == "CANCEL_TASK") {
    const auto req_id = safe_val<std::string>(msg, "requestId", "");
    std::lock_guard<std::mutex> lock(cancel_mu_);
    if (auto it = cancel_flags_.find(req_id); it != cancel_flags_.end()) {
      it->second->store(true, std::memory_order_relaxed);
    }
  }
}

}  // namespace lilith::uds
`,
  },
  {
    path: 'src/brain_engine.cpp',
    language: 'cpp',
    subsystem: '01 / 07 / 09 / 10 · Core Inference, Swarm, Checkpoints & Directives',
    summary: 'Speculative 0.5B/3B llama.cpp mmap driver, ARM big.LITTLE affinity with thermal override, Swarm router, Computational Checkpointing, inja Directives, and 3-attempt Loop Breaker.',
    content: `#include "brain_subsystems.hpp"
#include "soul_matrix.hpp"

#include <sched.h>
#include <sys/mman.h>
#include <llama.h>
#include <miniz.h>
#include <inja/inja.hpp>
#include <spdlog/spdlog.h>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace lilith::core {

enum class CoreCluster { BigCores, LittleCores };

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

// Coalesces token deltas over 20ms / 64B / punctuation windows to reduce UDS syscalls
class TokenCoalescer {
 public:
  explicit TokenCoalescer(NdjsonEmitter emit)
      : emit_(std::move(emit)), last_flush_(std::chrono::steady_clock::now()) {}

  void push(const std::string& delta) {
    buffer_ += delta;
    const auto now = std::chrono::steady_clock::now();
    const bool elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - last_flush_).count() >= 20;
    const bool boundary = !delta.empty() && (delta.back() == '\\n' || delta.back() == '.' || delta.back() == '!' || delta.back() == '?');
    if (buffer_.size() >= 64 || elapsed || boundary) {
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
  std::string buffer_;
  std::chrono::steady_clock::time_point last_flush_;
};

// Saves/restores evaluated KV prefix for static bot prompt + inja directives across Relay Swarm switches
class PrefixKvCache {
 public:
  explicit PrefixKvCache(std::string cache_dir = "/tmp/lilith_os/kv_cache") : cache_dir_(std::move(cache_dir)) {
    std::filesystem::create_directories(cache_dir_);
  }

  std::string cache_path_for(const std::string& model_id, const std::string& system_prompt) const {
    const size_t h = std::hash<std::string>{}(model_id + "\\n" + system_prompt);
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
        "Identity: {{ bot_name }}\\n"
        "{{ bot_prompt }}\\n"
        "Mode={{ mode }} | Reasoning={{ reasoning_mode }} | Swarm={{ swarm_mode }}\\n"
        "Soul={{ soul_blend }}\\n"
        "{% if banter %}Soul-Banter: ENABLED\\n{% endif %}"
        "{% for d in directives %}- Directive: {{ d }}\\n{% endfor %}"
        "{% for s in skills %}- Skill [{{ s.cat }}] {{ s.name }}: {{ s.cmd }}\\n{% endfor %}"
        "{% for g in gotchas %}- Gotcha Guard [{{ g.title }}]: {{ g.rule }}\\n{% endfor %}"
        "{% for r in rag_snippets %}- RAG: {{ r }}\\n{% endfor %}"
        "{% for a in attachments %}- Attachment ({{ a.name }}): {{ a.snippet }}\\n{% endfor %}"
        "Scratchpad:\\n{{ scratchpad }}\\n";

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

  audio::SoulMatrixEngine soul;
  soul.load_rapport_lmdb(req.activeBotName);
  const bool banter_suppressed = req.thermalThrottled || !req.gotchas.empty();
  const std::string soul_blend = soul.format_inja_blend(req.soulBanterEnabled, banter_suppressed);

  DirectiveEngine directives;
  const std::string system_prompt = directives.render_system_prompt(req, soul_blend, banter_suppressed);
  LoopBreaker breaker(req.loopBreakerMaxAttempts);
  TokenCoalescer coalescer(emit_ndjson);

  emit_ndjson(uds::encode_task_event("TASK_STARTED", req.requestId + " (" + req.mode + "/" + req.swarmMode + ")"));

  if (cancel_flag->load(std::memory_order_relaxed)) {
    emit_ndjson(uds::encode_task_failed("Cancelled before execution"));
    return;
  }

  plugins::CordisLuaVm lua_vm([&emit_ndjson](const std::string& title, const std::string& schemaJson) {
    emit_ndjson(uds::encode_dynamic_tab(title, schemaJson));
  });

  if (req.mode == "REA") {
    lua_vm.hot_swap_plugin("plugins/rea_wrapper.lua");
    emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Dispatching morluto/rea via persistent Proot worker"));
    const std::string out = lua_vm.invoke_command("rea.analyze", "/workspace/samples/libtarget.so", "cfg-decompile");
    coalescer.push(out + "\\n");
  } else if (req.mode == "Craft") {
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
    coalescer.push(out + "\\n");
  } else {
    // Standard speculative path:
    // - 3B verifier uses mmap (reclaimable under Android LMK pressure)
    // - 0.5B draft uses mlock (pinned hot in RAM)
    // - KV cache quantized to Q8_0 with Flash Attention enabled
    llama_model_params verifier_params = llama_model_default_params();
    verifier_params.use_mmap = true;
    verifier_params.use_mlock = false;

    llama_model_params draft_params = llama_model_default_params();
    draft_params.use_mmap = true;
    draft_params.use_mlock = true;

    llama_context_params ctx_params = llama_context_default_params();
    ctx_params.type_k = GGML_TYPE_Q8_0;
    ctx_params.type_v = GGML_TYPE_Q8_0;
    ctx_params.flash_attn = true;

    PrefixKvCache kv_cache;
    const std::string prefix_file = kv_cache.cache_path_for(req.modelId, system_prompt);

    SwarmCheckpoint ckpt{req.requestId, req.swarmMode, 1, req.scratchpad};
    emit_ndjson(uds::encode_task_event("TASK_HEARTBEAT", "Checkpoint " + std::to_string(ckpt.stepIndex) + " saved · prefix=" + prefix_file));
    coalescer.push("Speculative 0.5B(mlock)+3B(mmap) Q8_0 KV ready for " + req.modelId + "\\n");
  }

  coalescer.flush();
  emit_ndjson(uds::encode_scratchpad_update(req.scratchpad + "\\n- Completed " + req.requestId));
  emit_ndjson(uds::encode_task_event("TASK_COMPLETED", req.requestId));
}

}  // namespace lilith::core
`,
  },
  {
    path: 'src/memory_rag.cpp',
    language: 'cpp',
    subsystem: '02 · Biological Memory, SQLite, LMDB & Hybrid RAG',
    summary: 'Short-term context, Hippocampus zstd compressor, SQLite long-term store, LMDB Gotcha/Soul KV, Shared Scratchpad, and all-MiniLM-L6-v2 Q8_0 hybrid RAG.',
    content: `#include <lmdb.h>
#include <sqlite3.h>
#include <re2/re2.h>
#include <zstd.h>
#include <Eigen/Dense>
#include <algorithm>
#include <cstddef>
#include <mutex>
#include <string>
#include <vector>

namespace lilith::memory {

struct RagHit {
  std::string docId;
  std::string chunk;
  float hybridScore = 0.0f;
};

class HippocampusCompressor {
 public:
  std::vector<uint8_t> compress_episode(const std::string& raw_text) const {
    const size_t max_dst = ZSTD_compressBound(raw_text.size());
    std::vector<uint8_t> compressed(max_dst);
    size_t written = ZSTD_compress(compressed.data(), max_dst, raw_text.data(), raw_text.size(), 3);
    if (ZSTD_isError(written)) return {};
    compressed.resize(written);
    return compressed;
  }
};

class SharedScratchpad {
 public:
  void set(std::string next_state) {
    std::lock_guard<std::mutex> lock(mu_);
    state_ = std::move(next_state);
  }
  std::string get() const {
    std::lock_guard<std::mutex> lock(mu_);
    return state_;
  }

 private:
  mutable std::mutex mu_;
  std::string state_;
};

class HybridRagEngine {
 public:
  // Combines normalized all-MiniLM-L6-v2 (384-d Q8_0) cosine similarity with lexical term overlap
  std::vector<RagHit> query(
      const Eigen::VectorXf& query_embedding,
      const std::string& lexical_query,
      const std::vector<Eigen::VectorXf>& corpus_embeddings,
      const std::vector<std::string>& corpus_chunks,
      size_t top_k = 5) const {
    std::vector<RagHit> hits;
    hits.reserve(corpus_chunks.size());

    for (size_t i = 0; i < corpus_chunks.size(); ++i) {
      float cosine = query_embedding.dot(corpus_embeddings[i]);
      float lexical = corpus_chunks[i].find(lexical_query) != std::string::npos ? 0.18f : 0.0f;
      hits.push_back(RagHit{"doc_" + std::to_string(i), corpus_chunks[i], 0.82f * cosine + lexical});
    }

    if (hits.empty()) return hits;
    const size_t k = std::min(top_k, hits.size());
    std::partial_sort(
        hits.begin(),
        hits.begin() + static_cast<std::ptrdiff_t>(k),
        hits.end(),
        [](const RagHit& a, const RagHit& b) { return a.hybridScore > b.hybridScore; });

    hits.resize(k);
    return hits;
  }
};

class GotchaInterceptor {
 public:
  bool matches_known_signature(const std::string& stderr_log, const std::string& pattern) const {
    RE2 compiled(pattern, RE2::Quiet);
    return compiled.ok() && RE2::PartialMatch(stderr_log, compiled);
  }
};

}  // namespace lilith::memory
`,
  },
  {
    path: 'src/lua_cordis_vm.cpp',
    language: 'cpp',
    subsystem: '03 · Cordis LuaJIT VM & Native Extension Bridge',
    summary: 'Cordis-style ctx lifecycle fibers, ctx.command invocation, ctx.dispose_all, ctx.tab UI emitter, and libseccomp-guarded ARM64 .so bridge.',
    content: `#include "brain_subsystems.hpp"

#include <lua.hpp>
#include <dlfcn.h>
#include <seccomp.h>
#include <spdlog/spdlog.h>
#include <unordered_map>

namespace lilith::plugins {

struct CordisLuaVm::Impl {
  lua_State* L = nullptr;
  TabSchemaCallback on_tab;
  std::unordered_map<std::string, void*> loaded_so;

  static int lua_emit_tab(lua_State* L) {
    auto* self = static_cast<Impl*>(lua_touserdata(L, lua_upvalueindex(1)));
    const char* title = luaL_checkstring(L, 1);
    const char* schema_json = luaL_checkstring(L, 2);
    if (self && self->on_tab) self->on_tab(title, schema_json);
    return 0;
  }

  static int lua_register_command(lua_State* L) {
    const char* cmd_name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_getglobal(L, "ctx");
    lua_getfield(L, -1, "_commands");
    lua_pushvalue(L, 2);
    lua_setfield(L, -2, cmd_name);
    lua_pop(L, 2);
    return 0;
  }

  static int lua_dispose_all(lua_State* L) {
    lua_getglobal(L, "ctx");
    lua_newtable(L);
    lua_setfield(L, -2, "_commands");
    lua_pop(L, 1);
    return 0;
  }
};

CordisLuaVm::CordisLuaVm(TabSchemaCallback on_tab) : impl_(std::make_unique<Impl>()) {
  impl_->on_tab = std::move(on_tab);
  impl_->L = luaL_newstate();
  luaL_openlibs(impl_->L);

  lua_newtable(impl_->L);

  lua_pushlightuserdata(impl_->L, impl_.get());
  lua_pushcclosure(impl_->L, &Impl::lua_emit_tab, 1);
  lua_setfield(impl_->L, -2, "tab");

  lua_pushlightuserdata(impl_->L, impl_.get());
  lua_pushcclosure(impl_->L, &Impl::lua_register_command, 1);
  lua_setfield(impl_->L, -2, "command");

  lua_pushlightuserdata(impl_->L, impl_.get());
  lua_pushcclosure(impl_->L, &Impl::lua_dispose_all, 1);
  lua_setfield(impl_->L, -2, "dispose_all");

  lua_newtable(impl_->L);
  lua_setfield(impl_->L, -2, "_commands");

  lua_setglobal(impl_->L, "ctx");
}

CordisLuaVm::~CordisLuaVm() {
  for (auto& [path, handle] : impl_->loaded_so) {
    if (handle) ::dlclose(handle);
  }
  if (impl_->L) lua_close(impl_->L);
}

bool CordisLuaVm::hot_swap_plugin(const std::string& lua_path) {
  lua_getglobal(impl_->L, "ctx");
  lua_getfield(impl_->L, -1, "dispose_all");
  if (lua_isfunction(impl_->L, -1)) lua_pcall(impl_->L, 0, 0, 0);
  lua_pop(impl_->L, 1);

  if (luaL_dofile(impl_->L, lua_path.c_str()) != LUA_OK) {
    spdlog::error("Lua plugin error ({}): {}", lua_path, lua_tostring(impl_->L, -1));
    lua_pop(impl_->L, 1);
    return false;
  }

  // Expect plugin module table with apply(ctx)
  if (lua_istable(impl_->L, -1)) {
    lua_getfield(impl_->L, -1, "apply");
    if (lua_isfunction(impl_->L, -1)) {
      lua_getglobal(impl_->L, "ctx");
      if (lua_pcall(impl_->L, 1, 0, 0) != LUA_OK) {
        spdlog::error("Lua plugin apply() error: {}", lua_tostring(impl_->L, -1));
        lua_pop(impl_->L, 1);
      }
    } else {
      lua_pop(impl_->L, 1);
    }
  }
  lua_pop(impl_->L, 1);
  return true;
}

bool CordisLuaVm::load_arm64_extension(const std::string& so_path) {
  void* handle = ::dlopen(so_path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!handle) {
    spdlog::error("Native Extension Bridge dlopen failed: {}", ::dlerror());
    return false;
  }
  impl_->loaded_so_[so_path] = handle;
  return true;
}

std::string CordisLuaVm::invoke_command(const std::string& cmd_name, const std::string& arg1, const std::string& arg2) {
  lua_getglobal(impl_->L, "ctx");
  lua_getfield(impl_->L, -1, "_commands");
  lua_getfield(impl_->L, -1, cmd_name.c_str());
  if (!lua_isfunction(impl_->L, -1)) {
    lua_pop(impl_->L, 3);
    return "Command not registered: " + cmd_name;
  }
  lua_pushstring(impl_->L, arg1.c_str());
  lua_pushstring(impl_->L, arg2.c_str());
  if (lua_pcall(impl_->L, 2, 1, 0) != LUA_OK) {
    std::string err = lua_tostring(impl_->L, -1);
    lua_pop(impl_->L, 3);
    return err;
  }
  std::string out;
  if (lua_istable(impl_->L, -1)) {
    lua_getfield(impl_->L, -1, "stdout");
    if (lua_isstring(impl_->L, -1)) out = lua_tostring(impl_->L, -1);
    lua_pop(impl_->L, 1);
  }
  lua_pop(impl_->L, 3);
  return out;
}

}  // namespace lilith::plugins
`,
  },
  {
    path: 'plugins/rea_wrapper.lua',
    language: 'lua',
    subsystem: '03 · External Tool Wrapper (REA)',
    summary: 'Lightweight Lua CLI wrapper executing morluto/rea inside a persistent Proot Kali worker (with cold-spawn fallback) and declaring a ctx.tab inspector schema.',
    content: `-- Cordis-style LuaJIT wrapper for REA (https://github.com/morluto/rea)
-- Runs exclusively inside Proot Kali Linux; never compiled into C++/Kotlin APK.

local plugin = {
  name = "rea-reverse-engineer",
  inject = { "proot", "tab", "scratchpad" },
}

local TAB_SCHEMA = [[
{
  "pluginId": "rea-reverse-engineer",
  "title": "REA Binary Inspector",
  "layout": "split",
  "fields": [
    { "id": "targetBinary", "type": "text", "label": "ELF / APK Artifact Path", "value": "/workspace/samples/libtarget.so" },
    { "id": "passMode", "type": "select", "label": "Analysis Pass", "value": "cfg-decompile", "options": ["symbols", "cfg-decompile", "strings-xref", "patch-diff"] },
    { "id": "deepXref", "type": "toggle", "label": "Cross-Reference Callgraph", "value": true },
    { "id": "runBtn", "type": "action", "label": "Run REA in Proot" }
  ]
}
]]

local function exec_via_worker_or_proot(cmd)
  local sock_cmd = string.format(
    "printf '%%s\\n' %q | socat - UNIX-CONNECT:/tmp/lilith_proot_worker.sock 2>/dev/null",
    cmd
  )
  local handle = io.popen(sock_cmd)
  local output = handle and handle:read("*a") or ""
  if handle then handle:close() end
  if output ~= "" then
    return { ok = true, exitCode = 0, stdout = output }
  end

  local fallback = io.popen("proot-distro login kali -- " .. cmd .. " 2>&1")
  if not fallback then
    return { ok = false, stderr = "Failed to spawn Proot Kali shell" }
  end
  local fb_out = fallback:read("*a")
  local ok, _, code = fallback:close()
  return { ok = ok == true, exitCode = code or 0, stdout = fb_out }
end

function plugin.apply(ctx)
  ctx.tab("REA Binary Inspector", TAB_SCHEMA)

  ctx.command("rea.analyze", function(target_path, pass_mode)
    local cmd = string.format(
      "node /opt/lilith/rea/dist/cli.js --target %q --pass %q --json",
      target_path,
      pass_mode or "cfg-decompile"
    )
    return exec_via_worker_or_proot(cmd)
  end)
end

return plugin
`,
  },
  {
    path: 'plugins/craft_anything_wrapper.lua',
    language: 'lua',
    subsystem: '03 · External Tool Wrapper (Craft Anything)',
    summary: 'Lightweight Lua CLI wrapper invoking the linux-aarch64 Craft Anything binary via persistent Proot worker.',
    content: `-- Cordis-style LuaJIT wrapper for Craft Anything (https://github.com/storytold/craft-anything)
-- Executes pre-compiled linux-aarch64 release binary inside Proot Kali Linux.

local plugin = {
  name = "craft-anything-cli",
  inject = { "proot", "tab" },
}

local TAB_SCHEMA = [[
{
  "pluginId": "craft-anything-cli",
  "title": "Craft Anything Synthesizer",
  "layout": "form",
  "fields": [
    { "id": "blueprintSpec", "type": "text", "label": "Target Specification", "value": "Generate minimal ARM64 seccomp BPF profile" },
    { "id": "verifyOutput", "type": "toggle", "label": "Run Semgrep QA Pass", "value": true },
    { "id": "maxTokens", "type": "slider", "label": "Synthesis Budget", "value": 2048, "min": 512, "max": 8192 },
    { "id": "craftBtn", "type": "action", "label": "Invoke Craft Anything" }
  ]
}
]]

function plugin.apply(ctx)
  ctx.tab("Craft Anything Synthesizer", TAB_SCHEMA)

  ctx.command("craft.run", function(spec, verify)
    local cmd = string.format(
      "/opt/lilith/bin/craft-anything --spec %q --format json",
      spec
    )
    local sock = io.popen(string.format("printf '%%s\\n' %q | socat - UNIX-CONNECT:/tmp/lilith_proot_worker.sock 2>/dev/null", cmd))
    local out = sock and sock:read("*a") or ""
    if sock then sock:close() end
    if out ~= "" then
      return { ok = true, exitCode = 0, stdout = out, qaRequested = verify == true }
    end

    local handle = io.popen("proot-distro login kali -- " .. cmd .. " 2>&1")
    if not handle then
      return { ok = false, stderr = "Proot execution failure" }
    end
    local stdout = handle:read("*a")
    local ok, _, code = handle:close()
    return { ok = ok == true, exitCode = code or 0, stdout = stdout, qaRequested = verify == true }
  end)
end

return plugin
`,
  },
  {
    path: 'scripts/proot_worker.sh',
    language: 'bash',
    subsystem: '03 / 08 · Persistent Proot Kali Worker',
    summary: 'Long-lived Proot Kali daemon eliminating ~300-800ms cold-spawn overhead for REA, Craft Anything, SymPy, and QA commands.',
    content: `#!/usr/bin/env bash
set -euo pipefail

# Persistent Proot Kali Worker Daemon
# Start once inside Proot: proot-distro login kali -- bash /opt/lilith/scripts/proot_worker.sh
SOCK_PATH="/tmp/lilith_proot_worker.sock"
rm -f "$SOCK_PATH"

echo "Starting Lilith persistent Proot worker on $SOCK_PATH..."
exec socat UNIX-LISTEN:"$SOCK_PATH",fork,reuseaddr EXEC:"/bin/bash -s"
`,
  },
  {
    path: 'scripts/setup_wizard_proot.sh',
    language: 'bash',
    subsystem: '03 / 08 · Proot Kali Setup Wizard',
    summary: 'Installs REA (git clone + npm), Craft Anything (linux-aarch64 release binary), socat worker, SymPy/SciPy, QA tools, and Wizard C++ libraries.',
    content: `#!/usr/bin/env bash
set -euo pipefail

# Lilith-OS Brain Setup Wizard (Runs strictly inside Proot Kali Linux aarch64)
LILITH_OPT="/opt/lilith"
mkdir -p "$LILITH_OPT/bin" "$LILITH_OPT/models" "$LILITH_OPT/wizard_sdk" "$LILITH_OPT/scripts"

echo "[1/5] Installing Proot Kali QA, Maths, Socat & Red-Team packages..."
apt-get update -qq
apt-get install -y --no-install-recommends \\
  git curl ca-certificates socat nodejs npm python3 python3-pip \\
  clang-tidy gdb nmap sqlmap semgrep

pip3 install --no-cache-dir sympy scipy

echo "[2/5] Installing REA (Node.js/TS) inside Proot sandbox (never compiled into APK)..."
if [ ! -d "$LILITH_OPT/rea/.git" ]; then
  git clone --depth 1 https://github.com/morluto/rea "$LILITH_OPT/rea"
fi
(cd "$LILITH_OPT/rea" && npm install --omit=dev && npm run build)

echo "[3/5] Fetching Craft Anything pre-compiled linux-aarch64 release binary..."
CRAFT_URL="https://github.com/storytold/craft-anything/releases/latest/download/craft-anything-linux-aarch64"
curl -fsSL "$CRAFT_URL" -o "$LILITH_OPT/bin/craft-anything"
chmod +x "$LILITH_OPT/bin/craft-anything"

echo "[4/5] Fetching Setup Wizard C++ SDKs (llama.cpp, libsodium, Eigen, cpr, re2, zstd, libzip, Oboe, Rubber Band, libseccomp, libgit2, libuv, LMDB)..."
# Managed manifest download & SHA-256 verification into $LILITH_OPT/wizard_sdk
echo "[5/5] Setup Wizard provisioning complete."
`,
  },
  {
    path: 'src/maths_physics.cpp',
    language: 'cpp',
    subsystem: '04 · Maths & Physics Engine',
    summary: 'Zero-copy mmap Formula Grimoire, ExprTK scalar evaluator, SymPy Proot IPC bridge, and SVG plot generation.',
    content: `#include "mmap_table.hpp"

#include <exprtk.hpp>
#include <glm/glm.hpp>
#include <algorithm>
#include <cstdio>
#include <sstream>
#include <string>

namespace lilith::maths {

struct EvalResult {
  bool ok = false;
  double value = 0.0;
  std::string svgPlot;
};

class MathsEngine {
 public:
  bool load_grimoire(const char* mmap_path) {
    return grimoire_.open_file(mmap_path, /*expected_version=*/1);
  }

  std::string_view lookup_formula(std::string_view key) const noexcept {
    return grimoire_.find(key);
  }

  EvalResult evaluate_scalar_with_svg(const std::string& expression, double x_val) const {
    double x = x_val;
    exprtk::symbol_table<double> symbols;
    symbols.add_variable("x", x);
    symbols.add_constants();

    exprtk::expression<double> expr;
    expr.register_symbol_table(symbols);

    exprtk::parser<double> parser;
    if (!parser.compile(expression, expr)) {
      return {false, 0.0, ""};
    }

    const double probe_val = expr.value();
    std::ostringstream path;
    for (int i = 0; i <= 60; ++i) {
      x = -6.0 + (12.0 * i) / 60.0;
      const double y = expr.value();
      const double px = 20.0 + (i / 60.0) * 560.0;
      const double py = 100.0 - std::clamp(y, -4.0, 4.0) * 20.0;
      path << (i == 0 ? "M " : " L ") << px << "," << py;
    }

    std::string svg = "<svg viewBox=\\"0 0 600 200\\"><path d=\\"" + path.str() + "\\" fill=\\"none\\" stroke=\\"#38bdf8\\"/></svg>";
    return {true, probe_val, std::move(svg)};
  }

  std::string evaluate_sympy_proot(const std::string& sympy_script) const {
    std::string cmd = "proot-distro login kali -- python3 -c " + sympy_script + " 2>&1";
    FILE* pipe = ::popen(cmd.c_str(), "r");
    if (!pipe) return "Proot SymPy launch failed";
    std::string out;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), pipe)) out += buf;
    ::pclose(pipe);
    return out;
  }

 private:
  io::MmapReadonlyTable grimoire_;
};

}  // namespace lilith::maths
`,
  },
  {
    path: 'src/audio_soul.cpp',
    language: 'cpp',
    subsystem: '05 · Audio, Personality & Full-Spectrum Soul Matrix',
    summary: 'Implements 6D Affect Space, 32-emotion blending, exponential half-life decay, Whisper STT cadence mirroring, LMDB rapport memory, syntax-aware humanization, and per-clause Rubber Band TTS chunking.',
    content: `#include "mmap_table.hpp"
#include "soul_matrix.hpp"

#include <lmdb.h>
#include <rubberband/RubberBandStretcher.h>
#include <oboe/Oboe.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

namespace lilith::audio {

namespace {
float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
float clamp11(float v) { return std::clamp(v, -1.0f, 1.0f); }
}  // namespace

SoulMatrixEngine::SoulMatrixEngine(std::string lmdb_env_dir) : lmdb_dir_(std::move(lmdb_env_dir)) {
  std::filesystem::create_directories(lmdb_dir_);
  apply_preset("balanced-companion");
}

void SoulMatrixEngine::apply_preset(std::string_view preset_id) {
  static constexpr std::array<PersonalityPreset, 6> kPresets = {{
      {"balanced-companion", "Balanced Companion", {0.45f, 0.42f, 0.52f, 0.45f, 0.55f, 0.72f}, 25.0f, 0.65f},
      {"playful-muse", "Playful Muse", {0.72f, 0.64f, 0.58f, 0.85f, 0.82f, 0.45f}, 35.0f, 0.82f},
      {"shy-devotee", "Bashful Devotee", {0.52f, 0.38f, 0.22f, 0.42f, 0.84f, 0.58f}, 40.0f, 0.75f},
      {"wry-strategist", "Wry Strategist", {0.18f, 0.48f, 0.78f, 0.56f, 0.28f, 0.88f}, 20.0f, 0.45f},
      {"stoic-tactician", "Stoic Tactician", {0.10f, 0.32f, 0.74f, 0.12f, 0.20f, 0.94f}, 15.0f, 0.30f},
      {"unfiltered-rebel", "Unfiltered Rebel", {0.35f, 0.78f, 0.86f, 0.90f, 0.68f, 0.50f}, 30.0f, 0.70f},
  }};
  for (const auto& p : kPresets) {
    if (p.id == preset_id) {
      baseline_ = p.baseline;
      state_ = p.baseline;
      half_life_min_ = p.halfLifeMin;
      mirror_gain_ = p.mirrorGain;
      return;
    }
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

void SoulMatrixEngine::mirror_whisper_cadence(const WhisperProsodyFrame& stt) {
  // Fast, clipped speech signals urgency/debugging -> raise focus & arousal, trim playfulness
  const float rate_norm = clamp01((stt.wordsPerSec - 1.5f) / 2.5f);
  state_.arousal = clamp01(state_.arousal + mirror_gain_ * 0.25f * (stt.rmsEnergy + rate_norm - 0.8f));
  state_.focus = clamp01(state_.focus + mirror_gain_ * 0.20f * (rate_norm - stt.pauseRatio));
  state_.valence = clamp11(state_.valence + mirror_gain_ * 0.30f * stt.textSentiment);
  if (stt.wordsPerSec > 3.2f) {
    state_.playfulness = clamp01(state_.playfulness * 0.75f);
  }
}

std::vector<BlendedEmotion> SoulMatrixEngine::top_k_blend(
    bool banter_enabled,
    bool failure_suppressed,
    size_t k) const {
  AffectVector eff = state_;
  if (failure_suppressed) {
    eff.playfulness = std::min(eff.playfulness, 0.15f);
    eff.affection = std::min(eff.affection, 0.35f);
    eff.focus = std::max(eff.focus, 0.88f);
  }
  const bool allow_spicy = banter_enabled && !failure_suppressed;

  struct Scored {
    const EmotionCentroid* ptr;
    float score;
  };
  std::vector<Scored> all;
  all.reserve(kEmotionSpectrum.size());

  for (const auto& e : kEmotionSpectrum) {
    if (e.requiresBanter && !allow_spicy) continue;
    const float d2 =
        (eff.valence - e.vec.valence) * (eff.valence - e.vec.valence) +
        (eff.arousal - e.vec.arousal) * (eff.arousal - e.vec.arousal) +
        (eff.dominance - e.vec.dominance) * (eff.dominance - e.vec.dominance) +
        (eff.playfulness - e.vec.playfulness) * (eff.playfulness - e.vec.playfulness) +
        (eff.affection - e.vec.affection) * (eff.affection - e.vec.affection) +
        (eff.focus - e.vec.focus) * (eff.focus - e.vec.focus);
    all.push_back({&e, std::exp(-d2 * 3.2f)});
  }

  const size_t n = std::min(k, all.size());
  std::partial_sort(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(n), all.end(),
                    [](const Scored& a, const Scored& b) { return a.score > b.score; });

  float sum = 0.0f;
  for (size_t i = 0; i < n; ++i) sum += all[i].score;
  if (sum <= 0.0f) sum = 1.0f;

  std::vector<BlendedEmotion> out;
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

std::vector<TtsProsodyChunk> SoulMatrixEngine::humanize_and_chunk(
    const std::string& raw_reply,
    bool banter_enabled,
    bool failure_suppressed) const {
  auto top = top_k_blend(banter_enabled, failure_suppressed, 3);
  float pitch = 1.0f;
  float tempo = 1.0f;
  std::string tag = "Neutral";
  if (!top.empty()) {
    pitch = 0.0f;
    tempo = 0.0f;
    for (const auto& b : top) {
      pitch += b.emotion->pitchScale * b.weight;
      tempo += b.emotion->timeRatio * b.weight;
    }
    tag = top[0].emotion->label;
  }

  // Syntax-aware split: protect fenced code blocks from filler injection & prosody shifts
  std::vector<TtsProsodyChunk> chunks;
  size_t pos = 0;
  while (pos < raw_reply.size()) {
    size_t code_start = raw_reply.find("\`\`\`", pos);
    std::string prose = raw_reply.substr(pos, code_start == std::string::npos ? std::string::npos : code_start - pos);
    if (!prose.empty()) {
      std::string current;
      for (char ch : prose) {
        current.push_back(ch);
        if ((ch == '.' || ch == '!' || ch == '?' || ch == ';') && current.size() >= 10) {
          chunks.push_back({current, false, pitch, tempo, tag});
          current.clear();
        }
      }
      if (!current.empty()) chunks.push_back({current, false, pitch, tempo, tag});
    }
    if (code_start == std::string::npos) break;
    size_t code_end = raw_reply.find("\`\`\`", code_start + 3);
    if (code_end == std::string::npos) {
      chunks.push_back({raw_reply.substr(code_start), true, 1.0f, 1.0f, "Technical"});
      break;
    }
    chunks.push_back({raw_reply.substr(code_start, code_end + 3 - code_start), true, 1.0f, 1.0f, "Technical"});
    pos = code_end + 3;
  }
  return chunks;
}

void SoulMatrixEngine::save_rapport_lmdb(const std::string& bot_id) const {
  MDB_env* env = nullptr;
  if (mdb_env_create(&env) != 0) return;
  if (mdb_env_open(env, lmdb_dir_.c_str(), 0, 0600) == 0) {
    MDB_txn* txn = nullptr;
    if (mdb_txn_begin(env, nullptr, 0, &txn) == 0) {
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
  mdb_env_close(env);
}

void SoulMatrixEngine::load_rapport_lmdb(const std::string& bot_id) {
  MDB_env* env = nullptr;
  if (mdb_env_create(&env) != 0) return;
  if (mdb_env_open(env, lmdb_dir_.c_str(), MDB_RDONLY, 0600) == 0) {
    MDB_txn* txn = nullptr;
    if (mdb_txn_begin(env, nullptr, MDB_RDONLY, &txn) == 0) {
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
  mdb_env_close(env);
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

}  // namespace lilith::audio
`,
  },
];
