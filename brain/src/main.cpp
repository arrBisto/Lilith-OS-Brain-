#include "uds_server.hpp"
#include "brain_subsystems.hpp"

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
  lilith::core::set_shared_output_root(app_files_dir);

  spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] %v");
  spdlog::info("Booting {} v{} (fallback dir: {}, shared outputs: {})",
               lilith::uds::kEngineName,
               lilith::uds::kEngineVersion,
               app_files_dir,
               lilith::core::get_shared_output_root());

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
