#ifndef VELOCITY_BROWSER_WEBUI_NEW_TAB_UI_H_
#define VELOCITY_BROWSER_WEBUI_NEW_TAB_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

// velocity://newtab (see new_tab_page.h).
class NewTabUI : public content::WebUIController {
 public:
  explicit NewTabUI(content::WebUI* web_ui);
  ~NewTabUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class NewTabUIConfig : public content::DefaultWebUIConfig<NewTabUI> {
 public:
  NewTabUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_NEW_TAB_UI_H_
