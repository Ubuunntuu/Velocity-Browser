#ifndef VELOCITY_BROWSER_WEBUI_DANGEROUS_UI_H_
#define VELOCITY_BROWSER_WEBUI_DANGEROUS_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

inline constexpr char kDangerousHost[] = "velocity-dangerous";

// chrome://velocity-dangerous: the warning shown instead of a known
// phishing, malware or scam site (threat_protection.h).
class DangerousUI : public content::WebUIController {
 public:
  explicit DangerousUI(content::WebUI* web_ui);
  ~DangerousUI() override;
  WEB_UI_CONTROLLER_TYPE_DECL();
};

class DangerousUIConfig : public content::DefaultWebUIConfig<DangerousUI> {
 public:
  DangerousUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_DANGEROUS_UI_H_
