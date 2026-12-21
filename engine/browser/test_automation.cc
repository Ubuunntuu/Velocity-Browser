#include "velocity/browser/test_automation.h"

#include <memory>
#include <string>

#include "base/command_line.h"
#include "base/files/file_util.h"
#include "base/logging.h"
#include "base/strings/string_number_conversions.h"
#include "content/public/browser/devtools_agent_host.h"
#include "content/public/browser/devtools_socket_factory.h"
#include "net/base/net_errors.h"
#include "net/log/net_log_source.h"
#include "net/socket/tcp_server_socket.h"

namespace velocity {

namespace {

constexpr char kSwitch[] = "velocity-test-automation-port";
bool g_started = false;

class LoopbackSocketFactory : public content::DevToolsSocketFactory {
 public:
  explicit LoopbackSocketFactory(uint16_t port) : port_(port) {}

 private:
  std::unique_ptr<net::ServerSocket> CreateForHttpServer() override {
    auto socket =
        std::make_unique<net::TCPServerSocket>(nullptr, net::NetLogSource());
    if (socket->ListenWithAddressAndPort("127.0.0.1", port_, /*backlog=*/5) !=
        net::OK) {
      return nullptr;
    }
    return socket;
  }
  std::unique_ptr<net::ServerSocket> CreateForTethering(
      std::string* out_name) override {
    return nullptr;
  }
  uint16_t port_;
};

}  // namespace

void MaybeStartTestAutomation(const base::FilePath& user_data_dir,
                              const base::FilePath& real_profile_dir) {
  const base::CommandLine& cl = *base::CommandLine::ForCurrentProcess();
  if (!cl.HasSwitch(kSwitch)) return;
  unsigned port = 0;
  if (!base::StringToUint(cl.GetSwitchValueASCII(kSwitch), &port) ||
      port > 65535) {
    LOG(ERROR) << "VELOCITY: bad --" << kSwitch;
    return;
  }
  if (base::MakeAbsoluteFilePath(user_data_dir) ==
      base::MakeAbsoluteFilePath(real_profile_dir)) {
    LOG(ERROR) << "VELOCITY: test automation refused for the real profile; "
                  "use --user-data-dir=<throwaway dir>";
    return;
  }
  // Port 0 = pick a free one; it's written to <user data>/DevToolsActivePort.
  content::DevToolsAgentHost::StartRemoteDebuggingServer(
      std::make_unique<LoopbackSocketFactory>(static_cast<uint16_t>(port)),
      user_data_dir, base::FilePath());
  g_started = true;
  LOG(WARNING) << "VELOCITY: test automation listening on 127.0.0.1";
}

bool IsTestAutomationRun(const base::FilePath& user_data_dir,
                         const base::FilePath& real_profile_dir) {
  return base::CommandLine::ForCurrentProcess()->HasSwitch(kSwitch) &&
         base::MakeAbsoluteFilePath(user_data_dir) !=
             base::MakeAbsoluteFilePath(real_profile_dir);
}

bool TestAutomationStarted() {
  return g_started;
}

void StopTestAutomation() {
  if (g_started) content::DevToolsAgentHost::StopRemoteDebuggingServer();
  g_started = false;
}

}  // namespace velocity
