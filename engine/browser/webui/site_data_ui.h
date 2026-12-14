#ifndef VELOCITY_BROWSER_WEBUI_SITE_DATA_UI_H_
#define VELOCITY_BROWSER_WEBUI_SITE_DATA_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

// velocity://site-data: what each site stores in this profile (cookies,
// local storage, IndexedDB, cache storage...), with per-site and full
// removal. Built on //components/browsing_data (BrowsingDataModel).
inline constexpr char kSiteDataHost[] = "site-data";

class SiteDataUI : public content::WebUIController {
 public:
  explicit SiteDataUI(content::WebUI* web_ui);
  ~SiteDataUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class SiteDataUIConfig : public content::DefaultWebUIConfig<SiteDataUI> {
 public:
  SiteDataUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_SITE_DATA_UI_H_
