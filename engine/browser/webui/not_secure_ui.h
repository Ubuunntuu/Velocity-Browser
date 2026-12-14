#ifndef VELOCITY_BROWSER_WEBUI_NOT_SECURE_UI_H_
#define VELOCITY_BROWSER_WEBUI_NOT_SECURE_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

// Shown as velocity://not-secure (HTTPS-only mode warning).
inline constexpr char kNotSecureHost[] = "velocity-not-secure";

class NotSecureUI : public content::WebUIController {
 public:
  explicit NotSecureUI(content::WebUI* web_ui);
  ~NotSecureUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class NotSecureUIConfig : public content::DefaultWebUIConfig<NotSecureUI> {
 public:
  NotSecureUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_NOT_SECURE_UI_H_
