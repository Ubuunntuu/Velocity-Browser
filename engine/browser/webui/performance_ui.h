#ifndef VELOCITY_BROWSER_WEBUI_PERFORMANCE_UI_H_
#define VELOCITY_BROWSER_WEBUI_PERFORMANCE_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

inline constexpr char kPerformanceHost[] = "performance";

// chrome://performance (shown as velocity://performance): memory and CPU per
// tab and per browser process, tab states (frozen/suspended), and buttons to
// suspend tabs. Only the page's own profile's tabs are named.
class PerformanceUI : public content::WebUIController {
 public:
  explicit PerformanceUI(content::WebUI* web_ui);
  ~PerformanceUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class PerformanceUIConfig : public content::DefaultWebUIConfig<PerformanceUI> {
 public:
  PerformanceUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_PERFORMANCE_UI_H_
