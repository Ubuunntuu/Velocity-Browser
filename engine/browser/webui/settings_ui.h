#ifndef VELOCITY_BROWSER_WEBUI_SETTINGS_UI_H_
#define VELOCITY_BROWSER_WEBUI_SETTINGS_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

inline constexpr char kSettingsHost[] = "settings";

// chrome://settings — search engine, startup, website appearance, bookmarks
// bar, clear browsing data. Writes go through prefs::ValidateSetting only.
class SettingsUI : public content::WebUIController {
 public:
  explicit SettingsUI(content::WebUI* web_ui);
  ~SettingsUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class SettingsUIConfig : public content::DefaultWebUIConfig<SettingsUI> {
 public:
  SettingsUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_SETTINGS_UI_H_
