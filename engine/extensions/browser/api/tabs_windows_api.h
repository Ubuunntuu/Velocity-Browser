#ifndef VELOCITY_EXTENSIONS_BROWSER_API_TABS_WINDOWS_API_H_
#define VELOCITY_EXTENSIONS_BROWSER_API_TABS_WINDOWS_API_H_

#include <string>

#include "velocity/extensions/browser/api/velocity_extension_function.h"

class GURL;

// chrome.tabs and chrome.windows over VELOCITY's windows (see
// tabs_bridge.h for what extensions can see). Navigation targets are
// limited to web pages and the extension's own pages: never velocity://,
// chrome://, file:, javascript: or other extensions' pages.
namespace velocity {

// Resolves `url` (relative to the extension) and checks it may be opened
// by an extension. Empty GURL + `error` if not.
GURL ExtensionNavigationTarget(const extensions::Extension* extension,
                               const std::string& url,
                               std::string* error);

VELOCITY_FUNCTION(TabsGetFunction, "tabs.get", TABS_GET);
VELOCITY_FUNCTION(TabsGetCurrentFunction, "tabs.getCurrent", TABS_GETCURRENT);
VELOCITY_FUNCTION(TabsQueryFunction, "tabs.query", TABS_QUERY);
VELOCITY_FUNCTION(TabsCreateFunction, "tabs.create", TABS_CREATE);
VELOCITY_FUNCTION(TabsUpdateFunction, "tabs.update", TABS_UPDATE);
VELOCITY_FUNCTION(TabsRemoveFunction, "tabs.remove", TABS_REMOVE);
VELOCITY_FUNCTION(TabsReloadFunction, "tabs.reload", TABS_RELOAD);
VELOCITY_FUNCTION(TabsGoBackFunction, "tabs.goBack", TABS_GOBACK);
VELOCITY_FUNCTION(TabsGoForwardFunction, "tabs.goForward", TABS_GOFORWARD);

VELOCITY_FUNCTION(WindowsGetFunction, "windows.get", WINDOWS_GET);
VELOCITY_FUNCTION(WindowsGetCurrentFunction,
                  "windows.getCurrent",
                  WINDOWS_GETCURRENT);
VELOCITY_FUNCTION(WindowsGetLastFocusedFunction,
                  "windows.getLastFocused",
                  WINDOWS_GETLASTFOCUSED);
VELOCITY_FUNCTION(WindowsGetAllFunction, "windows.getAll", WINDOWS_GETALL);
VELOCITY_FUNCTION(WindowsCreateFunction, "windows.create", WINDOWS_CREATE);
VELOCITY_FUNCTION(WindowsUpdateFunction, "windows.update", WINDOWS_UPDATE);
VELOCITY_FUNCTION(WindowsRemoveFunction, "windows.remove", WINDOWS_REMOVE);

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_API_TABS_WINDOWS_API_H_
