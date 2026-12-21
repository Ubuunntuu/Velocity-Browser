#ifndef VELOCITY_BROWSER_WEBUI_STORE_UI_H_
#define VELOCITY_BROWSER_WEBUI_STORE_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

// velocity://store: getting extensions from the Chrome Web Store. Search
// links out to the store (it has no public search API); an extension is
// added from its store page ("Add to VELOCITY" in the toolbar) or a pasted
// store link, then approved on velocity://extensions like any other.
// Lists extensions added from the store, with their update checks
// (extensions/browser/web_store.*).
inline constexpr char kStoreHost[] = "store";

class StoreUI : public content::WebUIController {
 public:
  explicit StoreUI(content::WebUI* web_ui);
  ~StoreUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class StoreUIConfig : public content::DefaultWebUIConfig<StoreUI> {
 public:
  StoreUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_STORE_UI_H_
