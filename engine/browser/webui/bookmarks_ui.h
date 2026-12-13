#ifndef VELOCITY_BROWSER_WEBUI_BOOKMARKS_UI_H_
#define VELOCITY_BROWSER_WEBUI_BOOKMARKS_UI_H_

#include "content/public/browser/web_ui_controller.h"
#include "content/public/browser/webui_config.h"

namespace velocity {

inline constexpr char kBookmarksHost[] = "bookmarks";

// chrome://bookmarks — search, rename and delete bookmarks. Same isolation
// and CSP as chrome://history.
class BookmarksUI : public content::WebUIController {
 public:
  explicit BookmarksUI(content::WebUI* web_ui);
  ~BookmarksUI() override;

  WEB_UI_CONTROLLER_TYPE_DECL();
};

class BookmarksUIConfig : public content::DefaultWebUIConfig<BookmarksUI> {
 public:
  BookmarksUIConfig();
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_WEBUI_BOOKMARKS_UI_H_
