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

using NdjsonEmitter = std::function<void(const std::string&)>;
using VaultLookupFn = std::function<uds::VaultSecretResponse(const std::string& alias)>;

void execute_infer_task(
    const uds::InferRequest& req,
    const std::shared_ptr<std::atomic_bool>& cancel_flag,
    const NdjsonEmitter& emit_ndjson,
    const VaultLookupFn& lookup_vault);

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
      const std::string& sqlite_path = "/tmp/lilith_os/memory.db") const;
};

class SleepConsolidator {
 public:
  SleepConsolidationStats run_idle_pass(
      const std::string& sqlite_path,
      const std::function<bool()>& should_abort,
      size_t max_batch = 10) const;
};

}  // namespace lilith::memory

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

  std::string evaluate_sympy_proot(const std::string& sympy_expr, const std::string& op = "simplify") const;
  EvalResult try_pre_llm_solve(const std::string& prompt) const;

 private:
  MathsEngine() = default;
  struct GrimoireState;
  std::unique_ptr<GrimoireState> grimoire_state_;
};

}  // namespace lilith::maths
