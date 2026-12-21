#ifndef VELOCITY_EXTENSIONS_BROWSER_API_CONTEXT_MENUS_API_H_
#define VELOCITY_EXTENSIONS_BROWSER_API_CONTEXT_MENUS_API_H_

#include <set>
#include <string>
#include <vector>

#include "base/values.h"
#include "extensions/common/extension_id.h"
#include "url/gurl.h"
#include "velocity/extensions/browser/api/velocity_extension_function.h"

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

// chrome.contextMenus: items extensions add to VELOCITY's right-click menu
// (page_context_menu.*). Items are kept per profile and saved with the
// extension's prefs (MV3 service workers create them once, on install);
// an update or reinstall starts from none.
namespace velocity {

struct ExtensionMenuItem {
  extensions::ExtensionId extension_id;
  // Either the extension's string id or a generated number (returned to
  // the caller as an integer, like Chrome).
  std::string id;
  bool generated = false;
  std::string parent_id;  // "" = top level
  std::string title;
  std::string type = "normal";  // normal, checkbox, radio, separator
  std::set<std::string> contexts = {"page"};
  std::vector<std::string> document_url_patterns;
  std::vector<std::string> target_url_patterns;
  bool checked = false;
  bool enabled = true;
  bool visible = true;

  base::DictValue ToValue() const;
  static std::optional<ExtensionMenuItem> FromValue(const base::DictValue& d);
};

// Where the user right-clicked.
struct MenuContext {
  GURL page_url;
  GURL frame_url;   // set when in a subframe
  GURL link_url;
  GURL src_url;
  std::string media_type;  // image, video, audio
  std::string selection_text;
  bool editable = false;
  // The menu of an extension's toolbar icon (contexts "action"); none of
  // the page contexts apply, and "all" doesn't include it (like Chrome).
  bool action = false;
};

// Pure rule: whether `item` shows for `context` (contexts + URL patterns).
bool MenuItemMatches(const ExtensionMenuItem& item, const MenuContext& context);

// The items to show for a right-click in `contents`, in order (children
// follow their parent). Empty for private windows and VELOCITY's own pages.
std::vector<ExtensionMenuItem> MenuItemsFor(content::WebContents* contents,
                                            const MenuContext& context);
// The items `extension_id` added to its toolbar icon's menu (contexts
// "action"), for the active tab `contents`; at most kMaxActionMenuItems at
// the top level. Empty in private windows and on VELOCITY's own pages.
inline constexpr size_t kMaxActionMenuItems = 6;
std::vector<ExtensionMenuItem> ActionMenuItemsFor(
    content::WebContents* contents,
    const extensions::ExtensionId& extension_id);
// The user picked `item`: updates checkbox/radio state, grants activeTab
// and sends contextMenus.onClicked to the extension.
void OnMenuItemClicked(content::WebContents* contents,
                       const MenuContext& context,
                       const ExtensionMenuItem& item);

VELOCITY_FUNCTION(ContextMenusCreateFunction,
                  "contextMenus.create",
                  CONTEXTMENUS_CREATE);
VELOCITY_FUNCTION(ContextMenusUpdateFunction,
                  "contextMenus.update",
                  CONTEXTMENUS_UPDATE);
VELOCITY_FUNCTION(ContextMenusRemoveFunction,
                  "contextMenus.remove",
                  CONTEXTMENUS_REMOVE);
VELOCITY_FUNCTION(ContextMenusRemoveAllFunction,
                  "contextMenus.removeAll",
                  CONTEXTMENUS_REMOVEALL);

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_API_CONTEXT_MENUS_API_H_
