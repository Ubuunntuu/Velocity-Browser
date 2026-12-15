#ifndef VELOCITY_BROWSER_WEBUI_SECURITY_UI_H_
#define VELOCITY_BROWSER_WEBUI_SECURITY_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

// velocity://security: the security center. Shows what protects you right
// now (sandbox, site isolation, HTTPS-only, dangerous-site warnings, ...)
// and what VELOCITY's protections did recently (security_log.h).
inline constexpr char kSecurityHost[] = "velocity-security";

class SecurityUI : public content::WebUIController {
 public:
  explicit SecurityUI(content::WebUI* web_ui);
  ~SecurityUI() override;
  WEB_UI_CONTROLLER_TYPE_DECL();
};

class SecurityUIConfig : public content::DefaultWebUIConfig<SecurityUI> {
 public:
  SecurityUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_SECURITY_UI_H_
