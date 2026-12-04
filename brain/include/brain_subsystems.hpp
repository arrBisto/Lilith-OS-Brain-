#pragma once

#include "uds_protocol.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace lilith::core {

enum class CoreCluster { BigCores, LittleCores };

void pin_thread_cluster(CoreCluster cluster, bool thermal_throttled);
void prewarm_voice_turn(const std::string& bot_name, const std::string& model_id, bool thermal_throttled);
void set_shared_output_root(const std::string& app_files_dir);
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
  void clear_session(const std::string& session_key);

 private:
  ShortTermMemoryBuffer() = default;
  struct Impl;
  static Impl& state();
};

struct SleepConsolidationStats {
  size_t promotedCount = 0;
  size_t prunedCount = 0;
  bool abortedEarly = false;
};

void warmup_sqlite_wal(const std::string& sqlite_path = "/tmp/lilith_os/memory.db");
void checkpoint_sqlite_wal(const std::string& sqlite_path = "/tmp/lilith_os/memory.db");

class MemoryRouter {
 public:
  std::string infer_slot_key(const std::string& utterance) const;
  MemoryRouteResult route_user_utterance(const std::string& utterance) const;
  std::vector<MemoryRouteResult> extract_and_strip_model_tags(std::string& raw_reply) const;
  void persist_route(
      const MemoryRouteResult& route,
      const std::string& sqlite_path = "/tmp/lilith_os/memory.db",
      const std::string& bot_name = "global",
      const std::string& workspace_id = "") const;
  std::vector<std::string> recall_relevant(
      const std::string& prompt,
      const std::string& sqlite_path = "/tmp/lilith_os/memory.db",
      size_t limit = 4,
      const std::string& bot_name = "global",
      const std::string& workspace_id = "") const;
};

class SleepConsolidator {
 public:
  SleepConsolidationStats run_idle_pass(
      const std::string& sqlite_path,
      const std::function<bool()>& should_abort,
      size_t max_batch = 10) const;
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

  std::string solve_linear_system(const std::vector<std::vector<double>>& a, const std::vector<double>& b) const;
  std::string kinematics_projectile(double speed_mps, double angle_deg, double g = 9.80665) const;
  EvalResult convert_units(double val, const std::string& from_unit, const std::string& to_unit) const;

  // Reverse Engineering (REA) binary, ARM64 & crypto toolkit
  EvalResult inspect_binary_value(uint64_t val) const;
  EvalResult decode_arm64_offset(uint64_t pc, int64_t imm, bool is_adrp) const;
  double shannon_entropy(const std::vector<uint8_t>& bytes) const;
  std::string identify_crypto_magic(uint32_t magic) const;

  // Games & Game Physics solvers (GLM + tinygltf)
  EvalResult inspect_gltf_budget(const std::string& gltf_or_glb_path) const;
  EvalResult ray_aabb_test(
      float ox, float oy, float oz,
      float dx, float dy, float dz,
      float minx, float miny, float minz,
      float maxx, float maxy, float maxz) const;
  EvalResult damped_spring_with_svg(double stiffness, double damping, double mass = 1.0) const;

  // App Engineering & Memory budgeters
  EvalResult estimate_gguf_ram_mb(double params_b, int bits_per_weight, int ctx_len = 4096, int layers = 36) const;
  EvalResult android_dp_to_px(double dp, const std::string& density_bucket = "xxhdpi") const;
  EvalResult parse_cidr_subnet(const std::string& cidr) const;

  std::string evaluate_sympy_proot(const std::string& sympy_expr, const std::string& op = "simplify") const;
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
