#ifndef VELOCITY_EXTENSIONS_BROWSER_EXTENSIONS_TOOLBAR_H_
#define VELOCITY_EXTENSIONS_BROWSER_EXTENSIONS_TOOLBAR_H_

#include <memory>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/values.h"
#include "extensions/browser/extension_registry.h"
#include "extensions/browser/extension_registry_observer.h"
#include "extensions/common/extension_id.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/view.h"

namespace content {
class BrowserContext;
}

namespace views {
class ImageButton;
class LabelButton;
}  // namespace views

// The toolbar's extension area, next to the tracker-blocking shield (works
// like Chrome's):
// - the extensions (puzzle) button opens a menu listing every installed
//   extension: its icon and name (a click does what its toolbar icon does:
//   popup or action.onClicked, granting activeTab), an on/off switch
//   (turning on one still waiting for approval opens velocity://extensions
//   instead) and a pin button; then "Manage extensions". Designed to take
//   a "Get extensions" entry (velocity://store) later;
// - pinned, turned-on extensions show their icon (with badge) next to the
//   button. Pins are saved per profile with the extension's prefs (so
//   removing an extension drops its pin); new extensions start unpinned.
//   An unpinned extension's popup opens under the puzzle button;
// - right-clicking an icon or a menu row: the extension's name, its
//   chrome.contextMenus items for contexts ["action"], Pin/Unpin, Turn
//   off, Manage extension, Remove… (asks first).
// - "Add to VELOCITY" (stage 4) left of the icons while the active tab is
//   an extension's Chrome Web Store page: adds it through
//   web_store.* and opens velocity://store to show the progress, which
//   then moves on to the approval screen. On an add-on's page on
//   addons.mozilla.org (stage 5) it opens velocity://store/?firefox=<slug>
//   instead, which shows whether the add-on can work here before anything
//   is added. The puzzle menu's "Get
//   extensions" opens velocity://store.
// Private windows only get the button, which says extensions don't run
// there.
namespace velocity {

class VelocityWindow;
class ExtensionsMenuView;
class IconMenu;

class ExtensionsToolbar : public views::View,
                          public views::ContextMenuController,
                          public extensions::ExtensionRegistryObserver {
  METADATA_HEADER(ExtensionsToolbar, views::View)

 public:
  static std::unique_ptr<views::View> Create(VelocityWindow* window);

  // The window's active tab may have changed: per-tab icons and badges.
  static void OnWindowUpdated(VelocityWindow* window);
  // `window` is being destroyed: its toolbar forgets it (the views may be
  // deleted after the window).
  static void OnWindowClosed(VelocityWindow* window);
  // An extension changed its action (icon, badge, title, popup...).
  static void ActionChanged(content::BrowserContext* context,
                            const extensions::ExtensionId& extension_id);
  // What clicking the extension's toolbar icon (or its row in the menu)
  // does: its popup, or action.onClicked. False if it has no visible action
  // in that window.
  static bool ExecuteAction(VelocityWindow* window,
                            const extensions::ExtensionId& extension_id);

  // Pins (saved with the extension's prefs; false for unknown ids).
  static bool IsPinned(content::BrowserContext* context,
                       const extensions::ExtensionId& extension_id);
  static void SetPinned(content::BrowserContext* context,
                        const extensions::ExtensionId& extension_id,
                        bool pinned);

  // Tests / velocity://extensions (developer builds):
  // {items: the toolbar's icons [{id, title, badge, visible, hasIcon,
  //  popup}], menu: the puzzle menu's rows [{id, name, state, pinned,
  //  canPin, hasAction}], popupAnchor: "icon" | "menu" | "", menuOpen:
  //  rows in the open puzzle menu, or -1, addButton: {visible, enabled,
  //  label, id}}.
  static base::DictValue Describe(VelocityWindow* window);
  // The right-click menu of `extension_id`'s icon: [{command, label,
  // enabled, checked}] (command: "pin", "unpin", "turnOff", "turnOn",
  // "manage", "remove", "item:<menu item id>", "" for the header).
  static base::ListValue DescribeIconMenu(
      VelocityWindow* window,
      const extensions::ExtensionId& extension_id);
  // Picks `command` from that menu. "remove" skips the question (tests
  // answer it); false if the command isn't in the menu.
  static bool RunIconMenuCommandForTesting(
      VelocityWindow* window,
      const extensions::ExtensionId& extension_id,
      const std::string& command);

  // Opens (or, if open, closes) the puzzle menu, as a click on the button
  // does.
  static void ToggleMenuForTesting(VelocityWindow* window);
  // Clicks "Add to VELOCITY" (false if it isn't shown or is disabled).
  static bool ClickAddForTesting(VelocityWindow* window);

  ExtensionsToolbar(VelocityWindow* window, content::BrowserContext* context);
  ~ExtensionsToolbar() override;

 private:
  friend class ExtensionsMenuView;
  friend class IconMenu;
  struct Item;

  static ExtensionsToolbar* For(VelocityWindow* window);

  void Rebuild();  // which extensions have icons
  void Refresh();  // icons, badges and titles for the active tab
  void RefreshMenu();  // the open puzzle menu, soon (not from its callbacks)
  int ActiveTabId() const;
  void ShowMenu();
  void OpenManager(const extensions::ExtensionId& focus = {});
  void OpenStore(const extensions::ExtensionId& focus = {});
  // "Add to VELOCITY": shown for the active tab's store page (Refresh()).
  void UpdateAddButton();
  void AddFromStorePage();
  // On/off from the menu's switch or the icon menu.
  void SetOn(const extensions::ExtensionId& id, bool on);
  void ShowIconMenu(const extensions::ExtensionId& id,
                    const gfx::Point& point,
                    ui::mojom::MenuSourceType source_type);
  void AskRemove(const extensions::ExtensionId& id);
  views::View* AnchorFor(const extensions::ExtensionId& id);

  // views::ContextMenuController (the pinned icons):
  void ShowContextMenuForViewImpl(
      views::View* source,
      const gfx::Point& point,
      ui::mojom::MenuSourceType source_type) override;

  // extensions::ExtensionRegistryObserver:
  void OnExtensionLoaded(content::BrowserContext* context,
                         const extensions::Extension* extension) override;
  void OnShutdown(extensions::ExtensionRegistry* registry) override;
  void OnExtensionUnloaded(content::BrowserContext* context,
                           const extensions::Extension* extension,
                           extensions::UnloadedExtensionReason reason) override;
  void OnExtensionInstalled(content::BrowserContext* context,
                            const extensions::Extension* extension,
                            bool is_update) override;
  void OnExtensionUninstalled(content::BrowserContext* context,
                              const extensions::Extension* extension,
                              extensions::UninstallReason reason) override;

  raw_ptr<VelocityWindow> window_;
  raw_ptr<content::BrowserContext> context_;  // null in private windows
  raw_ptr<views::View> items_view_ = nullptr;
  raw_ptr<views::ImageButton> menu_button_ = nullptr;
  raw_ptr<views::LabelButton> add_button_ = nullptr;
  extensions::ExtensionId add_id_;  // the store page's extension
  std::string add_firefox_;  // or the AMO page's add-on (its slug)
  base::CallbackListSubscription store_subscription_;
  std::vector<std::unique_ptr<Item>> items_;
  base::WeakPtr<ExtensionsMenuView> menu_;  // the open puzzle menu
  std::unique_ptr<IconMenu> icon_menu_;
  std::string popup_anchor_;  // where the last popup opened (tests)
  base::ScopedObservation<extensions::ExtensionRegistry,
                          extensions::ExtensionRegistryObserver>
      registry_observation_{this};
  base::WeakPtrFactory<ExtensionsToolbar> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_EXTENSIONS_TOOLBAR_H_
