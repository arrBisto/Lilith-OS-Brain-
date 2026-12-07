#pragma once

#include "uds_protocol.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

namespace lilith::uds {

struct ClientSession {
  int fd = -1;
  std::atomic_bool closed{false};
  std::mutex write_mu;
};

class UdsServer {
 public:
  explicit UdsServer(std::string fallback_dir);
  ~UdsServer();

  bool bind_and_listen();
  void run_accept_loop();
  void request_stop();

  static void mark_signal_stop() noexcept { s_signal_stop_ = 1; }
  static bool signal_stop_requested() noexcept { return s_signal_stop_ != 0; }

  void send_line(const std::shared_ptr<ClientSession>& session, const std::string& ndjson_line);
  VaultSecretResponse request_vault_secret(
      const std::shared_ptr<ClientSession>& session,
      const std::string& requestId,
      const std::string& alias);
  DeviceActionResponse request_device_action(
      const std::shared_ptr<ClientSession>& session,
      const std::string& requestId,
      const std::string& actionType,
      const std::string& target,
      const std::string& textOrUrl = "",
      int x = -1,
      int y = -1);

  static uint64_t read_mem_available_mb();

 private:
  void serve_client(const std::shared_ptr<ClientSession>& session);
  void handle_inbound_line(const std::shared_ptr<ClientSession>& session, const std::string& line);
  void sleep_consolidation_loop();

  std::string fallback_dir_;
  int abstract_fd_ = -1;
  int fs_fd_ = -1;
  std::atomic_bool running_{false};
  std::atomic_bool stop_requested_{false};
  std::atomic<int> active_infer_tasks_{0};
  std::atomic_bool harness_building_{false};
  std::atomic_bool device_charging_{false};
  std::mutex vault_mu_;
  std::mutex action_mu_;
  std::mutex cancel_mu_;
  std::mutex activity_mu_;
  std::condition_variable sleep_cv_;
  std::chrono::steady_clock::time_point last_activity_tp_{std::chrono::steady_clock::now()};
  std::unordered_map<std::string, std::promise<VaultSecretResponse>> pending_vault_;
  std::unordered_map<std::string, std::promise<DeviceActionResponse>> pending_actions_;
  std::unordered_map<std::string, std::shared_ptr<std::atomic_bool>> cancel_flags_;
  std::thread sleep_thread_;
  std::string bound_fs_path_;
  inline static volatile std::sig_atomic_t s_signal_stop_{0};
};

}  // namespace lilith::uds
