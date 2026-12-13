#ifndef VELOCITY_BROWSER_VELOCITY_BROWSER_MAIN_PARTS_H_
#define VELOCITY_BROWSER_VELOCITY_BROWSER_MAIN_PARTS_H_

#include <memory>
#include "base/run_loop.h"
#include "content/public/browser/browser_main_parts.h"

namespace display { class Screen; }
namespace views { class ViewsDelegate; }
namespace wm { class WMState; }

namespace velocity {
class VelocityBrowserContext;

class VelocityBrowserMainParts : public content::BrowserMainParts {
 public:
  VelocityBrowserMainParts();
  ~VelocityBrowserMainParts() override;

  void ToolkitInitialized() override;
  int PreMainMessageLoopRun() override;
  void WillRunMainMessageLoop(
      std::unique_ptr<base::RunLoop>& run_loop) override;
  void PostMainMessageLoopRun() override;

 private:
  std::unique_ptr<wm::WMState> wm_state_;
  std::unique_ptr<display::Screen> screen_;
  std::unique_ptr<views::ViewsDelegate> views_delegate_;
  std::unique_ptr<VelocityBrowserContext> browser_context_;
};
}  // namespace velocity
#endif
