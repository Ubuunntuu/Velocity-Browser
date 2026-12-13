#ifndef VELOCITY_BROWSER_WEBUI_PROFILES_UI_H_
#define VELOCITY_BROWSER_WEBUI_PROFILES_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

inline constexpr char kProfilesHost[] = "profiles";

// velocity://profiles — add, rename, open and delete profiles.
class ProfilesUI : public content::WebUIController {
 public:
  explicit ProfilesUI(content::WebUI* web_ui);
  ~ProfilesUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class ProfilesUIConfig : public content::DefaultWebUIConfig<ProfilesUI> {
 public:
  ProfilesUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_PROFILES_UI_H_
