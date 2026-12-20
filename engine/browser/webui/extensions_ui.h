#ifndef VELOCITY_BROWSER_WEBUI_EXTENSIONS_UI_H_
#define VELOCITY_BROWSER_WEBUI_EXTENSIONS_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

// velocity://extensions: installed extensions with what each may do in
// plain language; approve (turn on), turn off, reload, remove; add one
// from a folder or a signed .crx file. Extensions arrive turned off and
// run only after the user approves them here.
inline constexpr char kExtensionsHost[] = "extensions";

class ExtensionsUI : public content::WebUIController {
 public:
  explicit ExtensionsUI(content::WebUI* web_ui);
  ~ExtensionsUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class ExtensionsUIConfig : public content::DefaultWebUIConfig<ExtensionsUI> {
 public:
  ExtensionsUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_EXTENSIONS_UI_H_
