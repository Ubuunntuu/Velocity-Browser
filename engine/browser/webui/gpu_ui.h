#ifndef VELOCITY_BROWSER_WEBUI_GPU_UI_H_
#define VELOCITY_BROWSER_WEBUI_GPU_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

// Internal name; shown as velocity://gpu (Chromium owns chrome://gpu).
inline constexpr char kGpuHost[] = "velocity-gpu";

// velocity://gpu: GPU and driver, which features are hardware accelerated,
// video codecs the GPU decodes/encodes, detected problems, and a copyable
// report. Read-only.
class GpuUI : public content::WebUIController {
 public:
  explicit GpuUI(content::WebUI* web_ui);
  ~GpuUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class GpuUIConfig : public content::DefaultWebUIConfig<GpuUI> {
 public:
  GpuUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_GPU_UI_H_
