#ifndef VELOCITY_BROWSER_WEBUI_HISTORY_UI_H_
#define VELOCITY_BROWSER_WEBUI_HISTORY_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

inline constexpr char kHistoryHost[] = "history";

// chrome://history — search, delete one entry, clear all. Runs in its own
// WebUI-privileged renderer; ordinary web pages cannot navigate to it.
class HistoryUI : public content::WebUIController {
 public:
  explicit HistoryUI(content::WebUI* web_ui);
  ~HistoryUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class HistoryUIConfig : public content::DefaultWebUIConfig<HistoryUI> {
 public:
  HistoryUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_HISTORY_UI_H_
