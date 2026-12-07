#include "uds_server.hpp"
#include "brain_subsystems.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>
#include <spdlog/spdlog.h>

namespace lilith::uds {

UdsServer::UdsServer(std::string fallback_dir) : fallback_dir_(std::move(fallback_dir)) {
  sleep_thread_ = std::thread([this]() { sleep_consolidation_loop(); });
}

UdsServer::~UdsServer() {
  request_stop();
  if (sleep_thread_.joinable()) sleep_thread_.join();
  if (abstract_fd_ >= 0) ::close(abstract_fd_);
  if (fs_fd_ >= 0) ::close(fs_fd_);
}

bool UdsServer::bind_and_listen() {
  // 1. Bind Android Abstract Namespace: @lilith_brain_uds (sun_path[0] == '\0')
  abstract_fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (abstract_fd_ >= 0) {
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    addr.sun_path[0] = '\0';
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

  // 2. Simultaneously bind <app_files_dir>/<udsSocketName>.sock (default lilith_brain_uds.sock)
  std::string sock_name = kFallbackSocketName;
  if (const char* env_sock = std::getenv("LILITH_UDS_SOCKET_NAME"); env_sock && env_sock[0] != '\0') {
    std::string custom = env_sock;
    const size_t slash = custom.find_last_of('/');
    if (slash != std::string::npos) custom = custom.substr(slash + 1);
    if (!custom.empty()) {
      if (custom.size() < 5 || custom.compare(custom.size() - 5, 5, ".sock") != 0) {
        custom += ".sock";
      }
      sock_name = std::move(custom);
    }
  }
  fs_fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fs_fd_ >= 0) {
    std::string fs_path = fallback_dir_ + "/" + sock_name;
    ::unlink(fs_path.c_str());
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", fs_path.c_str());
    if (::bind(fs_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 && ::listen(fs_fd_, 8) == 0) {
      bound_fs_path_ = fs_path;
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

  while (running_.load(std::memory_order_relaxed) && !signal_stop_requested() && !fds.empty()) {
    for (auto& pfd : fds) pfd.revents = 0;
    int ready = ::poll(fds.data(), static_cast<nfds_t>(fds.size()), 150);
    if (signal_stop_requested()) break;
    if (ready <= 0) continue;

    for (const auto& pfd : fds) {
      if ((pfd.revents & POLLIN) == 0) continue;
      int client_fd = ::accept(pfd.fd, nullptr, nullptr);
      if (client_fd < 0) continue;
      auto session = std::make_shared<ClientSession>();
      session->fd = client_fd;
      std::thread([this, session]() {
        serve_client(session);
        session->closed.store(true, std::memory_order_release);
        std::lock_guard<std::mutex> lock(session->write_mu);
        if (session->fd >= 0) {
          ::close(session->fd);
          session->fd = -1;
        }
      }).detach();
    }
  }
}

void UdsServer::request_stop() {
  stop_requested_.store(true, std::memory_order_relaxed);
  running_.store(false, std::memory_order_relaxed);
  sleep_cv_.notify_all();
  if (abstract_fd_ >= 0) ::shutdown(abstract_fd_, SHUT_RDWR);
  if (fs_fd_ >= 0) ::shutdown(fs_fd_, SHUT_RDWR);
  if (!bound_fs_path_.empty()) {
    ::unlink(bound_fs_path_.c_str());
    bound_fs_path_.clear();
  }
}

uint64_t UdsServer::read_mem_available_mb() {
  std::ifstream meminfo("/proc/meminfo");
  if (!meminfo.is_open()) return 2048;
  std::string key;
  uint64_t kb = 0;
  std::string unit;
  while (meminfo >> key >> kb >> unit) {
    if (key == "MemAvailable:") return kb / 1024;
  }
  return 2048;
}

void UdsServer::sleep_consolidation_loop() {
  constexpr uint64_t kMinMemAvailableMb = 600;
  while (!stop_requested_.load(std::memory_order_relaxed)) {
    std::unique_lock<std::mutex> lock(activity_mu_);
    sleep_cv_.wait_for(lock, std::chrono::seconds(15), [this]() {
      return stop_requested_.load(std::memory_order_relaxed);
    });
    if (stop_requested_.load(std::memory_order_relaxed)) break;

    const auto idle_sec =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - last_activity_tp_).count();
    lock.unlock();

    // Strict Android LMK-safe gate: only run when Harness is NOT building, Brain is idle >=30s, and MemAvailable >= 600 MB
    if (harness_building_.load(std::memory_order_relaxed) ||
        active_infer_tasks_.load(std::memory_order_relaxed) > 0 ||
        idle_sec < 30 ||
        read_mem_available_mb() < kMinMemAvailableMb) {
      continue;
    }

    core::pin_thread_cluster(core::CoreCluster::LittleCores, false);
    memory::SleepConsolidator consolidator;
    const bool charging = device_charging_.load(std::memory_order_relaxed);
    auto stats = consolidator.run_idle_pass(
        fallback_dir_ + "/memory.db",
        [this]() {
          return stop_requested_.load(std::memory_order_relaxed) ||
                 harness_building_.load(std::memory_order_relaxed) ||
                 active_infer_tasks_.load(std::memory_order_relaxed) > 0 ||
                 read_mem_available_mb() < kMinMemAvailableMb;
        },
        10,
        charging,
        fallback_dir_);

    if (!stats.abortedEarly) {
      core::wake_warmup_after_sleep();
    }

    if (stats.promotedCount > 0 || stats.prunedCount > 0 || stats.healedRows > 0 ||
        stats.clearedStaleLocks > 0 || stats.cleanedFiles > 0 || !stats.workerHealthy) {
      spdlog::info(
          "SleepConsolidator (LITTLE): promoted={} pruned={} healed={} lmdbLocks={} cleanedFiles={} heapTrimmed={} workerOk={} aborted={}",
          stats.promotedCount,
          stats.prunedCount,
          stats.healedRows,
          stats.clearedStaleLocks,
          stats.cleanedFiles,
          stats.heapTrimmed,
          stats.workerHealthy,
          stats.abortedEarly);
    }
  }
}

void UdsServer::send_line(const std::shared_ptr<ClientSession>& session, const std::string& ndjson_line) {
  if (!session || session->closed.load(std::memory_order_acquire)) return;
  std::lock_guard<std::mutex> lock(session->write_mu);
  if (session->closed.load(std::memory_order_relaxed) || session->fd < 0) return;
  size_t sent = 0;
  while (sent < ndjson_line.size()) {
    ssize_t n = ::send(session->fd, ndjson_line.data() + sent, ndjson_line.size() - sent, MSG_NOSIGNAL);
    if (n <= 0) {
      session->closed.store(true, std::memory_order_release);
      break;
    }
    sent += static_cast<size_t>(n);
  }
}

VaultSecretResponse UdsServer::request_vault_secret(
    const std::shared_ptr<ClientSession>& session,
    const std::string& requestId,
    const std::string& alias) {
  const std::string scoped_key = requestId.empty() ? alias : (requestId + ":" + alias);
  std::promise<VaultSecretResponse> promise;
  auto future = promise.get_future();
  {
    std::lock_guard<std::mutex> lock(vault_mu_);
    pending_vault_[scoped_key] = std::move(promise);
  }
  send_line(session, encode_vault_request(alias, requestId));
  if (future.wait_for(std::chrono::seconds(30)) == std::future_status::timeout) {
    std::lock_guard<std::mutex> lock(vault_mu_);
    pending_vault_.erase(scoped_key);
    return VaultSecretResponse{requestId, alias, "", false};
  }
  return future.get();
}

DeviceActionResponse UdsServer::request_device_action(
    const std::shared_ptr<ClientSession>& session,
    const std::string& requestId,
    const std::string& actionType,
    const std::string& target,
    const std::string& textOrUrl,
    int x,
    int y) {
  static std::atomic<uint64_t> seq{1};
  const std::string actionId = "act-" + std::to_string(seq.fetch_add(1, std::memory_order_relaxed));
  const std::string scoped_key = requestId.empty() ? actionId : (requestId + ":" + actionId);

  std::promise<DeviceActionResponse> promise;
  auto future = promise.get_future();
  {
    std::lock_guard<std::mutex> lock(action_mu_);
    pending_actions_[scoped_key] = std::move(promise);
  }
  send_line(session, encode_action_request(requestId, actionId, actionType, target, textOrUrl, x, y));
  // Harness enforces a ~44s popup timeout; wait 46s so Harness always resolves or cancels cleanly first.
  if (future.wait_for(std::chrono::seconds(46)) == std::future_status::timeout) {
    std::lock_guard<std::mutex> lock(action_mu_);
    pending_actions_.erase(scoped_key);
    return DeviceActionResponse{requestId, actionId, actionType, false, false, "Timed out waiting for Harness approval", ""};
  }
  return future.get();
}

void UdsServer::serve_client(const std::shared_ptr<ClientSession>& session) {
  std::string buffer;
  char chunk[4096];
  while (running_.load(std::memory_order_relaxed) && !session->closed.load(std::memory_order_acquire)) {
    const int fd = session->fd;
    if (fd < 0) break;
    ssize_t n = ::recv(fd, chunk, sizeof(chunk), 0);
    if (n <= 0) {
      // Short-lived Harness connections (VOICE_PREWARM / HARNESS_ACTIVITY) may close immediately after sending 1 line.
      if (!buffer.empty()) {
        if (buffer.back() == '\r') buffer.pop_back();
        if (!buffer.empty()) handle_inbound_line(session, buffer);
        buffer.clear();
      }
      break;
    }
    buffer.append(chunk, static_cast<size_t>(n));
    size_t pos = 0;
    while ((pos = buffer.find('\n')) != std::string::npos) {
      std::string line = buffer.substr(0, pos);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      buffer.erase(0, pos + 1);
      if (!line.empty()) handle_inbound_line(session, line);
    }
  }
}

void UdsServer::handle_inbound_line(const std::shared_ptr<ClientSession>& session, const std::string& line) {
  auto msg = nlohmann::json::parse(line, nullptr, false);
  if (msg.is_discarded() || !msg.contains("type") || !msg["type"].is_string()) {
    spdlog::warn("Ignoring malformed NDJSON frame on UDS");
    return;
  }

  const std::string type = msg.at("type").get<std::string>();
  if (type == "PING") {
    send_line(session, encode_pong());
  } else if (type == "VOICE_PREWARM") {
    const std::string bot_name = safe_val<std::string>(msg, "botName", "Lilith");
    const std::string model_id = safe_val<std::string>(msg, "modelId", "Qwen2.5-3B-Instruct-Q4_K_M");
    const bool throttled = safe_val<bool>(msg, "thermalThrottled", false);
    {
      std::lock_guard<std::mutex> lock(activity_mu_);
      last_activity_tp_ = std::chrono::steady_clock::now();
    }
    std::thread([this, session, bot_name, model_id, throttled]() {
      core::prewarm_voice_turn(bot_name, model_id, throttled);
      send_line(
          session,
          encode_task_event(
              "TASK_HEARTBEAT",
              "VOICE_PREWARM ready -> Big cores, resident Soul LMDB & SQLite WAL warm for " + bot_name));
    }).detach();
  } else if (type == "HARNESS_ACTIVITY") {
    const bool building = safe_val<bool>(msg, "building", false);
    const bool charging = safe_val<bool>(msg, "charging", false);
    harness_building_.store(building, std::memory_order_relaxed);
    device_charging_.store(charging, std::memory_order_relaxed);
    {
      std::lock_guard<std::mutex> lock(activity_mu_);
      last_activity_tp_ = std::chrono::steady_clock::now();
    }
    spdlog::info("HARNESS_ACTIVITY updated: building={} charging={}", building, charging);
  } else if (type == "INFER_REQUEST") {
    InferRequest req = parse_infer_request(msg);
    active_infer_tasks_.fetch_add(1, std::memory_order_relaxed);
    {
      std::lock_guard<std::mutex> lock(activity_mu_);
      last_activity_tp_ = std::chrono::steady_clock::now();
    }
    auto cancel_flag = std::make_shared<std::atomic_bool>(false);
    {
      std::lock_guard<std::mutex> lock(cancel_mu_);
      cancel_flags_[req.requestId] = cancel_flag;
    }
    const std::string req_id = req.requestId;
    std::thread([this, session, req = std::move(req), req_id, cancel_flag]() {
      core::execute_infer_task(
          req,
          cancel_flag,
          [this, session](const std::string& frame) { send_line(session, frame); },
          [this, session, req_id](const std::string& alias) { return request_vault_secret(session, req_id, alias); },
          [this, session, req_id](const std::string& actionType, const std::string& target, const std::string& textOrUrl, int x, int y) {
            return request_device_action(session, req_id, actionType, target, textOrUrl, x, y);
          });
      {
        std::lock_guard<std::mutex> lock(cancel_mu_);
        cancel_flags_.erase(req_id);
      }
      {
        std::lock_guard<std::mutex> lock(activity_mu_);
        last_activity_tp_ = std::chrono::steady_clock::now();
      }
      active_infer_tasks_.fetch_sub(1, std::memory_order_relaxed);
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
  } else if (type == "ACTION_RESPONSE") {
    DeviceActionResponse resp{
        safe_val<std::string>(msg, "requestId", ""),
        safe_val<std::string>(msg, "actionId", ""),
        safe_val<std::string>(msg, "actionType", ""),
        safe_val<bool>(msg, "approved", false),
        safe_val<bool>(msg, "ok", false),
        safe_val<std::string>(msg, "observation", ""),
        safe_val<std::string>(msg, "screenshotPath", ""),
    };
    const std::string scoped_key = resp.requestId.empty() ? resp.actionId : (resp.requestId + ":" + resp.actionId);
    std::lock_guard<std::mutex> lock(action_mu_);
    if (auto it = pending_actions_.find(scoped_key); it != pending_actions_.end()) {
      it->second.set_value(std::move(resp));
      pending_actions_.erase(it);
    } else if (auto fallback_it = pending_actions_.find(resp.actionId); fallback_it != pending_actions_.end()) {
      fallback_it->second.set_value(std::move(resp));
      pending_actions_.erase(fallback_it);
    }
  } else if (type == "LIST_SKILLS") {
    std::string filter_low = safe_val<std::string>(msg, "filter", "");
    std::transform(filter_low.begin(), filter_low.end(), filter_low.begin(), [](unsigned char c) {
      return static_cast<char>(std::tolower(c));
    });
    namespace fs = std::filesystem;
    const std::string data_repo = core::get_app_data_root() + "/skills/blender-skills";
    const std::string repo_dir = fs::exists(data_repo + "/skills") ? data_repo : "/opt/lilith/skills/blender-skills";
    const std::string skills_root = repo_dir + "/skills";
    std::vector<SkillCatalogEntry> entries;

    auto matches_filter = [&](const SkillCatalogEntry& e) {
      if (filter_low.empty()) return true;
      std::string hay = e.name + " " + e.category + " " + e.description;
      std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
      });
      return hay.find(filter_low) != std::string::npos;
    };

    std::error_code ec;
    if (fs::exists(skills_root, ec) && fs::is_directory(skills_root, ec)) {
      for (const auto& entry : fs::directory_iterator(skills_root, ec)) {
        if (!entry.is_directory()) continue;
        const std::string slug = entry.path().filename().string();
        const fs::path skill_md = entry.path() / "SKILL.md";
        if (!fs::exists(skill_md, ec)) continue;

        std::string desc;
        std::ifstream ifs(skill_md);
        std::string line;
        int lines_read = 0;
        while (std::getline(ifs, line) && lines_read < 25) {
          ++lines_read;
          if (line.rfind("description:", 0) == 0) {
            desc = line.substr(12);
            while (!desc.empty() && (desc.front() == ' ' || desc.front() == '\"' || desc.front() == '\'')) desc.erase(desc.begin());
            while (!desc.empty() && (desc.back() == '\"' || desc.back() == '\'' || desc.back() == '\r')) desc.pop_back();
            break;
          }
          if (desc.empty() && !line.empty() && line.front() != '#' && line.rfind("---", 0) != 0) {
            desc = line;
          }
        }
        int py_count = 0;
        const fs::path scripts_dir = entry.path() / "scripts";
        if (fs::exists(scripts_dir, ec) && fs::is_directory(scripts_dir, ec)) {
          for (const auto& sf : fs::directory_iterator(scripts_dir, ec)) {
            if (sf.path().extension() == ".py") ++py_count;
          }
        }
        SkillCatalogEntry item{slug, "/" + slug, "Blender 3D", true, desc.substr(0, 140), py_count};
        if (matches_filter(item)) entries.push_back(std::move(item));
      }
      std::sort(entries.begin(), entries.end(), [](const SkillCatalogEntry& a, const SkillCatalogEntry& b) {
        return a.name < b.name;
      });
    } else {
      static const char* kCuratedBlenderSlugs[] = {
          "blender-core", "blender-director", "blender-retopology-uv", "blender-asset-qa",
          "blender-asset-optimization", "blender-hardsurface-modeling", "blender-sculpting",
          "blender-pbr-materials", "blender-baking", "blender-rigging", "blender-animation",
          "blender-geometry-nodes", "blender-export-pipelines", "blender-pipeline-automation",
          "blender-rendering", "blender-simulation"};
      for (const char* slug : kCuratedBlenderSlugs) {
        SkillCatalogEntry item{slug, std::string("/") + slug, "Blender 3D", false,
                               "Lazy Proot Blender skill (run Setup Wizard once online to clone)", 0};
        if (matches_filter(item)) entries.push_back(std::move(item));
      }
    }

    send_line(session, encode_skills_catalog("EL4CTEO/blender-skills", repo_dir, entries));
  } else if (type == "VOICE_BARGE_IN") {
    const auto req_id = safe_val<std::string>(msg, "requestId", "");
    int cancelled = 0;
    {
      std::lock_guard<std::mutex> lock(cancel_mu_);
      if (!req_id.empty()) {
        if (auto it = cancel_flags_.find(req_id); it != cancel_flags_.end()) {
          it->second->store(true, std::memory_order_relaxed);
          ++cancelled;
        }
      } else {
        for (auto& [_, flag] : cancel_flags_) {
          flag->store(true, std::memory_order_relaxed);
          ++cancelled;
        }
      }
    }
    send_line(
        session,
        encode_task_event(
            "TASK_HEARTBEAT",
            "VOICE_BARGE_IN acknowledged -> interrupted " + std::to_string(cancelled) + " active task(s)"));
  } else if (type == "CANCEL_TASK") {
    const auto req_id = safe_val<std::string>(msg, "requestId", "");
    std::lock_guard<std::mutex> lock(cancel_mu_);
    if (auto it = cancel_flags_.find(req_id); it != cancel_flags_.end()) {
      it->second->store(true, std::memory_order_relaxed);
    }
  } else {
    spdlog::debug("Ignoring unhandled UDS message type: {}", type);
  }
}

}  // namespace lilith::uds
