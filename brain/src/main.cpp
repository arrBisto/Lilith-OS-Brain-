#include "uds_server.hpp"
#include "brain_subsystems.hpp"

#if defined(__ANDROID__) && (!defined(__ANDROID_API__) || __ANDROID_API__ < 33)
#  define BACKWARD_SYSTEM_UNKNOWN
#endif
#include <backward.hpp>
#include <spdlog/spdlog.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

namespace {
void on_sigint(int) {
  lilith::uds::UdsServer::mark_signal_stop();
}
}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 0);
  std::setvbuf(stderr, nullptr, _IOLBF, 0);
  backward::SignalHandling sh;
  (void)sh;

  std::string app_files_dir;
  if (argc > 1 && argv[1] && argv[1][0] != '\0') {
    app_files_dir = argv[1];
  } else if (const char* env_dir = std::getenv("LILITH_DATA_DIR"); env_dir && env_dir[0] != '\0') {
    app_files_dir = env_dir;
  } else {
    app_files_dir = "/tmp/lilith_os";
  }
  ::setenv("LILITH_DATA_DIR", app_files_dir.c_str(), 1);
  std::filesystem::create_directories(app_files_dir);
  lilith::core::set_shared_output_root(app_files_dir);

  spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
  spdlog::flush_on(spdlog::level::info);
  spdlog::info("Booting {} v{} (LILITH_DATA_DIR={}, shared outputs={})",
               lilith::uds::kEngineName,
               lilith::uds::kEngineVersion,
               app_files_dir,
               lilith::core::get_shared_output_root());

  lilith::uds::UdsServer server(app_files_dir);
  std::signal(SIGPIPE, SIG_IGN);
  std::signal(SIGINT, on_sigint);
  std::signal(SIGTERM, on_sigint);

  if (!server.bind_and_listen()) {
    spdlog::error("Failed to bind @lilith_brain_uds or fallback socket");
    return 1;
  }

  server.run_accept_loop();
  server.request_stop();
  lilith::memory::ShortTermMemoryBuffer::instance().save_all_to_sqlite(lilith::core::get_memory_db_path());
  lilith::memory::checkpoint_sqlite_wal(lilith::core::get_memory_db_path());
  spdlog::info("Clean shutdown complete (saved short-term sessions & WAL checkpoint, exit 0)");
  return 0;
}
