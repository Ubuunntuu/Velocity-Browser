#include "velocity/browser/velocity_browser_main_parts.h"

#include "base/base_paths.h"
#include "base/command_line.h"
#include "base/path_service.h"
#include "content/public/browser/webui_config_map.h"
#include "ui/display/screen.h"
#include "ui/views/widget/desktop_aura/desktop_screen.h"
#include "ui/wm/core/wm_state.h"
#include "url/gurl.h"
#include "velocity/browser/velocity_browser_context.h"
#include "velocity/browser/velocity_views_delegate.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/browser/webui/history_ui.h"

namespace velocity {

VelocityBrowserMainParts::VelocityBrowserMainParts() = default;
VelocityBrowserMainParts::~VelocityBrowserMainParts() = default;

void VelocityBrowserMainParts::ToolkitInitialized() {
  wm_state_ = std::make_unique<wm::WMState>();
  screen_ = views::CreateDesktopScreen();
  views_delegate_ = std::make_unique<VelocityViewsDelegate>();
}

int VelocityBrowserMainParts::PreMainMessageLoopRun() {
  content::WebUIConfigMap::GetInstance().AddWebUIConfig(
      std::make_unique<HistoryUIConfig>());
  base::FilePath home;
  base::PathService::Get(base::DIR_HOME, &home);
  browser_context_ = std::make_unique<VelocityBrowserContext>(
      home.Append(".config/velocity/Default"), /*off_the_record=*/false);

  const auto& args = base::CommandLine::ForCurrentProcess()->GetArgs();
  GURL start(args.empty() ? "https://www.example.org" : args[0]);
  if (!start.is_valid()) start = GURL("https://www.example.org");
  VelocityWindow::Create(browser_context_.get(), start);
  return 0;
}

void VelocityBrowserMainParts::WillRunMainMessageLoop(
    std::unique_ptr<base::RunLoop>& run_loop) {
  VelocityWindow::SetQuitClosure(run_loop->QuitClosure());
}

void VelocityBrowserMainParts::PostMainMessageLoopRun() {
  VelocityWindow::CloseAll();
  browser_context_.reset();
  views_delegate_.reset();
}

}  // namespace velocity
