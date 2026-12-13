#ifndef VELOCITY_BROWSER_WEBUI_DOWNLOADS_UI_H_
#define VELOCITY_BROWSER_WEBUI_DOWNLOADS_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

inline constexpr char kDownloadsHost[] = "downloads";

// chrome://downloads — progress, pause/resume/cancel, keep/discard for
// dangerous file types, open, show in folder. Same isolation and CSP as the
// other VELOCITY pages.
class DownloadsUI : public content::WebUIController {
 public:
  explicit DownloadsUI(content::WebUI* web_ui);
  ~DownloadsUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class DownloadsUIConfig : public content::DefaultWebUIConfig<DownloadsUI> {
 public:
  DownloadsUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_DOWNLOADS_UI_H_
