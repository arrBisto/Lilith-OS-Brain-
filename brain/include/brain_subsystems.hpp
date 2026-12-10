#pragma once

#include "uds_protocol.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace lilith::core {

enum class CoreCluster { BigCores, LittleCores };

void pin_thread_cluster(CoreCluster cluster, bool thermal_throttled);
void prewarm_voice_turn(const std::string& bot_name, const std::string& model_id, bool thermal_throttled);
void wake_warmup_after_sleep();
void set_shared_output_root(const std::string& app_files_dir);
std::string get_app_data_root();
std::string get_memory_db_path();
std::string get_shared_output_root();

using NdjsonEmitter = std::function<void(const std::string&)>;
using VaultLookupFn = std::function<uds::VaultSecretResponse(const std::string& alias)>;
using ActionDispatchFn = std::function<uds::DeviceActionResponse(
    const std::string& actionType,
    const std::string& target,
    const std::string& textOrUrl,
    int x,
    int y)>;

void execute_infer_task(
    const uds::InferRequest& req,
    const std::shared_ptr<std::atomic_bool>& cancel_flag,
    const NdjsonEmitter& emit_ndjson,
    const VaultLookupFn& lookup_vault,
    const ActionDispatchFn& dispatch_action = {});

}  // namespace lilith::core

namespace lilith::memory {

enum class MemoryTier { ShortTermRam, HippocampusZstd, LongTermSqlite };
enum class SpokenAckPolicy { SilentCapture, ExplicitCasualAck };

struct MemoryRouteResult {
  MemoryTier tier = MemoryTier::ShortTermRam;
  std::string tierLabel = "Short-Term RAM";
  std::string category = "Transient";
  SpokenAckPolicy ackPolicy = SpokenAckPolicy::SilentCapture;
  std::string slotKey = "general";
  bool isCorrection = false;
  float salience = 0.34f;
  std::string extractedFact;
  std::string cleanDisplayText;
  std::string botName = "global";
  std::string workspaceId;
};

struct ShortTermTurn {
  std::string role;
  std::string content;
  int64_t timestampMs = 0;
};

class ShortTermMemoryBuffer {
 public:
  static ShortTermMemoryBuffer& instance();

  void push_turn(const std::string& session_key, const std::string& role, const std::string& content);
  std::vector<ShortTermTurn> recent_turns(
      const std::string& session_key,
      size_t max_turns = 8,
      size_t max_chars = 3600) const;
  std::string session_summary(const std::string& session_key) const;
  size_t session_chars(const std::string& session_key) const;
  size_t session_turn_count(const std::string& session_key) const;
  std::vector<ShortTermTurn> pop_oldest_for_compaction(
      const std::string& session_key,
      size_t keep_recent_turns,
      size_t max_pop_turns = 8);
  void apply_compacted_summary(const std::string& session_key, const std::string& digest);
  void save_session_to_sqlite(const std::string& session_key, const std::string& sqlite_path = "") const;
  void save_all_to_sqlite(const std::string& sqlite_path = "") const;
  void load_session_from_sqlite(const std::string& session_key, const std::string& sqlite_path = "");
  void warmup_all_from_sqlite(const std::string& sqlite_path = "");
  void clear_session(const std::string& session_key);
  size_t prune_idle_sessions(int64_t max_idle_ms = 7200000);

