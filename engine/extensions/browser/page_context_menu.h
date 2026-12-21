#ifndef VELOCITY_EXTENSIONS_BROWSER_PAGE_CONTEXT_MENU_H_
#define VELOCITY_EXTENSIONS_BROWSER_PAGE_CONTEXT_MENU_H_

#include <memory>
#include <string>
#include <vector>

#include "ui/menus/simple_menu_model.h"
#include "velocity/extensions/browser/api/context_menus_api.h"

namespace content {
class RenderFrameHost;
struct ContextMenuParams;
}  // namespace content

// VELOCITY's right-click menu on pages: the usual entries (link, image,
// selection, editing, back/forward/reload) followed by extensions'
// chrome.contextMenus items. An extension with more than one top-level item
// gets a submenu named after it (as in Chrome). No extension items in
// private windows or on VELOCITY's own pages.
namespace velocity {

class VelocityWindow;

bool ShowPageContextMenu(VelocityWindow* window,
                         content::RenderFrameHost& frame,
                         const content::ContextMenuParams& params);

MenuContext MenuContextFrom(const content::ContextMenuParams& params);

// Adds items[index] to `model` (its children as a submenu, kept in
// `submenus`). Command ids are `first_command` + index into `items`; "%s"
// in titles is `selection`. Also used by the toolbar icons' menu.
void AddExtensionMenuItem(ui::SimpleMenuModel* model,
                          ui::SimpleMenuModel::Delegate* delegate,
                          const std::vector<ExtensionMenuItem>& items,
                          size_t index,
                          int first_command,
                          const std::string& selection,
                          std::vector<std::unique_ptr<ui::SimpleMenuModel>>*
                              submenus);

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_PAGE_CONTEXT_MENU_H_
