#ifndef VELOCITY_BROWSER_VELOCITY_BROWSER_MAIN_PARTS_H_
#define VELOCITY_BROWSER_VELOCITY_BROWSER_MAIN_PARTS_H_

#include <memory>
#include "base/run_loop.h"
#include "content/public/browser/browser_main_parts.h"

namespace display { class Screen; }
namespace os_crypt_async { class OSCryptAsync; }
namespace views { class ViewsDelegate; }
namespace wm { class WMState; }

namespace extensions {
class ExtensionsAPIClient;
}

namespace velocity {

class VelocityExtensionsBrowserClient;
class PerformanceController;
class CtLogListUpdater;
class ThreatProtection;
class TrackerBlocker;
class VelocityPermissionsClient;
class DesktopNotifications;
class ProfileManager;

class VelocityBrowserMainParts : public content::BrowserMainParts {
 public:
  VelocityBrowserMainParts();
  ~VelocityBrowserMainParts() override;

  void ToolkitInitialized() override;
  int PreMainMessageLoopRun() override;
  void PostCreateMainMessageLoop() override;
  void WillRunMainMessageLoop(
      std::unique_ptr<base::RunLoop>& run_loop) override;
  void PostMainMessageLoopRun() override;

 private:
  std::unique_ptr<wm::WMState> wm_state_;
  std::unique_ptr<display::Screen> screen_;
  std::unique_ptr<views::ViewsDelegate> views_delegate_;
  // Declared before the context so it is destroyed after it.
  std::unique_ptr<os_crypt_async::OSCryptAsync> os_crypt_;
  // Extension support: set up before any profile exists, torn down after
  // the last one is gone.
  std::unique_ptr<VelocityExtensionsBrowserClient> extensions_client_;
  std::unique_ptr<extensions::ExtensionsAPIClient> extensions_api_client_;
  std::unique_ptr<ProfileManager> profiles_;
  std::unique_ptr<PerformanceController> performance_;
  std::unique_ptr<TrackerBlocker> trackers_;
  std::unique_ptr<ThreatProtection> threats_;
  std::unique_ptr<CtLogListUpdater> ct_log_list_;
  // Global for //components/permissions; outlives every profile.
  std::unique_ptr<VelocityPermissionsClient> permissions_client_;
  // Desktop notification service connection (browser-wide).
  std::unique_ptr<DesktopNotifications> desktop_notifications_;
};
}  // namespace velocity
#endif