 private:
  ShortTermMemoryBuffer() = default;
  struct Impl;
  static Impl& state();
};

struct SleepConsolidationStats {
  size_t promotedCount = 0;
  size_t prunedCount = 0;
  size_t healedRows = 0;
  size_t clearedStaleLocks = 0;
  size_t cleanedFiles = 0;
  bool workerHealthy = true;
  bool heapTrimmed = false;
  bool abortedEarly = false;
};

void warmup_sqlite_wal(const std::string& sqlite_path = "");
void checkpoint_sqlite_wal(const std::string& sqlite_path = "");

class MemoryRouter {
 public:
  std::string infer_slot_key(const std::string& utterance) const;
  MemoryRouteResult route_user_utterance(const std::string& utterance) const;
  std::vector<MemoryRouteResult> extract_and_strip_model_tags(std::string& raw_reply) const;
  void persist_route(
      const MemoryRouteResult& route,
      const std::string& sqlite_path = "",
      const std::string& bot_name = "global",
      const std::string& workspace_id = "") const;
  std::vector<std::string> recall_relevant(
      const std::string& prompt,
      const std::string& sqlite_path = "",
      size_t limit = 4,
      const std::string& bot_name = "global",
      const std::string& workspace_id = "") const;
  std::vector<std::string> extract_durable_facts_from_turns(
      const std::vector<ShortTermTurn>& turns,
      const std::string& digest) const;
  size_t persist_compaction_digest(
      const std::string& session_key,
      const std::string& digest,
      const std::vector<ShortTermTurn>& archived_turns,
      const std::string& sqlite_path = "",
      const std::string& bot_name = "global",
      const std::string& workspace_id = "") const;
};

struct GotchaMatch {
  bool matched = false;
  std::string title;
  std::string signature;
  std::string mitigation;
  std::string severity = "HIGH";
};

GotchaMatch inspect_tool_failure(
    const std::string& tool_output,
    const std::vector<uds::GotchaContext>& known_gotchas = {});

class SleepConsolidator {
 public:
  SleepConsolidationStats run_idle_pass(
      const std::string& sqlite_path,
      const std::function<bool()>& should_abort,
      size_t max_batch = 10,
      bool device_charging = false,
      const std::string& runtime_root = "") const;
};

std::vector<std::string> query_tool_rag(
    const std::string& prompt,
    const std::string& jsonl_path = "/opt/lilith/rag/godot_blender_rag.jsonl",
    size_t limit = 4);

std::vector<std::string> query_workspace_rag(
    const std::string& workspace_root,
    const std::string& prompt,
    size_t limit = 4);

}  // namespace lilith::memory

namespace lilith::plugins {

class CordisLuaVm {
 public:
  using TabSchemaCallback = std::function<void(const std::string& title, const std::string& schemaJson)>;

  explicit CordisLuaVm(TabSchemaCallback on_tab);
  ~CordisLuaVm();

  void set_tab_callback(TabSchemaCallback on_tab);
  void set_workspace(const std::string& workspace_root);
  const std::string& active_plugin() const noexcept;
  bool hot_swap_plugin(const std::string& lua_path);
  bool load_arm64_extension(const std::string& so_path);
  std::string invoke_command(const std::string& cmd_name, const std::string& arg1, const std::string& arg2);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace lilith::plugins

namespace lilith::maths {

struct EvalResult {
  bool ok = false;
  double value = 0.0;
  std::string unit;
  std::string latexOrSummary;
  std::string svgPlot;
  std::string dynamicTabJson;
};

class MathsEngine {
 public:
  static MathsEngine& instance();

  bool load_grimoire(const char* mmap_path);
  std::string_view lookup_formula(std::string_view key) const noexcept;
  std::vector<std::string> search_grimoire_domain(const std::string& prompt, size_t max_hits = 2) const;

  EvalResult evaluate_scalar_with_svg(
      const std::string& expression,
      double x_val = 0.0,
      double x_min = -6.0,
      double x_max = 6.0) const;

  double numerical_derivative(const std::string& expression, double x_val, double h = 1e-5) const;
  double numerical_integral(const std::string& expression, double a, double b, int panels = 64) const;
  double solve_root_newton(const std::string& expression, double initial_guess, int max_iter = 24) const;
  double solve_root_brent(const std::string& expression, double a, double b, double tol = 1e-10, int max_iter = 64) const;

  EvalResult solve_quadratic_with_steps(double a, double b, double c) const;
  EvalResult solve_polynomial_companion(const std::vector<double>& coeffs_desc) const;
  EvalResult solve_modular_pow(const std::string& base_dec, const std::string& exp_dec, const std::string& mod_dec) const;
  EvalResult solve_mod_inverse(const std::string& a_dec, const std::string& mod_dec) const;
  EvalResult factor_integer_steps(uint64_t n) const;
  EvalResult solve_crt_steps(const std::vector<std::pair<int64_t, int64_t>>& congruences) const;

  std::string solve_linear_system(const std::vector<std::vector<double>>& a, const std::vector<double>& b) const;
  std::string kinematics_projectile(double speed_mps, double angle_deg, double g = 9.80665) const;
  EvalResult convert_units(double val, const std::string& from_unit, const std::string& to_unit) const;

