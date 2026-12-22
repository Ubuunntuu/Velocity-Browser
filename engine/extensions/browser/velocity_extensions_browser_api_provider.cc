#include "velocity/extensions/browser/velocity_extensions_browser_api_provider.h"

#include "extensions/browser/extension_function_registry.h"
#include "velocity/extensions/browser/api/action_api.h"
#include "velocity/extensions/browser/api/commands_api.h"
#include "velocity/extensions/browser/api/context_menus_api.h"
#include "velocity/extensions/browser/api/extension_module_api.h"
#include "velocity/extensions/browser/api/notifications_api.h"
#include "velocity/extensions/browser/api/tabs_windows_api.h"
#include "velocity/extensions/browser/api/web_navigation_api.h"

namespace velocity {

void VelocityExtensionsBrowserAPIProvider::RegisterExtensionFunctions(
    ExtensionFunctionRegistry* registry) {
  // chrome.tabs
  registry->RegisterFunction<TabsGetFunction>();
  registry->RegisterFunction<TabsGetCurrentFunction>();
  registry->RegisterFunction<TabsQueryFunction>();
  registry->RegisterFunction<TabsCreateFunction>();
  registry->RegisterFunction<TabsUpdateFunction>();
  registry->RegisterFunction<TabsRemoveFunction>();
  registry->RegisterFunction<TabsReloadFunction>();
  registry->RegisterFunction<TabsGoBackFunction>();
  registry->RegisterFunction<TabsGoForwardFunction>();
  // chrome.windows
  registry->RegisterFunction<WindowsGetFunction>();
  registry->RegisterFunction<WindowsGetCurrentFunction>();
  registry->RegisterFunction<WindowsGetLastFocusedFunction>();
  registry->RegisterFunction<WindowsGetAllFunction>();
  registry->RegisterFunction<WindowsCreateFunction>();
  registry->RegisterFunction<WindowsUpdateFunction>();
  registry->RegisterFunction<WindowsRemoveFunction>();
  // chrome.action
  registry->RegisterFunction<ActionSetTitleFunction>();
  registry->RegisterFunction<ActionGetTitleFunction>();
  registry->RegisterFunction<ActionSetIconFunction>();
  registry->RegisterFunction<ActionSetPopupFunction>();
  registry->RegisterFunction<ActionGetPopupFunction>();
  registry->RegisterFunction<ActionSetBadgeTextFunction>();
  registry->RegisterFunction<ActionGetBadgeTextFunction>();
  registry->RegisterFunction<ActionSetBadgeBackgroundColorFunction>();
  registry->RegisterFunction<ActionGetBadgeBackgroundColorFunction>();
  registry->RegisterFunction<ActionSetBadgeTextColorFunction>();
  registry->RegisterFunction<ActionGetBadgeTextColorFunction>();
  registry->RegisterFunction<ActionEnableFunction>();
  registry->RegisterFunction<ActionDisableFunction>();
  registry->RegisterFunction<ActionIsEnabledFunction>();
  // chrome.contextMenus
  registry->RegisterFunction<ContextMenusCreateFunction>();
  registry->RegisterFunction<ContextMenusUpdateFunction>();
  registry->RegisterFunction<ContextMenusRemoveFunction>();
  registry->RegisterFunction<ContextMenusRemoveAllFunction>();
  // chrome.notifications
  registry->RegisterFunction<NotificationsCreateFunction>();
  registry->RegisterFunction<NotificationsUpdateFunction>();
  registry->RegisterFunction<NotificationsClearFunction>();
  registry->RegisterFunction<NotificationsGetAllFunction>();
  registry->RegisterFunction<NotificationsGetPermissionLevelFunction>();
  // chrome.commands
  registry->RegisterFunction<CommandsGetAllFunction>();
  // chrome.extension (the rest is renderer-side)
  registry->RegisterFunction<ExtensionIsAllowedIncognitoAccessFunction>();
  registry->RegisterFunction<ExtensionIsAllowedFileSchemeAccessFunction>();
  registry->RegisterFunction<ExtensionSetUpdateUrlDataFunction>();
  // chrome.webNavigation
  registry->RegisterFunction<WebNavigationGetFrameFunction>();
  registry->RegisterFunction<WebNavigationGetAllFramesFunction>();
}

}  // namespace velocity
