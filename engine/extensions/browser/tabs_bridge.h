#ifndef VELOCITY_EXTENSIONS_BROWSER_TABS_BRIDGE_H_
#define VELOCITY_EXTENSIONS_BROWSER_TABS_BRIDGE_H_

#include <vector>

#include "velocity/extensions/api/tabs.h"
#include "velocity/extensions/api/windows.h"

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

namespace extensions {
class Extension;
class ScriptExecutor;
}  // namespace extensions

// How extensions see VELOCITY's tabs and windows (chrome.tabs,
// chrome.windows, sender.tab, tab ids in other APIs):
// - tab and window ids are small integers, stable for the tab's or
//   window's life (a suspended tab keeps its id);
// - only regular windows of the extension's profile, and only each
//   window's current workspace (tabs parked in other workspaces are hidden);
//   private windows are never visible;
// - a tab's URL, title and icon only go to extensions with the "tabs"
//   permission or host access to that page.
namespace velocity {

class VelocityWindow;

namespace tabs_bridge {

inline constexpr int kNone = -1;

// Called for every tab VELOCITY adds (AttachToTab). `replaces` is the tab
// it stands in for (a suspended tab's lightweight copy), whose id it takes.
void AttachTab(content::WebContents* contents, content::WebContents* replaces);

// From VelocityWindow: its toolbar was updated (active tab may have
// changed), and it is being destroyed.
void OnWindowUpdated(VelocityWindow* window);
void OnWindowClosed(VelocityWindow* window);

int TabIdOf(const content::WebContents* contents);  // kNone if not a tab
int WindowIdOf(const VelocityWindow* window);       // assigned on first use

// Look-ups among `context`'s regular windows (current workspaces).
std::vector<VelocityWindow*> WindowsFor(content::BrowserContext* context);
content::WebContents* FindTab(content::BrowserContext* context,
                              int tab_id,
                              VelocityWindow** window = nullptr,
                              int* index = nullptr);
VelocityWindow* FindWindow(content::BrowserContext* context, int window_id);
VelocityWindow* LastFocusedWindow(content::BrowserContext* context);
// The window showing `contents` (any of `context`'s windows), or null.
VelocityWindow* WindowOf(const content::WebContents* contents);

// Whether `extension` may see `contents`' URL and title.
bool CanSeeUrl(const extensions::Extension* extension,
               content::WebContents* contents);
extensions::api::tabs::Tab MakeTab(content::WebContents* contents,
                                   const extensions::Extension* extension);
extensions::api::windows::Window MakeWindow(
    VelocityWindow* window,
    const extensions::Extension* extension,
    bool populate);

// For chrome.scripting / tabs.executeScript on a tab.
extensions::ScriptExecutor* ScriptExecutorFor(content::WebContents* contents);

// activeTab: `extension` may access the tab's current page until it
// navigates elsewhere (the user clicked the extension's button).
void GrantActiveTab(const extensions::Extension* extension,
                    content::WebContents* contents);

}  // namespace tabs_bridge
}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_TABS_BRIDGE_H_