  // Reverse Engineering (REA), Key Signing/Decryption, Crypto & Kali Defensive Analysis Toolkit
  EvalResult inspect_binary_value(uint64_t val) const;
  EvalResult decode_arm64_offset(uint64_t pc, int64_t imm, bool is_adrp) const;
  EvalResult decode_arm64_instruction(uint32_t insn, uint64_t pc = 0) const;
  EvalResult encode_arm64_branch(uint64_t pc, uint64_t target, bool link = false) const;
  EvalResult analyze_elf_pe_file(const std::string& file_path, uint64_t query_addr = 0, uint64_t aslr_base = 0) const;
  EvalResult analyze_struct_layout(const std::string& fields_spec, bool packed = false) const;
  EvalResult convert_fixed_point_ieee754(const std::string& value_str, const std::string& fmt = "f16") const;
  EvalResult crc_match_and_compute(const std::string& hex_or_ascii, const std::string& target_crc_hex = "") const;
  EvalResult inspect_lcg_sequence(const std::vector<uint64_t>& samples, uint64_t modulus = 0) const;
  EvalResult split_network_subnets(const std::string& spec) const;
  EvalResult analyze_timing_jitter(const std::vector<double>& iat_ms) const;
  EvalResult check_redos_complexity(const std::string& pattern) const;

  double shannon_entropy(const std::vector<uint8_t>& bytes) const;
  std::string identify_crypto_magic(uint32_t magic) const;
  EvalResult scan_blob_entropy(const std::string& file_path, size_t window_size = 256) const;
  EvalResult auto_decipher(const std::string& input) const;
  EvalResult identify_and_verify_hash(const std::string& hash_or_jwt, const std::string& candidate = "") const;
  EvalResult encrypt_xchacha20_argon2(const std::string& plaintext, const std::string& passphrase) const;
  EvalResult decrypt_xchacha20_argon2(const std::string& b64_blob, const std::string& passphrase) const;

  // Asymmetric Key Signer, Signature Verifier & Key/Envelope Decryption (Ed25519 / X25519 / OpenSSL PEM)
  EvalResult generate_ed25519_keypair(const std::string& wrap_passphrase = "") const;
  EvalResult sign_payload(const std::string& message, const std::string& key_or_wrapped_or_pem, const std::string& passphrase = "") const;
  EvalResult verify_signature(const std::string& message, const std::string& sig_b64_or_hex, const std::string& pub_key_or_pem) const;
  EvalResult seal_for_public_key(const std::string& plaintext, const std::string& recipient_pub_b64) const;
  EvalResult decrypt_with_private_key(const std::string& b64_sealed_or_wrapped_key, const std::string& key_or_passphrase, const std::string& pub_b64_opt = "") const;

  // Games & Game Physics solvers (GLM + tinygltf)
  EvalResult inspect_gltf_budget(const std::string& gltf_or_glb_path) const;
  EvalResult ray_aabb_test(
      float ox, float oy, float oz,
      float dx, float dy, float dz,
      float minx, float miny, float minz,
      float maxx, float maxy, float maxz) const;
  EvalResult damped_spring_with_svg(double stiffness, double damping, double mass = 1.0) const;

  // App Engineering, File Converter & Memory budgeters
  EvalResult estimate_gguf_ram_mb(double params_b, int bits_per_weight, int ctx_len = 4096, int layers = 36) const;
  EvalResult android_dp_to_px(double dp, const std::string& density_bucket = "xxhdpi") const;
  EvalResult parse_cidr_subnet(const std::string& cidr) const;
  EvalResult convert_file(const std::string& src_path, const std::string& dst_path_or_ext) const;

  std::string evaluate_sympy_proot(
      const std::string& sympy_expr,
      const std::string& op = "simplify",
      const std::string& vars = "x") const;
  EvalResult try_pre_llm_solve(const std::string& prompt) const;

 private:
  MathsEngine() = default;
  struct GrimoireState;
  std::unique_ptr<GrimoireState> grimoire_state_;
  mutable std::mutex cache_mu_;
  mutable std::string last_prompt_;
  mutable EvalResult last_result_;
};

}  // namespace lilith::maths
