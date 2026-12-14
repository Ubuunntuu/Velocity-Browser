#include "velocity/app/velocity_main_delegate.h"

#include "base/command_line.h"
#include "base/files/file_path.h"
#include "base/logging.h"
#include "base/path_service.h"
#include "ui/base/resource/resource_bundle.h"
#include "velocity/browser/velocity_content_browser_client.h"
#include "velocity/renderer/velocity_content_renderer_client.h"
#include "velocity/common/security_flags.h"
#include "velocity/common/velocity_content_client.h"

namespace velocity {

VelocityMainDelegate::VelocityMainDelegate() = default;
VelocityMainDelegate::~VelocityMainDelegate() = default;

std::optional<int> VelocityMainDelegate::BasicStartupComplete() {
  // Refuse to start if the *user-supplied* browser command line weakens
  // Chromium security. Child processes (--type=...) are launched by Chromium
  // itself with internal switches (e.g. the unsandboxed zygote that spawns
  // the GPU/utility processes gets --no-zygote-sandbox); policing those would
  // break process launch without adding protection.
  const base::CommandLine& cl = *base::CommandLine::ForCurrentProcess();
  std::string bad;
  if (!cl.HasSwitch("type") && !IsCommandLineSecure(cl, &bad)) {
    LOG(ERROR) << "VELOCITY refuses insecure switch: --" << bad;
    return 1;
  }
  return std::nullopt;
}

void VelocityMainDelegate::PreSandboxStartup() {
  base::FilePath dir;
  base::PathService::Get(base::DIR_ASSETS, &dir);
  ui::ResourceBundle::InitSharedInstanceWithPakPath(
      dir.Append(FILE_PATH_LITERAL("velocity.pak")));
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

content::ContentRendererClient*
VelocityMainDelegate::CreateContentRendererClient() {
  renderer_client_ = std::make_unique<VelocityContentRendererClient>();
  return renderer_client_.get();
}

}  // namespace velocity
