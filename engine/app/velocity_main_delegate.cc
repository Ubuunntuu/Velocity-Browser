#include "velocity/app/velocity_main_delegate.h"

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/logging.h"
#include "base/path_service.h"
#include "ui/base/resource/resource_bundle.h"
#include "velocity/browser/velocity_content_browser_client.h"
#include "velocity/common/security_flags.h"
#include "velocity/common/velocity_content_client.h"

namespace velocity {

VelocityMainDelegate::VelocityMainDelegate() = default;
VelocityMainDelegate::~VelocityMainDelegate() = default;

std::optional<int> VelocityMainDelegate::BasicStartupComplete() {
  // Refuse to start if anything on the command line weakens Chromium security.
  std::string bad;
  if (!IsCommandLineSecure(*base::CommandLine::ForCurrentProcess(), &bad)) {
    LOG(ERROR) << "VELOCITY refuses insecure switch: --" << bad;
    return 1;
  }
  return std::nullopt;
}

void VelocityMainDelegate::PreSandboxStartup() {
  base::FilePath dir;
  base::PathService::Get(base::DIR_ASSETS, &dir);
  ui::ResourceBundle::InitSharedInstanceWithPakPath(
      dir.Append(FILE_PATH_LITERAL("content_shell.pak")));
}

content::ContentClient* VelocityMainDelegate::CreateContentClient() {
  content_client_ = std::make_unique<VelocityContentClient>();
  return content_client_.get();
}

content::ContentBrowserClient*
VelocityMainDelegate::CreateContentBrowserClient() {
  browser_client_ = std::make_unique<VelocityContentBrowserClient>();
  return browser_client_.get();
}

}  // namespace velocity
